/* Bluetooth module on LPUART5 (v47, v48): see ble.h and analysis/bluetooth.md. Register names as in the i.MX RT1060
 * reference manual (the RT1040's LPUART, IOMUXC and GPIO are the same); pins, daisy chain, baud, power pin and the
 * set-up sequence as the stock app has them (master FUN_0000c9bc, FUN_0000e144, FUN_00007816, FUN_0000b894). */
#include "ble.h"
#include "rt.h"

#define CCM_CSCDR1   REG32(0x400FC024u)      /* UART_CLK_SEL (bit 6: 1 = 24 MHz oscillator), UART_CLK_PODF (5:0) */
#define CCM_CCGR3    REG32(0x400FC074u)      /* CG1 (bits 3:2): LPUART5 */
#define CCM_CCGR4    REG32(0x400FC078u)      /* CG1 (bits 3:2): IOMUXC */
#define MUX_B1_12    REG32(0x401F81ACu)      /* ALT1: LPUART5_TX */
#define MUX_B1_13    REG32(0x401F81B0u)      /* ALT1: LPUART5_RX */
#define SEL_RX       REG32(0x401F8548u)      /* LPUART5_RX_SELECT_INPUT: 1 = GPIO_B1_13 */
#define SEL_TX       REG32(0x401F854Cu)      /* LPUART5_TX_SELECT_INPUT: 1 = GPIO_B1_12 */
/* The module's power: GPIO2_10, high = on (measured on the pedal, v47b); the Tiny Stomp: GPIO1_15 (v61: its stock app
 * switches that pin with the same setting, ble_set_power_pin) */
static uint32_t pwr_port = GPIO2_BASE, pwr_bit = 10u;
void ble_set_power_pin(uint32_t port, uint32_t bit) { pwr_port = port; pwr_bit = bit; }
#define U            0x40194000u
#define U_GLOBAL     REG32(U + 0x08u)
#define U_BAUD       REG32(U + 0x10u)
#define U_STAT       REG32(U + 0x14u)
#define U_CTRL       REG32(U + 0x18u)
#define U_DATA       REG32(U + 0x1Cu)
#define U_FIFO       REG32(U + 0x28u)
#define U_WATER      REG32(U + 0x2Cu)
#define STAT_ERR     (0xFu << 16)            /* OR, NF, FE, PF (write 1 to clear) */
#define STAT_OR      (1u << 19)
#define CTRL_TIE     (1u << 23)
#define TX_FIFO      4u
#define IRQ_LPUART5  24u
#define NVIC_ISER0   REG32(0xE000E100u)
#define NVIC_IPR(n)  (*(volatile uint8_t *)(0xE000E400u + (n)))
#define BAUD_RATE    115200u
#define BLE_NAME     "Open Stomp"            /* v48 (v47: stock's "Soran Dual Stomp"): tells the Manager this is the custom
                                                firmware (its stock-pedal code takes SORAN / JME / STOMPBOX names) */
#define OCRAM        __attribute__((section(".ocram")))   /* (DTCM is full: the stack margin) */
#define SDRAM_IO     __attribute__((section(".tuner.io")))   /* v48: OCRAM is full too: the tuner's cached 1 MB of
                                                                 SDRAM has room (app.ld; byte accesses only) */

struct ble_stats ble_st;
/* rings: received (written by the interrupt), to send (read by the interrupt), the tunnel's bytes in (main loop) */
static volatile uint8_t ble_ring[4096] SDRAM_IO, tx_ring[8192] SDRAM_IO;
static uint8_t sin_ring[4096] SDRAM_IO;
static volatile uint32_t ble_head, ble_tail, tx_head, tx_tail;
static uint32_t sin_head, sin_tail, sin_used, sin_credit;
static int ble_s = BLE_OFF, ble_step, host;      /* ble_s: off / setting up / ready (never LINKED); ble_step: the
                                                    set-up command next sent; host: the tunnel is in use */
static int linked;                               /* a device connected: apart from the set-up (v48b: a device that
                                                    connects during it, e.g. one paired, must not cut it short) */
static uint32_t ble_step_at;                     /* ms: when it is due */
/* v49b: what the module can pass on. It takes 11.5 KB/s from the UART but delivered only ~1.8 KB/s over BLE to a
 * Linux host, and dropped the rest (replies cut into each other, whole status lines lost). So the interrupt sends
 * only bytes that have been allowed, at BLE_TX_BPS, with a burst of up to tx_burst (a MIDI message goes at once). */
