/* USB1 bring-up, mirroring SORAN's update loader (NXP's standard sequence):
 *   CCGR6 CG0 on; PMU REG_3P0 target 0x17 + linreg; PLL_USB1 (480 MHz) with EN_USB_CLKS;
 *   USBPHY1 out of reset, ungated, PWD = 0, UTMI level 2/3; charger detection off.
 * Then TinyUSB (ChipIdea HS) handles the controller. USB IRQ priority 0x80: below the SAIs
 * (0x40), above the DSP (0xC0). */
#include "usb_board.h"
#include "rt.h"
#include "tusb.h"
#include "device/dcd.h"

#define CCM_CCGR6         REG32(0x400FC080u)
#define PLL_USB1          REG32(0x400D8010u)
#define PMU_REG_3P0       REG32(0x400D8120u)
#define USB_CHRG_DET_SET  REG32(0x400D81B4u)
#define USBPHY1_PWD       REG32(0x400D9000u)
#define USBPHY1_TX        REG32(0x400D9010u)
#define USBPHY1_CTRL      REG32(0x400D9030u)
#define USBPHY1_CTRL_SET  REG32(0x400D9034u)
#define USBPHY1_CTRL_CLR  REG32(0x400D9038u)
#define USB1_USBCMD       REG32(0x402E0140u)

static void usb_hw_init(void)
{
    CCM_CCGR6 |= 3u;                                            /* usboh3 clock */
    PMU_REG_3P0 = (PMU_REG_3P0 & ~(0x1Fu << 8)) | (0x17u << 8) | 1u;
    if (PLL_USB1 & (1u << 13)) {                                /* already enabled (ROM/boot) */
        PLL_USB1 |= 1u << 6;                                    /* EN_USB_CLKS */
    } else {
        PLL_USB1 = (PLL_USB1 & ~(3u << 14)) | (1u << 16);       /* bypass on 24 MHz */
        PLL_USB1 = (PLL_USB1 & ~2u) | (1u << 13) | (1u << 12) | (1u << 6);   /* ENABLE POWER EN_USB_CLKS, 480 MHz */
        for (uint32_t t = 0; !(PLL_USB1 & (1u << 31)) && t < 10000000u; t++) { }
        PLL_USB1 &= ~(1u << 16);
    }
    USBPHY1_CTRL_CLR = (1u << 31) | (1u << 30);                 /* SFTRST, CLKGATE */
    USBPHY1_PWD = 0;
    USBPHY1_CTRL_SET = (1u << 20) | (1u << 19) | (1u << 15) | (1u << 14);  /* autoclr PWD/CLKGATE, UTMI L3/L2 */
    uint32_t tx = USBPHY1_TX & ~((0xFu << 16) | (0xFu << 8) | 0xFu);
    USBPHY1_TX = tx | (0x6u << 16) | (0x6u << 8) | 0xCu;        /* TXCAL45DP 6, TXCAL45DM 6, D_CAL 0xC */
    USB_CHRG_DET_SET = (1u << 20) | (1u << 19);                 /* charger detection off */
    NVIC_SetPriority(USB_OTG1_IRQn, 8);                         /* 0x80 */
    NVIC_SetPriority(USB_OTG2_IRQn, 8);
}

/* SORAN's firmware services both USB vectors with the same handler; do the same. */
static volatile uint32_t irq_n[2], n_reset, n_setup, n_sei, n_portchg;
volatile uint32_t usb_n_devdesc, usb_n_cfgdesc;
static volatile uint32_t ev_rst_start, ev_rst_end, ev_setup, ev_other, task_ready, task_calls;

/* TinyUSB calls this for every event it queues (ISR or task). */
void tud_event_hook_cb(uint8_t rhport, uint32_t eventid, bool in_isr)
{
    (void)rhport; (void)in_isr;
    if (eventid == DCD_EVENT_BUS_RESET_START) ev_rst_start++;
    else if (eventid == DCD_EVENT_BUS_RESET_END) ev_rst_end++;
    else if (eventid == DCD_EVENT_SETUP_RECEIVED) ev_setup++;
    else ev_other++;
}
static void count(void)
{
    uint32_t sts = REG32(0x402E0144u) & REG32(0x402E0148u);   /* USBSTS & USBINTR, before TinyUSB clears */
    if (sts & (1u << 6)) n_reset++;
    if (sts & (1u << 2)) n_portchg++;
    if (REG32(0x402E0144u) & (1u << 4)) n_sei++;               /* system (DMA) error */
    if (REG32(0x402E01ACu)) n_setup++;                         /* ENDPTSETUPSTAT */
}
void USB_OTG1_IRQHandler(void) { irq_n[1]++; count(); tud_int_handler(0); }
void USB_OTG2_IRQHandler(void) { irq_n[0]++; count(); tud_int_handler(0); }

