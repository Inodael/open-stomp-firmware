/* QSPI NOR (ZB25VQ128, 16 MB) access through FlexSPI IP commands.
 *
 * Mirrors the stock app exactly (analysis/flash-write.md): its 8-sequence LUT at index 0, FlexSPI
 * clock divider /8 (60 MHz), flash size 16 MB, NXP SDK transfer sequence (clear instruction pointer,
 * clear errors and FIFOs, address, sequence + size, trigger, FIFO at the watermark, wait idle, check
 * errors), write enable before and status polling after every erase/program, then a FlexSPI soft
 * reset so the AHB side never serves stale data.
 *
 * SAFETY: every erase and program goes through issue_write(), which refuses (before touching any
 * register) anything not wholly inside one of the two writable ranges (flash.h): the tail, and the stock app's
 * former data area. Never the boot program, the update loader or its staged copy, or our app. Reads may go anywhere.
 * Everything runs from ITCM; nothing executes from or reads flash over AHB while a command runs. */
#include "flash.h"
#include "mem.h"
#include "rt.h"

#define FX           0x402A8000u
#define MCR0         REG32(FX + 0x000)
#define INTR         REG32(FX + 0x014)
#define LUTKEY       REG32(FX + 0x018)
#define LUTCR        REG32(FX + 0x01C)
#define FLSHA1CR0    REG32(FX + 0x060)
#define FLSHA1CR2    REG32(FX + 0x080)
#define IPCR0        REG32(FX + 0x0A0)
#define IPCR1        REG32(FX + 0x0A4)
#define IPCMD        REG32(FX + 0x0B0)
#define IPRXFCR      REG32(FX + 0x0B8)
#define IPTXFCR      REG32(FX + 0x0BC)
#define STS0         REG32(FX + 0x0E0)
#define IPRXFSTS     REG32(FX + 0x0F0)
#define RFDR(i)      REG32(FX + 0x100 + 4 * (i))
#define TFDR(i)      REG32(FX + 0x180 + 4 * (i))
#define LUT(i)       REG32(FX + 0x200 + 4 * (i))
#define CCM_CSCMR1   REG32(0x400FC01Cu)

#define INTR_IPCMDGE  (1u << 1)
#define INTR_IPCMDERR (1u << 3)
#define INTR_IPRXWA   (1u << 5)
#define INTR_IPTXWE   (1u << 6)
#define INTR_SEQTMO   (1u << 11)
#define INTR_ERRORS   (INTR_IPCMDGE | INTR_IPCMDERR | INTR_SEQTMO)

/* sequences of the stock LUT */
enum { SEQ_READ = 0, SEQ_ERASE4K = 1, SEQ_ERASE64K = 2, SEQ_PROGRAM = 3, SEQ_WREN = 4, SEQ_STATUS = 5, SEQ_JEDEC = 6,
       SEQ_STATUS2 = 7 };
/* The flash chip's standard single-line SPI NOR commands (any JEDEC SPI NOR datasheet), in the FlexSPI LUT encoding
 * (i.MX RT1040 reference manual: each 16-bit instruction is opcode << 10 | pads << 8 | operand; CMD_SDR 0x01,
 * RADDR_SDR 0x02 with 24 address bits, WRITE_SDR 0x08, READ_SDR 0x09, DUMMY_SDR 0x0C), 8 sequences x 4 words:
 *   0 read: 0x0B fast read, 24-bit address, 8 dummy cycles, read      4 write enable: 0x06
 *   1 erase 4 KB: 0x20, address                                        5 status register 1: 0x05, read (WIP)
 *   2 erase 64 KB: 0xD8, address                                       6 JEDEC id: 0x9F, read
 *   3 page program: 0x02, address, write                               7 status register 2: 0x35, read
 * The same values as the stock firmware's generic table (it was checked against it, tests/emu_flash.py), which
 * works on any SPI NOR; sequence 7 is used read-only, to report the protection bits. */
static const uint32_t stock_lut[32] = {
    0x0818040b, 0x24043008, 0x00000000, 0x00000000, 0x08180420, 0x00000000, 0x00000000, 0x00000000,
    0x081804d8, 0x00000000, 0x00000000, 0x00000000, 0x08180402, 0x00002000, 0x00000000, 0x00000000,
    0x00000406, 0x00000000, 0x00000000, 0x00000000, 0x24040405, 0x00000000, 0x00000000, 0x00000000,
    0x2404049f, 0x00000000, 0x00000000, 0x00000000, 0x24040435, 0x00000000, 0x00000000, 0x00000000,
};

enum { CMD = 0, READ = 2, WRITE = 3 };