#define BLE_TX_BPS   3000u                       /* (v49c: the default, `ble rate` changes it until power-off; v50c:
                                                    3000, was 1500: what the module lost here is sent again) */
static int32_t tx_burst = 16;                    /* v49d: (64 in v49b/c: after a pause, the module lost the first lines) */
static uint32_t byte_c = CYCLES_PER_MS * 1000u / BLE_TX_BPS;   /* cycles a byte */
static volatile int32_t tx_allow;                /* bytes the interrupt may still send */
static uint32_t pump_c;                          /* DWT: allowance counted up to here */

void LPUART5_IRQHandler(void)
{
    uint32_t st = U_STAT;
    if (st & STAT_ERR) {
        U_STAT = st & STAT_ERR;
        if (st & STAT_OR) ble_st.overruns++; else ble_st.errors++;
    }
    while ((U_WATER >> 24) & 7u) {           /* RXCOUNT */
        uint8_t b = (uint8_t)U_DATA;
        uint32_t h = ble_head, n = (h + 1u) % sizeof ble_ring;
        if (n == ble_tail) { ble_st.dropped++; continue; }
        ble_ring[h] = b;
        ble_head = n;
        ble_st.rx++;
    }
    if (U_CTRL & CTRL_TIE) {                 /* sending: fill the FIFO from the ring; nothing left: stop asking */
        uint32_t t = tx_tail;
        int32_t a = tx_allow;
        while (t != tx_head && a > 0 && ((U_WATER >> 8) & 7u) < TX_FIFO) {
            U_DATA = tx_ring[t];
            t = (t + 1u) % sizeof tx_ring;
            ble_st.tx++;
            a--;
        }
        tx_allow = a;
        tx_tail = t;
        if (t == tx_head || a <= 0) U_CTRL &= ~CTRL_TIE;   /* (more allowed: pump() asks again) */
    }
}

static uint32_t tx_free(void) { return (tx_tail + sizeof tx_ring - tx_head - 1u) % sizeof tx_ring; }
static void pump(void)                       /* the allowance up to now; sending started if it may */
{
    uint32_t pm = irq_save();                              /* (the audio tick calls it too, v51) */
    uint32_t d = DWT_CYCCNT - pump_c;
    if (d >= byte_c) {
        uint32_t n = d / byte_c;
        pump_c += n * byte_c;
        int32_t a = tx_allow + (int32_t)(n > (uint32_t)tx_burst ? (uint32_t)tx_burst : n);
        tx_allow = a > tx_burst ? tx_burst : a;
    }
    if (tx_allow > 0 && tx_head != tx_tail) U_CTRL |= CTRL_TIE;
    irq_restore(pm);
}
/* v51: from the audio tick (1.5 kHz): the allowance kept up while the main loop is busy (a pass of 15-20 ms gave
 * 16 bytes a pass: ~1 KB/s, not the 3 KB/s set) */
void ble_tick(void) { if (tx_head != tx_tail) pump(); }
/* v51b: the waits for the module (up to 300 ms each) are bounded together too: once one has run out, the rest of
 * this main-loop pass doesn't wait (ble_midi starts the next pass afresh). v50c's resend stall made 30 lines wait
 * 300 ms each: 9 s without a main-loop pass, which the hang watch took for a hang. ble_beat: a wait still going (the
 * hang watch's sign of life while text drains, up to ~2 s for a long reply). */
volatile uint32_t ble_beat;
static int stalled;
static int timed_out(uint32_t t0)
{
    ble_beat++;
    if (!stalled && DWT_CYCCNT - t0 > 300u * CYCLES_PER_MS) stalled = 1;
    return stalled;
}
static int put(const uint8_t *p, int n)      /* queue n bytes, all or none; waits up to 300 ms for room. 1: queued */
{
    uint32_t t0 = DWT_CYCCNT;
    while (tx_free() < (uint32_t)n) {
        if (timed_out(t0)) { ble_st.tx_drop += (uint32_t)n; return 0; }
        pump();
    }
    uint32_t h = tx_head;
    for (int k = 0; k < n; k++) { tx_ring[h] = p[k]; h = (h + 1u) % sizeof tx_ring; }
    tx_head = h;
    pump();
    return 1;
}
static void put_s(const char *a, const char *b)
{
    uint8_t l[64];
    int n = 0;
    while (*a && n < 60) l[n++] = (uint8_t)*a++;
    if (b) while (*b && n < 60) l[n++] = (uint8_t)*b++;
    l[n++] = '\r'; l[n++] = '\n';
    put(l, n);
}

