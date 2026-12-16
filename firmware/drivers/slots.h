/* Saved NAM models and IRs (see flash.h), 100 + 100 slots (50 + 50 before v38):
 *   NAM slot i < 10: 0x00EE0000 + i * 16 KB          (0x00EE0000 .. 0x00F08000, the tail, as before v33)
 *   IR  slot i < 10: 0x00F08000 + i * 32 KB          (0x00F08000 .. 0x00F58000)
 *   NAM slot i >= 10: 0x00200000 + (i - 10) * 16 KB  (0x00200000 .. 0x002A0000, free since v32)
 *   IR  slot i >= 10: 0x002A0000 + (i - 10) * 32 KB  (0x002A0000 .. 0x003E0000)
 *   NAM slot i >= 50: 0x00430000 + (i - 50) * 16 KB  (0x00430000 .. 0x004F8000, v38: stock leftovers, unused since v32)
 *   IR  slot i >= 50: 0x004F8000 + (i - 50) * 32 KB  (0x004F8000 .. 0x00690000)
 * Each slot holds a slot image (tools/nam2os.py slot_image): 72-byte header, then the payload. The name may run into
 * the header's 16 reserved bytes (v37: up to 47 characters, NUL-terminated; older images have zeros there). A slot
 * whose header is not a valid image (blank, or the leftover from the first selector install) is empty. */
#pragma once
#include <stdint.h>

#define SLOT_COUNT     100
#define SLOT_KIND_NAM  1
#define SLOT_KIND_IR   2
#define SLOT_HDR_SIZE  72u

struct slot_info {
    int used;
    uint32_t payload_len, payload_crc;
    float loudness;
    char name[48];             /* "Model | Variant" or a plain name (v37: the header's name[32] + its 16 reserved bytes) */
};

uint32_t slot_offset(int kind, int i);
uint32_t slot_capacity(int kind);                           /* bytes per slot incl. header */
int slot_info(int kind, int i, struct slot_info *out);      /* reads the header only */
/* Reads the payload into buf (cap bytes) and checks its CRC. Returns the length, or < 0. */
int slot_load(int kind, int i, void *buf, uint32_t cap);
/* image = header + payload (as received over USB). Erase, program, read back and compare. */
int slot_save(int kind, int i, const uint8_t *image, uint32_t len);
int slot_delete(int kind, int i);                           /* erases the header sector */
int slot_rename(int kind, int i, const char *name, uint8_t *sec);   /* build 139: the first 4 KB sector rewritten */