static int ready;
static volatile uint32_t refused;
/* v69: flash_beat goes up as long work progresses (each read piece, each status poll), so a long read or erase isn't
 * taken for a hang; flash_busy is non-zero while a read or write is under way, when an interrupt must not use the
 * flash (its own commands would mix with the ones in progress). */
volatile uint32_t flash_beat, flash_busy;
uint32_t flash_xip_base, flash_xip_len;

static void wait_idle(void)
{
    for (uint32_t t = 0; (STS0 & 3u) != 3u && t < 10000000u; t++) { }   /* SEQIDLE and ARBIDLE */
}

static int check_errors(void)
{
    uint32_t e = INTR & INTR_ERRORS;
    if (!e) return 0;
    INTR = e;
    IPTXFCR |= 1u;
    IPRXFCR |= 1u;
    return -10;
}

/* One IP command (the SDK's FLEXSPI_TransferBlocking for port A1). */
static int transfer(uint32_t addr, int type, int seq, uint8_t *data, uint32_t size)
{
    FLSHA1CR2 |= 1u << 31;                                  /* clear instruction pointer */
    INTR = INTR_ERRORS | (1u << 2) | (1u << 4);
    IPCR0 = addr;
    IPTXFCR |= 1u;
    IPRXFCR |= 1u;
    IPCR1 = (type == CMD ? 0u : (size & 0xFFFFu)) | ((uint32_t)seq << 16);   /* one sequence */
    IPCMD |= 1u;
    if (type == WRITE) {
        uint32_t wm = ((IPTXFCR & 0x3Fu) >> 2) + 1u;        /* 64-bit words per watermark */
        while (size) {
            uint32_t t = 0;
            while (!(INTR & INTR_IPTXWE)) if (++t > 10000000u || (INTR & INTR_ERRORS)) return check_errors() ? -11 : -12;
            uint32_t chunk = size < wm * 8u ? size : wm * 8u, words = (chunk + 3u) / 4u;
            for (uint32_t i = 0; i < words; i++) {
                uint32_t v = 0;
                for (uint32_t b = 0; b < 4 && i * 4 + b < chunk; b++) v |= (uint32_t)data[i * 4 + b] << (8 * b);
                TFDR(i) = v;
            }
            INTR = INTR_IPTXWE;                             /* push */
            data += chunk; size -= chunk;
        }
    } else if (type == READ) {
        uint32_t wm = ((IPRXFCR & 0x3Fu) >> 2) + 1u;
        while (size) {
            uint32_t t = 0, chunk;
            if (size < wm * 8u) {
                while (((IPRXFSTS & 0xFFu) * 8u) < size) if (++t > 10000000u || (INTR & INTR_ERRORS)) return check_errors() ? -13 : -14;
                chunk = size;
            } else {
                while (!(INTR & INTR_IPRXWA)) if (++t > 10000000u || (INTR & INTR_ERRORS)) return check_errors() ? -15 : -16;
                chunk = wm * 8u;
            }
            for (uint32_t i = 0; i * 4 < chunk; i++) {
                uint32_t v = RFDR(i);
                for (uint32_t b = 0; b < 4 && i * 4 + b < chunk; b++) data[i * 4 + b] = (uint8_t)(v >> (8 * b));
            }
            INTR = INTR_IPRXWA;                             /* pop */
            data += chunk; size -= chunk;
        }
    }
    wait_idle();
    return check_errors();
}

static void soft_reset(void)
{
    MCR0 |= 1u;
    for (uint32_t t = 0; (MCR0 & 1u) && t < 10000000u; t++) { }
}

static int wait_ready(uint32_t timeout_ms)
{
    uint32_t start = DWT_CYCCNT;
    for (;;) {
        uint8_t st[4] = {0};
        int r = transfer(0, READ, SEQ_STATUS, st, 1);
        if (r) return r;
        flash_beat++;
        if (!(st[0] & 1u)) return 0;                        /* WIP clear */
        if ((uint32_t)(DWT_CYCCNT - start) > timeout_ms * CYCLES_PER_MS) return -20;
    }
}

int flash_init(void)
{
    wait_idle();
    LUTKEY = 0x5AF05AF0u; LUTCR = 2u;                       /* unlock */
    for (int i = 0; i < 32; i++) LUT(i) = stock_lut[i];
    LUTKEY = 0x5AF05AF0u; LUTCR = 1u;                       /* lock */
    CCM_CSCMR1 |= 7u << 23;                                 /* FLEXSPI_PODF /8: 60 MHz, as stock */
    FLSHA1CR0 = 16384u;                                     /* 16 MB in KB, as stock */
    soft_reset();
    ready = 1;
    /* Only a real 16 MB chip answering its JEDEC id enables the driver (writes included). */
    uint32_t id = 0;
    if (flash_jedec_id(&id) || (id & 0xFFu) != 0x18u || (id >> 16) == 0x00u || (id >> 16) == 0xFFu) {
        ready = 0;
        return -7;
    }
    return 0;
}