void ble_init(void)
{
    CCM_CCGR4 |= 3u << 2;
    CCM_CCGR3 |= 3u << 2;
    MUX_B1_12 = 1u; MUX_B1_13 = 1u; SEL_TX = 1u; SEL_RX = 1u;
    uint32_t cs = CCM_CSCDR1, clk = (cs & (1u << 6) ? 24000000u : 80000000u) / ((cs & 0x3Fu) + 1u);
    uint32_t best_osr = 16, best_sbr = 1, best_err = 0xFFFFFFFFu;   /* baud = clk / (OSR * SBR), OSR 4..32 */
    for (uint32_t osr = 4; osr <= 32; osr++) {
        uint32_t sbr = (clk + osr * BAUD_RATE / 2u) / (osr * BAUD_RATE);
        if (sbr < 1 || sbr > 8191) continue;
        uint32_t b = clk / (osr * sbr), err = b > BAUD_RATE ? b - BAUD_RATE : BAUD_RATE - b;
        if (err <= best_err) { best_err = err; best_osr = osr; best_sbr = sbr; }
    }
    U_GLOBAL = 2u; U_GLOBAL = 0u;            /* reset */
    U_BAUD = (best_osr - 1u) << 24 | (best_osr < 8 ? 1u << 17 : 0u) | best_sbr;   /* (BOTHEDGE below 8x) */
    U_FIFO = (1u << 3) | (1u << 7) | (1u << 14) | (1u << 15);   /* RX / TX FIFOs on, flushed */
    U_WATER = 0u;                            /* RDRF with one byte waiting; TDRE with the TX FIFO empty */
    U_CTRL = (1u << 18) | (1u << 19) | (1u << 21) | (1u << 27);   /* RE, TE, RIE, ORIE: 8N1 */
    NVIC_IPR(IRQ_LPUART5) = 0x80;            /* below the audio (0x40), above the DSP (0xC0): the FIFO holds 4 bytes */
    NVIC_ISER0 = 1u << IRQ_LPUART5;
    REG32(pwr_port + 0x04u) |= 1u << pwr_bit;   /* (GDIR) */
}

void ble_power(int on, uint32_t ms)
{
    if (on && ble_s == BLE_OFF) {
        GPIO_DR_SET(pwr_port) = 1u << pwr_bit;
        ble_s = BLE_START; ble_step = 0; ble_step_at = ms + 400u;   /* stock: 400 ms, then the commands */
    } else if (!on && (ble_s != BLE_OFF || (GPIO_DR(pwr_port) & (1u << pwr_bit)))) {
        GPIO_DR_CLEAR(pwr_port) = 1u << pwr_bit;     /* (also at start, if it was left on) */
        ble_s = BLE_OFF; host = linked = 0;
    }
}
int ble_state(void) { return ble_s == BLE_READY && linked ? BLE_LINKED : ble_s; }
volatile uint32_t ble_syncs;
int ble_host(void) { return host && ble_state() == BLE_LINKED; }

static void setup(uint32_t ms)               /* stock FUN_0000b894: 0xFF, the names, the DAC on, 0xFE */
{
    if ((int32_t)(ms - ble_step_at) < 0) return;
    static const uint16_t wait[6] = {100, 400, 100, 100, 100, 100};
    switch (ble_step) {
    case 0: put((const uint8_t *)"\xFF", 1); break;
    case 1: put_s("AT+SETBLENAME=", BLE_NAME); break;
    case 2: put_s("AT+SETLOCALNAME=", BLE_NAME); break;
    case 3: put_s("AT+SETDACENABLE=1", 0); break;
    case 4: put((const uint8_t *)"\xFE", 1); break;
    default: ble_s = BLE_READY; return;
    }
    ble_step_at = ms + wait[ble_step++];
}

/* ---- The tunnel (v48): the USB serial channel's byte stream over BLE-MIDI SysEx -------------------------------
 * F0 7D 'O' 'S' <type> <payload> F7 (7D: the non-commercial manufacturer ID):
 *   04 host -> pedal: bytes, 7-bit packed (each group: a byte of high bits, bit i for byte i, then up to 7 bytes);
 *   02 pedal -> host: text (ASCII; others sent as '?'), a piece of what USB would have sent;
 *   05 pedal -> host: credit: the count of tunnel bytes taken so far (3 x 7 bits, low first, wraps at 2^21), sent
 *      every 256 bytes taken: the host keeps what it sent minus this under its window, so an upload never overruns
 *      the module (its BLE side is faster than this UART). */
