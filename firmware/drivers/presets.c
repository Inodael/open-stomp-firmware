#include "presets.h"
#include "flash.h"
#include "rt.h"

#define PRESET_BASE  0x00F60000u
#define PRESET_BASE2 0x003E0000u                          /* presets 20.. */
#define PRESET_SIZE  0x1000u
#define LAST_LOG     0x00F58000u
#define SETTINGS_OFF 0x00F59000u                          /* pedal settings, same image format */
#define SETTINGS2_OFF 0x00F5B000u                         /* build 109: what doesn't fit the first (after the crash
                                                             record's 0x00F5A000) */
#define LOG_WORDS    (0x1000u / 4u)
#define HDR          16u                                  /* magic, version, n, crc */
#define IMAGE_MAX    (HDR + PRESET_NAME + PRESET_MAX * 20u)

_Static_assert(PRESET_BASE + 20u * PRESET_SIZE <= FLASH_WRITABLE_HI, "presets past the end of flash");
_Static_assert(PRESET_BASE2 + (PRESET_COUNT - 20u) * PRESET_SIZE <= FLASH_WRITABLE2_HI, "presets past their range");
_Static_assert(LAST_LOG >= 0x00F58000u, "the log overlaps the IR slots");
_Static_assert(SETTINGS_OFF >= LAST_LOG + 0x1000u && SETTINGS_OFF + 0x1000u <= PRESET_BASE, "settings overlap");
_Static_assert(SETTINGS2_OFF >= SETTINGS_OFF + 0x2000u && SETTINGS2_OFF + 0x1000u <= PRESET_BASE, "settings 2 overlap");

static uint8_t img[IMAGE_MAX] __attribute__((section(".tuner.io"), aligned(4)));   /* v48: cold; DTCM and OCRAM are
                       full: the tuner's cached SDRAM (app.ld, MPU region 11 from perf_apply, before any preset code) */

uint32_t preset_offset(int i)
{
    if (i < 0 || i >= PRESET_COUNT) return 0;
    return i < 20 ? PRESET_BASE + (uint32_t)i * PRESET_SIZE : PRESET_BASE2 + (uint32_t)(i - 20) * PRESET_SIZE;
}


/* Reads the image at off into img and checks it. Returns the image length, 0 if empty or damaged, < 0 on error. */
static int load_image_at(uint32_t off)
{
    if (!off) return -1;
    int r = flash_read(off, img, HDR);
    if (r) return r;
    if (img[0] != 'O' || img[1] != 'S' || img[2] != 'P' || img[3] != 'R' || rd32le(img + 4) != 1) return 0;
    uint32_t n = rd32le(img + 8);
    if (n > PRESET_MAX) return 0;
    uint32_t len = HDR + PRESET_NAME + n * 20u;
    r = flash_read(off + HDR, img + HDR, len - HDR);
    if (r) return r;
    if (crc32_image(img + HDR, len - HDR, CRC_NO_SKIP) != rd32le(img + 12)) return 0;
    return (int)len;
}
static int load_image(int i) { return load_image_at(preset_offset(i)); }
static void image_name(char name[PRESET_NAME])            /* the loaded image's name, always terminated */
{
    for (int k = 0; k < PRESET_NAME; k++) name[k] = (char)img[HDR + k];
    name[PRESET_NAME - 1] = 0;
}

int preset_info(int i, char name[PRESET_NAME])
{
    int len = load_image(i);
    if (len <= 0) return len;
    image_name(name);
    return 1;
}

static int read_at(uint32_t off, struct preset *p)
{
    int len = load_image_at(off);
    if (len < 0) return len;
    if (len == 0) return -2;
    image_name(p->name);
    p->n = rd32le(img + 8);
    const uint8_t *e = img + HDR + PRESET_NAME;
    for (uint32_t k = 0; k < p->n; k++, e += 20) {
        for (int c = 0; c < PRESET_KEY; c++) p->e[k].key[c] = (char)e[c];
        p->e[k].key[PRESET_KEY - 1] = 0;
        uint32_t b = rd32le(e + PRESET_KEY);
        __builtin_memcpy(&p->e[k].v, &b, 4);
    }
    return 0;
}
int preset_read(int i, struct preset *p) { return read_at(preset_offset(i), p); }

