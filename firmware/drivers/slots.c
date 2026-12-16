#include "slots.h"
#include "flash.h"
#include "rt.h"

#define NAM_BASE 0x00EE0000u
#define NAM_SIZE 0x4000u
#define IR_BASE  0x00F08000u
#define IR_SIZE  0x8000u
#define NAM_BASE2 0x00200000u                              /* slots 10.. (slots.h) */
#define IR_BASE2  0x002A0000u
#define NAM_BASE3 0x00430000u                              /* slots 50.. (v38, slots.h) */
#define IR_BASE3  0x004F8000u
_Static_assert(NAM_BASE2 + 40 * NAM_SIZE <= IR_BASE2, "NAM slots run into the IR slots");
_Static_assert(IR_BASE2 + 40 * IR_SIZE <= 0x003E0000u, "IR slots run into the presets");
_Static_assert(NAM_BASE3 + (SLOT_COUNT - 50) * NAM_SIZE <= IR_BASE3, "NAM slots 51.. run into the IR slots");
_Static_assert(IR_BASE3 + (SLOT_COUNT - 50) * IR_SIZE <= FLASH_WRITABLE2_HI, "IR slots 51.. past the writable range");

uint32_t slot_offset(int kind, int i)
{
    if (i < 0 || i >= SLOT_COUNT) return 0;
    if (i >= 50)
        return kind == SLOT_KIND_NAM ? NAM_BASE3 + (uint32_t)(i - 50) * NAM_SIZE :
               kind == SLOT_KIND_IR  ? IR_BASE3 + (uint32_t)(i - 50) * IR_SIZE : 0;
    if (i >= 10)
        return kind == SLOT_KIND_NAM ? NAM_BASE2 + (uint32_t)(i - 10) * NAM_SIZE :
               kind == SLOT_KIND_IR  ? IR_BASE2 + (uint32_t)(i - 10) * IR_SIZE : 0;
    return kind == SLOT_KIND_NAM ? NAM_BASE + (uint32_t)i * NAM_SIZE :
           kind == SLOT_KIND_IR  ? IR_BASE + (uint32_t)i * IR_SIZE : 0;
}

uint32_t slot_capacity(int kind) { return kind == SLOT_KIND_NAM ? NAM_SIZE : kind == SLOT_KIND_IR ? IR_SIZE : 0; }


static int parse_header(int kind, const uint8_t *h, struct slot_info *out)
{
    out->used = 0;
    if (h[0] != 'O' || h[1] != 'S' || h[2] != 'S' || h[3] != 'B' || rd32le(h + 4) != 1) return 0;
    if ((int)rd32le(h + 8) != kind) return 0;
    uint32_t plen = rd32le(h + 12);
    if (plen == 0 || plen > slot_capacity(kind) - SLOT_HDR_SIZE) return 0;
    out->payload_len = plen;
    out->payload_crc = rd32le(h + 16);
    uint32_t lb = rd32le(h + 20);
    __builtin_memcpy(&out->loudness, &lb, 4);
    for (int i = 0; i < 47; i++) out->name[i] = (char)h[24 + i];   /* name[32] + reserved[16] (v37) */
    out->name[47] = 0;
    out->used = 1;
    return 1;
}

int slot_info(int kind, int i, struct slot_info *out)
{
    uint32_t off = slot_offset(kind, i);
    uint8_t h[SLOT_HDR_SIZE];
    out->used = 0;
    if (!off) return -1;
    int r = flash_read(off, h, sizeof h);
    if (r) return r;
    parse_header(kind, h, out);
    return 0;
}

int slot_load(int kind, int i, void *buf, uint32_t cap)
{
    struct slot_info si;
    int r = slot_info(kind, i, &si);
    if (r) return r;
    if (!si.used) return -2;
    if (si.payload_len > cap) return -3;
    r = flash_read(slot_offset(kind, i) + SLOT_HDR_SIZE, buf, si.payload_len);
    if (r) return r;
    if (crc32_image((const uint8_t *)buf, si.payload_len, CRC_NO_SKIP) != si.payload_crc) return -4;
    return (int)si.payload_len;
}

int slot_save(int kind, int i, const uint8_t *image, uint32_t len)
{
    uint32_t off = slot_offset(kind, i);
    struct slot_info si;
    if (!off || len < SLOT_HDR_SIZE || len > slot_capacity(kind)) return -1;
    if (!parse_header(kind, image, &si) || si.payload_len + SLOT_HDR_SIZE != len) return -2;
    if (crc32_image(image + SLOT_HDR_SIZE, si.payload_len, CRC_NO_SKIP) != si.payload_crc) return -3;
    for (uint32_t s = 0; s < (len + 0xFFFu) / 0x1000u; s++) {
        int r = flash_erase_4k(off + s * 0x1000u);
        if (r) return r;
    }
    int r = flash_program(off, image, len);
    if (r) return r;
    return flash_same(off, image, len) ? 0 : -30;           /* read back and compare */
}

/* build 139: rename slot i in place. Only its first 4 KB sector is rewritten (read, the name changed, erased,
 * programmed, compared): the payload past it and a NAM slot's fitted filter (its last sector) stay as they are. The
 * name: printable ASCII (others become '?'), up to 47 characters. sec: a 4 KB buffer. */
int slot_rename(int kind, int i, const char *name, uint8_t *sec)
{
    uint32_t off = slot_offset(kind, i);
    struct slot_info si;
    if (!off) return -1;
    int r = flash_read(off, sec, 0x1000u);
    if (r) return r;
    if (!parse_header(kind, sec, &si)) return -2;            /* empty, or not a slot image */
    int n = 0;
    for (; n < 47 && name[n]; n++) sec[24 + n] = name[n] >= 32 && name[n] < 127 ? (uint8_t)name[n] : '?';
    if (!n) return -5;
    for (int k = n; k < 48; k++) sec[24 + k] = 0;
    r = flash_erase_4k(off);
    if (r) return r;
    r = flash_program(off, sec, 0x1000u);
    if (r) return r;
    return flash_same(off, sec, 0x1000u) ? 0 : -30;
}

int slot_delete(int kind, int i)
{
    uint32_t off = slot_offset(kind, i);
    return off ? flash_erase_4k(off) : -1;
}