/* build 132 (#70): a frame's text, at most. The module splits a frame into ~20-byte BLE packets, and a damaged packet
 * (measured: ~1.5 % of them, through BlueZ) damages its frame, which the host then asks for again with everything after
 * it: 209-byte frames came 7-19 % damaged, 60-byte ones ~1 % (was 200) */
#define FT 60u
#define HN 110u                                  /* (< 128: seq numbers wrap at 128) */
#define HQ 8u                                    /* v50c: at most this many of them still to go, so the last ones sent
                                                    stay kept (v50: all 64 could be unsent: a long reply pushed out every
                                                    sent frame, resends found nothing, and the host's seq came round
                                                    again 128 frames on: whole replies skipped). Build 135: 8 (was 70):
                                                    text waits in the queues below, not in frames, so a reply can still
                                                    go ahead of a status line */
/* build 135 (#70): text waits here until frames have room, never in the main loop (ble_text waited up to 300 ms, then
 * dropped the text, and everything else in that main-loop pass: a reply lost, the Manager's "didn't answer"). Two
 * queues: replies and events (TQ_REPLY) go ahead of status lines (TQ_STATUS), taking turns only at a line's end.
 * 32 KB each: ~10 s of what the link passes. */
#define TQ_CAP 32768u
enum { TQ_REPLY, TQ_STATUS, TQN };
static uint8_t tq[TQN][TQ_CAP] SDRAM_IO;
static uint32_t tq_h[TQN], tq_t[TQN];            /* counts written / framed (free-running) */
static int tq_cur = -1;                          /* the queue whose line is being framed (-1: at a line's end) */
#define HMAX (6u + FT + 3u + 3u)
#define TXQ 256u                                 /* v50c: text frames go to the UART ring only while it holds less than
                                                    this: what is there counts as sent, and has to stay within the kept
                                                    frames for a resend (8 KB of 56-byte lines would be 145 frames).
                                                    256: ~85 ms at 3 KB/s, while later lines join the waiting frame */
static uint8_t hist[HN][HMAX] SDRAM_IO, hlen[HN] SDRAM_IO;
static uint32_t h_top, h_snd, h_new;            /* h_new: the first frame never sent (a resend moves h_snd back, not it) */
/* build 137: the module passes on ~1.3-1.8 KB/s over BLE (it depends on the connection) and takes more from the UART;
 * what it can't send yet waits in a buffer of ~1 KB, and past that, new bytes overwrite packets still waiting (seen:
 * a sync answer carrying text sent 15 frames later; every sync answer at 2 KB/s, none at 1 KB/s). So a host that says
 * so (09 01) confirms what it has (0E <the next seq it expects>), and at most WIN frames go out unconfirmed. No 0E
 * for ACK_WAIT ms: on anyway (a host gone quiet doesn't stop the pedal; what's lost is asked for again). */
#define WIN 6u
#define ACK_WAIT 1000u
static uint32_t h_ack, ack_ms, now_ms;           /* h_ack: frames before it confirmed; now_ms: ble_midi's clock */
static int acks;                                 /* the host confirms frames (its sync said so) */
static int32_t resend = -1;                      /* a host's 07 <seq>, until handled */
/* build 133 (#70): a host's 0B <seq>s: just that frame again (07 sends it and everything after it: with ~5 % of frames
 * damaged over BlueZ, most of the link went on frames the host already had). The host knows it may ask so from the
 * sync's answer: 0A <seq> 01 (bit 0: 0B taken). */
static uint8_t one_q[16];
static uint8_t one_n;
static const uint8_t os_hdr[4] = {0xF0, 0x7D, 'O', 'S'};
static void hist_feed(void);
static void frame_fill(void);
/* build 136: the pedal's control messages end in a check byte before F7: Fletcher's second sum mod 127 over the type
 * and the payload. The link loses ~20-byte BLE packets, and a message can arrive spliced to another's end (seen:
 * F0 7D 4F 53 0A 25 2E 39 F7, a sync answer with a text frame's last bytes): without it, a wrong seq, wrong flags, a
 * 0D for a command never taken. Hosts before build 136 read the payload and ignore the rest. */