static int write_at(uint32_t off, const struct preset *p)
{
    if (!off || p->n > PRESET_MAX) return -1;
    uint32_t len = HDR + PRESET_NAME + p->n * 20u;
    for (uint32_t k = 0; k < len; k++) img[k] = 0;
    img[0] = 'O'; img[1] = 'S'; img[2] = 'P'; img[3] = 'R';
    wr32le(img + 4, 1);
    wr32le(img + 8, p->n);
    for (int k = 0; k < PRESET_NAME - 1 && p->name[k]; k++) img[HDR + k] = (uint8_t)p->name[k];
    uint8_t *e = img + HDR + PRESET_NAME;
    for (uint32_t k = 0; k < p->n; k++, e += 20) {
        for (int c = 0; c < PRESET_KEY - 1 && p->e[k].key[c]; c++) e[c] = (uint8_t)p->e[k].key[c];
        uint32_t b;
        __builtin_memcpy(&b, &p->e[k].v, 4);
        wr32le(e + PRESET_KEY, b);
    }
    wr32le(img + 12, crc32_image(img + HDR, len - HDR, CRC_NO_SKIP));
    int r = flash_erase_4k(off);
    if (!r) r = flash_program(off, img, len);
    if (r) return r;
    return flash_same(off, img, len) ? 0 : -30;                 /* read back and compare */
}
int preset_write(int i, const struct preset *p) { return write_at(preset_offset(i), p); }
int settings_read(struct preset *p) { return read_at(SETTINGS_OFF, p); }
int settings_write(const struct preset *p) { return write_at(SETTINGS_OFF, p); }
int settings2_read(struct preset *p) { return read_at(SETTINGS2_OFF, p); }
int settings2_write(const struct preset *p) { return p->n ? write_at(SETTINGS2_OFF, p) : flash_erase_4k(SETTINGS2_OFF); }

int preset_delete(int i)
{
    uint32_t off = preset_offset(i);
    return off ? flash_erase_4k(off) : -1;
}

/* ---- "last used" log: record = 0x5A | i << 8 | ~i << 16 | 0xA5 << 24; 0xFFFFFFFF = free ---------- */
static int log_next = -1;                                  /* next free record, once scanned */

static int log_scan(int *last)
{
    uint8_t buf[256];
    int next = 0;
    *last = -1;
    for (uint32_t q = 0; q < 0x1000u; q += sizeof buf) {
        int r = flash_read(LAST_LOG + q, buf, sizeof buf);
        if (r) return r;
        for (uint32_t k = 0; k < sizeof buf; k += 4) {
            uint32_t w = rd32le(buf + k);
            if (w == 0xFFFFFFFFu) continue;
            next = (int)((q + k) / 4u) + 1;                    /* after the last written word */
            uint32_t i = (w >> 8) & 0xFFu;
            if ((w & 0xFFu) == 0x5Au && (w >> 24) == 0xA5u && ((w >> 16) & 0xFFu) == (~i & 0xFFu))
                *last = (int)i;
        }
    }
    log_next = next;
    return 0;
}

int preset_last(void)
{
    int last;
    if (log_scan(&last)) return -1;
    return last >= 0 && last < PRESET_COUNT ? last : -1;
}

int preset_set_last(int i)
{
    if (i < 0 || i >= PRESET_COUNT) return -1;
    int last, r;
    if (log_next < 0 && (r = log_scan(&last))) return r;
    if (log_next >= (int)LOG_WORDS) {
        if ((r = flash_erase_4k(LAST_LOG))) return r;
        log_next = 0;
    }
    uint8_t w[4];
    wr32le(w, 0x5Au | (uint32_t)i << 8 | (~(uint32_t)i & 0xFFu) << 16 | 0xA5u << 24);
    r = flash_program(LAST_LOG + (uint32_t)log_next * 4u, w, 4);
    log_next++;
    return r;
}