uint32_t flash_refused(void) { return refused; }

int flash_jedec_id(uint32_t *id)
{
    uint8_t b[4] = {0};
    if (!ready) return -1;
    int r = transfer(0, READ, SEQ_JEDEC, b, 3);
    *id = (uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2];
    return r;
}

int flash_status(uint8_t sr[2])
{
    uint8_t a[4] = {0}, b[4] = {0};
    if (!ready) return -1;
    int r = transfer(0, READ, SEQ_STATUS, a, 1);
    if (!r) r = transfer(0, READ, SEQ_STATUS2, b, 1);
    sr[0] = a[0]; sr[1] = b[0];
    return r;
}

int flash_read(uint32_t off, void *buf, uint32_t len)
{
    if (!ready) return -1;
    if (off >= FLASH_SIZE || len > FLASH_SIZE - off) return -2;
    uint8_t *p = buf;
    int r = 0;
    flash_busy++;
    while (len && !r) {
        uint32_t n = len > 128u ? 128u : len;
        r = transfer(off, READ, SEQ_READ, p, n);
        off += n; p += n; len -= n;
        flash_beat++;
    }
    flash_busy--;
    return r;
}

int flash_writable(uint32_t off, uint32_t len)
{
    return (off >= FLASH_WRITABLE_LO && off < FLASH_WRITABLE_HI && len <= FLASH_WRITABLE_HI - off) ||
           (off >= FLASH_WRITABLE2_LO && off < FLASH_WRITABLE2_HI && len <= FLASH_WRITABLE2_HI - off) ||
           (off >= FLASH_WRITABLE3_LO && off < FLASH_WRITABLE3_HI && len <= FLASH_WRITABLE3_HI - off);
}

/* The only path to erase/program. Checks the range first, every time. */
static int issue_write(int seq, uint32_t off, uint8_t *data, uint32_t len)
{
    if (!ready) return -1;
    if (!flash_writable(off, len)) {
        refused++;
        return -3;
    }
    if (seq == SEQ_ERASE4K && ((off & 0xFFFu) || len != 0x1000u)) { refused++; return -4; }
    if (seq == SEQ_PROGRAM && (len == 0 || len > 256u || ((off & 0xFFu) + len) > 256u)) { refused++; return -5; }
    if (seq != SEQ_ERASE4K && seq != SEQ_PROGRAM) { refused++; return -6; }
    flash_busy++;
    int r = transfer(off, CMD, SEQ_WREN, 0, 0);
    if (!r) r = transfer(off, seq == SEQ_PROGRAM ? WRITE : CMD, seq, data, seq == SEQ_PROGRAM ? len : 0);
    if (!r) r = wait_ready(seq == SEQ_ERASE4K ? 2000u : 50u);
    soft_reset();
    /* build 105: the CPU may read ahead (speculatively) from the flash while it is busy with the erase / program, and
     * then gets garbage. With the D-cache on, such a line stays cached: the resource area's code and data (run and read
     * in place, app.ld) would then be wrong until it is evicted (build 104 crashed on a veneer's address). Drop them. */
    if (flash_xip_len) { dcache_inval((const void *)flash_xip_base, flash_xip_len); icache_inval(); }
    flash_busy--;
    return r;
}

int flash_erase_4k(uint32_t off) { return issue_write(SEQ_ERASE4K, off, 0, 0x1000u); }

/* Read back and compare, 256 bytes at a time (after a program: did it take?) */
int flash_same(uint32_t off, const void *data, uint32_t len)
{
    const uint8_t *d = data;
    uint8_t b[256];
    for (uint32_t k = 0; k < len; k += sizeof b) {
        uint32_t n = len - k < sizeof b ? len - k : (uint32_t)sizeof b;
        if (flash_read(off + k, b, n)) return 0;
        for (uint32_t i = 0; i < n; i++) if (b[i] != d[k + i]) return 0;
    }
    return 1;
}

int flash_program(uint32_t off, const void *data, uint32_t len)
{
    /* the whole request must be writable: never write part of it and then refuse the rest */
    if (!flash_writable(off, len)) {
        refused++;
        return -3;
    }
    const uint8_t *p = data;
    while (len) {
        uint32_t room = 256u - (off & 0xFFu), n = len < room ? len : room;
        int r = issue_write(SEQ_PROGRAM, off, (uint8_t *)p, n);
        if (r) return r;
        off += n; p += n; len -= n;
    }
    return 0;
}