static int ctl_msg(uint8_t *m, uint8_t type, const uint8_t *p, int n)   /* m: n + 7 bytes; returns the length */
{
    uint32_t a = type % 127u, b = a;
    m[0] = 0xF0; m[1] = 0x7D; m[2] = 'O'; m[3] = 'S'; m[4] = type;
    for (int i = 0; i < n; i++) { m[5 + i] = p[i]; a = (a + p[i]) % 127u; b = (b + a) % 127u; }
    m[5 + n] = (uint8_t)b;
    m[6 + n] = 0xF7;
    return n + 7;
}
static uint8_t in_seq;                           /* build 135: the next 0C frame the host sends */
static uint8_t fr[320] SDRAM_IO;
static uint16_t fr_n;               /* a SysEx message being received, after F0 */
static void frame_in(void)
{
    if (fr_n < 4 || fr[0] != 0x7D || fr[1] != 'O' || fr[2] != 'S') return;
    if (fr[3] == 0x07) { if (fr_n >= 5) { resend = fr[4] & 127; hist_feed(); } return; }   /* v50: again from seq */
    if (fr[3] == 0x0B) {                                    /* build 133: just that one again */
        if (fr_n >= 5 && one_n < sizeof one_q) one_q[one_n++] = fr[4] & 127;
        hist_feed();
        return;
    }
    if (fr[3] == 0x0E) {                                    /* build 137: 0E <the next seq the host expects> */
        if (fr_n >= 5) {
            uint32_t d = (h_snd - fr[4]) & 127u;
            if (d <= h_snd - h_ack) { h_ack = h_snd - d; ack_ms = now_ms; }   /* (not back, not ahead of what went) */
            hist_feed();
        }
        return;
    }
    if (fr[3] == 0x09) {     /* v50b: sync: 0A <the next seq>, behind all queued: where numbering stands (no guessing 0) */
        uint8_t m[9], p[2] = {0, 0x0F};     /* (flags: 01 0B taken, build 133; 02 0C taken, build 135; 04 control
                                               messages checked, build 136; 08 frames confirmed (0E), build 137) */
        host = 1;
        ble_syncs++;
        in_seq = 0;                                         /* (the host's 0C frames count from 0 after a sync) */
        hist_feed();
        /* build 135: what wasn't sent yet was for the host before (a Manager started again on a link still up): an old
           reply taken for the answer to a new command. Dropped: the frames not sent, the queues, resends asked for */
        h_top = h_new = h_snd;
        for (int q = 0; q < TQN; q++) tq_t[q] = tq_h[q];
        tq_cur = -1; resend = -1; one_n = 0;
        acks = fr_n >= 5 && (fr[4] & 1u);                  /* build 137: 09 01: the host confirms frames */
        h_ack = h_snd; ack_ms = now_ms;
        p[0] = (uint8_t)(h_snd & 127u);
        put(m, ctl_msg(m, 0x0A, p, 2));
        return;
    }
    int from = 4, to = fr_n;
    if (fr[3] == 0x0C) {     /* build 135: 0C <seq> <packed> <a> <b>: checked and numbered; answered 0D <seq> once taken
                                (or already taken: the 0D was lost), so the host sends it again until then. Damaged
                                (UART errors, the link) or out of order: dropped, unanswered */
        if (fr_n < 7) return;
        uint32_t a = 0, b = 0;
        for (int i = 4; i < fr_n - 2; i++) { a = (a + fr[i]) % 127u; b = (b + a) % 127u; }
        if (a != fr[fr_n - 2] || b != fr[fr_n - 1]) { ble_st.bad_in++; return; }
        uint8_t s = fr[4] & 127u, d = (uint8_t)((s - in_seq) & 127u);
        if (d && d < 64u) return;                           /* ahead: one before it was lost; it comes again */
        uint8_t m[8];
        host = 1;
        put(m, ctl_msg(m, 0x0D, &s, 1));
        if (d) { ble_st.dup_in++; return; }                 /* taken before */
        in_seq = (in_seq + 1u) & 127u;
        from = 5; to = fr_n - 2;
    } else if (fr[3] != 0x04) return;
    host = 1;
    for (int i = from; i < to; ) {
        uint8_t hi = fr[i++];
        for (int k = 0; k < 7 && i < to; k++, i++) {
            uint32_t n = (sin_head + 1u) % sizeof sin_ring;
            if (n == sin_tail) { ble_st.dropped++; continue; }
            sin_ring[sin_head] = (uint8_t)(fr[i] | ((hi >> k & 1u) << 7));
            sin_head = n;
        }
    }
}
static int sin_get(void)
{
    if (sin_tail == sin_head) return -1;
    int c = sin_ring[sin_tail];
    sin_tail = (sin_tail + 1u) % sizeof sin_ring;
    if (++sin_used - sin_credit >= 256u) {
        sin_credit = sin_used;
        uint8_t m[10], p[3] = {(uint8_t)(sin_used & 127u), (uint8_t)(sin_used >> 7 & 127u), (uint8_t)(sin_used >> 14 & 127u)};
        put(m, ctl_msg(m, 0x05, p, 3));
    }
    return c;
}
int ble_read_line(char *buf, int cap)
{
    static char line[96];
    static int len;
    int c;
    while ((c = sin_get()) >= 0) {
        if (c == '\r') continue;
        if (c == '\n') {
            int n = len < cap - 1 ? len : cap - 1;
            for (int i = 0; i < n; i++) buf[i] = line[i];
            buf[n] = 0;
            len = 0;
            return 1;
        }
        if (len < (int)sizeof line - 1) line[len++] = (char)c;
    }
    return 0;
}
int ble_read_raw(uint8_t *buf, int cap)
{
    int n = 0, c;
    while (n < cap && (c = sin_get()) >= 0) buf[n++] = (uint8_t)c;
    return n;
}
/* v50: text goes out numbered, so the host can ask again for what the link lost (it does: 1-3 % of lines over
 * BlueZ, at any pace). 06 frames: F0 7D 'O' 'S' 06 <seq> <text, up to 200> <a> <b> F7; seq counts 0..127 from each
 * connection; a, b: Fletcher sums mod 127 of seq and the text. The last HN frames are kept: they are also the queue
 * (h_snd: the next to go to the UART, h_top: the next made), so a resend (07 <seq> from the host) just moves h_snd
 * back and nothing arrives out of order. Asked for one no longer kept: 08 <seq> ("lost: carry on from seq"). */