void usb_get_diag(struct usb_diag *d)
{
    d->irq112 = irq_n[0]; d->irq113 = irq_n[1];
    d->usbsts = REG32(0x402E0144u); d->portsc = REG32(0x402E0184u);
    d->setupstat = REG32(0x402E01ACu); d->usbmode = REG32(0x402E01A8u);
    d->mounted = tud_mounted();
    d->n_reset = n_reset; d->n_setup = n_setup; d->n_sei = n_sei; d->n_portchg = n_portchg;
    d->otgsc = REG32(0x402E01A4u); d->sbuscfg = REG32(0x402E0090u);
    d->n_devdesc = usb_n_devdesc; d->n_cfgdesc = usb_n_cfgdesc;
    d->prime = REG32(0x402E01B0u); d->stat = REG32(0x402E01B8u); d->complete = REG32(0x402E01BCu);
    /* endpoint 0 queue heads straight from the controller's list: qh[0] = EP0 OUT, qh[1] = EP0 IN
     * (64 bytes each): +4 current dTD, +8 next dTD, +12 token (overlay status) */
    const volatile uint32_t *qh = (const volatile uint32_t *)REG32(0x402E0158u);
    d->qh0_next = qh[2]; d->qh0_token = qh[3];
    d->qh1_cur = qh[16 + 1]; d->qh1_next = qh[16 + 2]; d->qh1_token = qh[16 + 3];
    uint32_t cur = qh[16 + 1] & ~0x1Fu;
    d->qtd_token = (cur >= 0x20000000u && cur < 0x20280000u) ? ((const volatile uint32_t *)cur)[1] : 0xFFFFFFFFu;
    d->ev_rst_start = ev_rst_start; d->ev_rst_end = ev_rst_end; d->ev_setup = ev_setup; d->ev_other = ev_other;
    d->task_ready = task_ready; d->task_calls = task_calls;
    const volatile uint8_t *sp = (const volatile uint8_t *)&qh[10];          /* qh[0] setup buffer at +0x28 */
    for (int i = 0; i < 8; i++) d->setup[i] = sp[i];
}

uint32_t tusb_time_millis_api(void)
{
    static uint32_t last, ms, frac;
    uint32_t now = DWT_CYCCNT, d = now - last;
    last = now;
    frac += d;
    ms += frac / CYCLES_PER_MS;
    frac %= CYCLES_PER_MS;
    return ms;
}

void usb_init(void)
{
    usb_hw_init();
    tusb_rhport_init_t dev = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO};
    tusb_init(0, &dev);
    /* OTGSC as stock runs it: ID pull-up only. TinyUSB sets VBUS discharge + OTG termination. */
    REG32(0x402E01A4u) = (REG32(0x402E01A4u) & ~((1u << 0) | (1u << 1) | (1u << 3))) | (1u << 5);
    NVIC_EnableIRQ(USB_OTG2_IRQn);                              /* TinyUSB enables 113 itself */
}

void usb_task(void) { task_calls++; if (tud_task_event_ready()) task_ready++; tud_task(); }
int usb_connected(void) { return tud_cdc_connected(); }
/* PORTSC1 CCS, as stock's charge logic uses it (analysis/charging_report.md): only with the port-speed bits (26-27,
 * PSPD) non-zero, i.e. after a host's bus reset and speed handshake. Issue #51: CCS alone can read 1 on a wall charger
 * (a DCP's shorted D+ / D-), which paused charging as if a computer were there. A computer that configured the pedal
 * counts whatever its speed (tud_mounted). */
int usb_host_present(void)
{
    uint32_t ps = REG32(0x402E0184u);
    return ((ps & 1u) && ((ps >> 26) & 3u)) || tud_mounted();
}

/* v57b: all of it: a reply longer than the free part of the 2 KB TX FIFO (v56's "settings": ~3 KB) goes out in
 * pieces, the USB task running while the host reads, for at most 100 ms (a host that stopped reading loses the rest,
 * as before v57b it lost all past the FIFO) */
void usb_write(const char *s)
{
    if (!tud_cdc_connected()) return;
    uint32_t n = 0;
    while (s[n]) n++;
    uint32_t t0 = DWT_CYCCNT;
    while (n) {
        uint32_t avail = tud_cdc_write_available();
        if (avail) {
            uint32_t k = n < avail ? n : avail;
            tud_cdc_write(s, k);
            tud_cdc_write_flush();
            s += k; n -= k;
            continue;
        }
        if (DWT_CYCCNT - t0 > 100u * CYCLES_PER_MS || !tud_cdc_connected()) break;
        tud_task();
    }
}

int usb_read_line(char *buf, int cap)
{
    static char line[96];
    static int len;
    while (tud_cdc_available()) {
        int c = tud_cdc_read_char();
        if (c == '\r') continue;
        if (c == '\n') {
            int n = len < cap - 1 ? len : cap - 1;
            for (int i = 0; i < n; i++) buf[i] = line[i];
            buf[n] = 0;
            len = 0;
            return 1;
        }
        if (c >= 0 && len < (int)sizeof line - 1) line[len++] = (char)c;
    }
    return 0;
}

int usb_read_raw(uint8_t *buf, int cap)
{
    uint32_t n = tud_cdc_available();
    if (n > (uint32_t)cap) n = (uint32_t)cap;
    return n ? (int)tud_cdc_read(buf, n) : 0;
}

int usb_midi_mounted(void) { return tud_midi_mounted(); }
int usb_midi_read(uint8_t pkt[4]) { return tud_midi_mounted() && tud_midi_packet_read(pkt); }
int usb_midi_write(const uint8_t pkt[4]) { return tud_midi_mounted() && tud_midi_packet_write(pkt); }
