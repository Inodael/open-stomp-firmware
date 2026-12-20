/* Saved presets in the flash tail (see flash.h and slots.h, which owns 0x00EE0000..0x00F58000):
 *   0x00F58000           "last used" log: one 4 KB sector of 4-byte records, appended, erased when full
 *   0x00F59000           pedal settings: one image like a preset's (name unused)
 *   0x00F5B000           build 109: the settings that don't fit it (the same format; erased when none)
 *   0x00F5C000           build 163 (#98): each NAM model's Normalize (apps/v7-ui/levels.h)
 *   0x00F60000 + i*4 KB  preset i < 20 (as before v33)
 *   0x003E0000 + (i-20)*4 KB  preset i >= 20 (0x003E0000 .. 0x00430000; free since v32, flash.h)
 * A preset stores its parameters by name, so presets keep working when the firmware adds or drops a
 * parameter: a name the firmware doesn't know is ignored, and a parameter the preset lacks keeps its
 * default.
 * Image: "OSPR", u32 version 1, u32 n, u32 crc32 of everything after this field, name[24],
 *        then n x {key[16], float} (little endian). */
#pragma once
#include <stdint.h>

#define PRESET_COUNT 100
#define PRESET_NAME  24                 /* bytes, including the terminating 0 */
#define PRESET_KEY   16
#define PRESET_MAX   200                /* parameters per preset (an image: 40 + 20 per parameter <= 4 KB) */

struct preset_entry { char key[PRESET_KEY]; float v; };
struct preset {
    char name[PRESET_NAME];
    uint32_t n;
    struct preset_entry e[PRESET_MAX];
};

uint32_t preset_offset(int i);                       /* 0: no such preset */
/* 1: used (name filled in), 0: empty, < 0: flash error. Checks the whole image. */
int preset_info(int i, char name[PRESET_NAME]);
int preset_read(int i, struct preset *p);            /* 0, -2 empty or damaged, other < 0: flash error */
int preset_write(int i, const struct preset *p);     /* erase, program, read back and compare */
int preset_delete(int i);
int settings_read(struct preset *p);                 /* like preset_read: 0, -2 none saved, < 0 error */
int settings_write(const struct preset *p);
int settings2_read(struct preset *p);                /* build 109: the second settings image (-2: none) */
int settings2_write(const struct preset *p);         /* n == 0: erases it */
int preset_last(void);                               /* the last preset recorded, or -1 */
int preset_set_last(int i);