__attribute__((noinline, used)) static void hist_feed(void)   /* frames to the UART ring while it has room (never waits) */
{
    frame_fill();
    while (one_n && resend < 0) {                          /* build 133: 0B: one frame again, before new ones */
        uint32_t s = one_q[0], d = (h_top - s) & 127u, c = h_top - d, k = c % HN;
        if (d >= 1u && d <= HN && d <= h_top) {
            if (c < h_snd) {                               /* (not sent yet: it comes anyway) */
                if ((sizeof tx_ring - 1u - tx_free()) + hlen[k] > TXQ) return;   /* (no room: the next call) */
                put(hist[k], hlen[k]);
                ble_st.resent++;
            }
        } else if (d != 0u) resend = (int32_t)s;           /* gone: as 07 (08, on from the oldest kept) */
        one_n--;
        for (uint32_t i = 0; i < one_n; i++) one_q[i] = one_q[i + 1];
    }
    if (resend >= 0) {
        uint32_t d = (h_top - (uint32_t)resend) & 127u, c = h_top - d;   /* c: the latest frame with that seq */
        if (d >= 1u && d <= HN && d <= h_top) {
            if (c < h_snd) { ble_st.resent += h_snd - c; h_snd = c; }
            if ((int32_t)(h_ack - h_snd) > 0) h_ack = h_snd;   /* (build 137: what goes again counts as unconfirmed) */
        }
        else if (d != 0u) {                                               /* gone: tell the host where to go on: */
            uint32_t from = d <= h_top && h_top - HN < h_snd ? h_top - HN : h_snd;   /* (v51: the oldest still kept,
                                                                                         not past them) */
            uint8_t m[8], p = (uint8_t)(from & 127u);
            if (tx_free() >= 8u) { put(m, ctl_msg(m, 0x08, &p, 1)); ble_st.lost++; } else return;
            if (from != h_snd) { ble_st.resent += h_snd - from; h_snd = from; }
            if ((int32_t)(h_ack - h_snd) > 0) h_ack = h_snd;
        }
        resend = -1;
    }
    if (acks && h_snd - h_ack >= WIN && now_ms - ack_ms >= ACK_WAIT) {   /* build 137: no 0E for a while: on */
        h_ack = h_snd; ack_ms = now_ms; ble_st.ack_late++;
    }
    while (h_snd != h_top && (sizeof tx_ring - 1u - tx_free()) + hlen[h_snd % HN] <= TXQ
           && (!acks || h_snd - h_ack < WIN)) {
        uint32_t k = h_snd % HN;
        put(hist[k], hlen[k]);
        h_snd++;
        if ((int32_t)(h_snd - h_new) > 0) h_new = h_snd;
        frame_fill();                                      /* (room for one more frame: the queues' next text) */
    }
}
static int tq_pick(void)                     /* the queue to frame from next: a line under way, else replies first */
{
    if (tq_cur >= 0) return tq_h[tq_cur] != tq_t[tq_cur] ? tq_cur : -1;   /* (its line's rest not written yet: wait) */
    for (int q = 0; q < TQN; q++) if (tq_h[q] != tq_t[q]) return q;
    return -1;
}
static void frame_fill(void)                 /* build 135: the queues' text into frames, while frames have room */
{
    int q;
    while ((q = tq_pick()) >= 0) {
        uint8_t *m;
        uint32_t n;
        if (h_top != h_new && hlen[(h_top - 1u) % HN] < 6u + FT + 3u) {   /* v50c: the last frame hasn't gone yet
                                                                               and has room: the text joins it (a
                                                                               100-line list: 20 frames, not 100) */
            m = hist[(h_top - 1u) % HN];
            n = hlen[(h_top - 1u) % HN] - 3u;              /* (its sums and F7 written again below) */
        } else {
            if (h_top - h_new >= HQ || h_top - h_snd >= HN) return;   /* HQ new frames still to go, or the next would
                                                              take the place of one a resend still has to send */
            m = hist[h_top % HN];
            for (n = 0; n < 4; n++) m[n] = os_hdr[n];
            m[n++] = 0x06;
            m[n++] = (uint8_t)(h_top & 127u);
            h_top++;
        }
        while (n < 6u + FT && q >= 0) {
            uint8_t c = tq[q][tq_t[q]++ & (TQ_CAP - 1u)];
            m[n++] = c;
            tq_cur = c == '\n' ? -1 : q;
            if (c == '\n' || tq_h[q] == tq_t[q]) q = tq_pick();
        }
        uint32_t a = 0, b = 0;
        for (uint32_t i = 5; i < n; i++) { a = (a + m[i]) % 127u; b = (b + a) % 127u; }
        m[n++] = (uint8_t)a;
        m[n++] = (uint8_t)b;
        m[n++] = 0xF7;
        hlen[(h_top - 1u) % HN] = (uint8_t)n;
    }
}
static int tq_put(int q, const char *s)      /* all of s into queue q, or none (full: dropped, counted) */
{
    if (!ble_host()) return 0;
    uint32_t len = 0;
    while (s[len]) len++;
    if (TQ_CAP - (tq_h[q] - tq_t[q]) < len) { ble_st.tx_drop += len; return 0; }
    for (uint32_t i = 0; i < len; i++) {
        uint8_t c = (uint8_t)s[i];
        tq[q][tq_h[q]++ & (TQ_CAP - 1u)] = c < 0x80 ? c : '?';
    }
    hist_feed();
    return 1;
}
int ble_text(const char *s) { return tq_put(TQ_REPLY, s); }
int ble_status_text(const char *s) { return tq_put(TQ_STATUS, s); }
uint32_t ble_text_max(void) { return TQ_CAP - 1u; }
uint32_t ble_room(void)                          /* build 135: room for a status line: none while one still waits (the
                                                    next then carries what changed since the one before) */
{
    return tq_h[TQ_STATUS] == tq_t[TQ_STATUS] ? TQ_CAP - 1u : 0u;
}
int ble_burst(int n) { if (n > 0) tx_burst = n > 256 ? 256 : n; return tx_burst; }
uint32_t ble_rate(uint32_t bps)
{
    if (bps) byte_c = CYCLES_PER_MS * 1000u / (bps < 300u ? 300u : bps > 11000u ? 11000u : bps);
    return CYCLES_PER_MS * 1000u / byte_c;
}

/* The parser: a channel message (running status kept), real-time bytes at any point, SysEx gathered for the
 * tunnel, the module's 0xF5 0xF4 text lines read for the connection. */
static uint8_t m_st, m_d[2], m_n, txt[40], t_n, in_txt, in_sx;
static int has(const char *s)
{
    for (int i = 0; i + 1 < t_n; i++) {
        int k = 0;
        while (s[k] && i + k < t_n && txt[i + k] == (uint8_t)s[k]) k++;
        if (!s[k]) return 1;
    }
    return 0;
}
static uint8_t raw[64] OCRAM;                /* the last bytes read, for ble_raw */
static uint32_t raw_n;
static char lg[4][sizeof txt + 1] OCRAM;     /* the last lines, for ble_log */
static uint32_t lg_n;
static void line(void)
{
    char *d = lg[lg_n++ & 3u];
    int k = 0;
    for (; k < t_n && txt[k] >= ' '; k++) d[k] = (char)txt[k];
    d[k] = 0;
    if (has("IND=BLEDISCONNECTED")) linked = host = 0;
    else if (has("IND=BLECONNECTED")) {
        linked = ble_s != BLE_OFF;
        host = 0;                                          /* (v51: a lost DISCONNECTED line: a new device isn't the host
                                                              until it speaks the tunnel) */
        sin_used = sin_credit = 0;
        h_top = h_snd = h_new = h_ack = 0;                 /* v50: seq from 0 */
        acks = 0;
        resend = -1;
        one_n = 0;
        for (int q = 0; q < TQN; q++) tq_t[q] = tq_h[q];
        tq_cur = -1;                         /* v49: the tunnel's count from 0 for each host (its first
                                                              credit: 256, as from a fresh pedal) */
        sin_tail = sin_head;
        in_seq = 0;
    }
    ble_st.msgs++;
}

int ble_midi(uint8_t p[4], uint32_t ms)
{
    now_ms = ms;
    stalled = 0;                                           /* (a new main-loop pass: waits may wait again) */
    pump();
    hist_feed();
    if (ble_s == BLE_START) setup(ms);
    uint32_t t;
    while ((t = ble_tail) != ble_head) {
        uint8_t b = ble_ring[t];
        ble_tail = (t + 1u) % sizeof ble_ring;
        raw[raw_n++ & 63u] = b;
        if (ble_s == BLE_OFF) continue;
        if (b >= 0xF8) { p[0] = 0x0F; p[1] = b; p[2] = p[3] = 0; return 1; }
        if (in_txt) {
            if (b == 0xF4 && !t_n) continue;   /* (the module's lines start F5 F4: stock's parser takes both) */
            if (b < 0x80) {
                if (t_n < sizeof txt) txt[t_n++] = b;
                if (b == '\n') { line(); in_txt = 0; }
                continue;
            }
            in_txt = 0;
        }
        if (b & 0x80) {
            if (in_sx && b == 0xF7) frame_in();
            in_sx = b == 0xF0; m_n = 0; fr_n = 0;
            m_st = b < 0xF0 ? b : 0;
            if (b == 0xF5) { in_txt = 1; t_n = 0; }
            continue;
        }
        if (in_sx) { if (fr_n < sizeof fr) fr[fr_n++] = b; else in_sx = 0; continue; }
        if (!m_st) continue;
        m_d[m_n++] = b;
        uint8_t need = (m_st & 0xE0) == 0xC0 ? 1 : 2;   /* program change, channel pressure: 1 */
        if (m_n < need) continue;
        m_n = 0;
        p[0] = m_st >> 4; p[1] = m_st; p[2] = m_d[0]; p[3] = need == 2 ? m_d[1] : 0;
        return 1;
    }
    return 0;
}

void ble_send(const uint8_t *p, int n)
{
    if (ble_state() == BLE_LINKED) put(p, n);
}

static void wait_sent(uint32_t ms)           /* (ble_at: the bytes out, then ms more) */
{
    uint32_t t0 = DWT_CYCCNT;
    while (tx_tail != tx_head && DWT_CYCCNT - t0 < 200u * CYCLES_PER_MS) pump();
    delay_ms(ms);
}
void ble_at(const char *cmd)
{
    if (ble_s == BLE_OFF) return;
    put((const uint8_t *)"\xFF", 1); wait_sent(100);
    put_s(cmd, 0); wait_sent(300);
    put((const uint8_t *)"\xFE", 1);
}

int ble_raw(char *o)
{
    int n = 0;
    for (uint32_t i = raw_n > 64u ? raw_n - 64u : 0u; i < raw_n; i++) {
        uint8_t b = raw[i & 63u];
        o[n++] = "0123456789ABCDEF"[b >> 4]; o[n++] = "0123456789ABCDEF"[b & 15u]; o[n++] = ' ';
    }
    o[n] = 0;
    return n;
}

int ble_log(char *o, int max)
{
    int n = 0;
    uint32_t first = lg_n > 4u ? lg_n - 4u : 0u;
    for (uint32_t i = first; i < lg_n; i++) {
        const char *s = i > first ? " | " : "";
        for (const char *t = lg[i & 3u]; *s || *t; ) {
            char c = *s ? *s++ : *t++;
            if (n < max - 1) o[n++] = c;
        }
    }
    o[n] = 0;
    return n;
}
