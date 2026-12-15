/* QSPI NOR flash access (see flash.c). Offsets are from the start of flash (0 = 0x60000000). */
#pragma once
#include <stdint.h>

#define FLASH_SIZE         0x01000000u
/* The only ranges erase/program will touch:
 *   the tail (slots 1-10, log, settings, crash record, presets 1-20): never written by stock or by any update;
 *   0x00200000..0x00690000 (slots 11-50, presets 21-100 (v33), slots 51-100 (v38)): the stock app's data, free since
 *   v32 (custom only).
 *   Our updates (mkupdate solo) write 0x00040000..0x00080000 only; the update loader (0x00020000), its staged copy
 *   (0x00180000..0x00190000), the boot program and unit config (below 0x00040000) stay out of reach. Flashing the
 *   official file would overwrite the second range (as it does stock's own user slots). */
#define FLASH_WRITABLE_LO  0x00EE0000u
#define FLASH_WRITABLE_HI  0x01000000u
#define FLASH_WRITABLE2_LO 0x00200000u
#define FLASH_WRITABLE2_HI 0x00690000u
/* v77: installed effect modules (drivers/fxstore.h), in the stock app's old resources (0x00690000..0x00E9E000: unused by
 * this firmware and by the boot program; flashing the official file writes them back) */
#define FLASH_WRITABLE3_LO 0x00700000u
#define FLASH_WRITABLE3_HI 0x00900000u
int flash_writable(uint32_t off, uint32_t len);               /* the whole range inside one writable range */

int flash_init(void);                                         /* stock's LUT, 60 MHz, 16 MB */
int flash_jedec_id(uint32_t *id);
int flash_status(uint8_t sr[2]);                              /* status registers 1 and 2 (read-only) */
int flash_read(uint32_t off, void *buf, uint32_t len);        /* anywhere */
int flash_erase_4k(uint32_t off);                             /* writable range only, 4 KB aligned */
int flash_program(uint32_t off, const void *data, uint32_t len); /* writable range only, erased first */
int flash_same(uint32_t off, const void *data, uint32_t len); /* 1: the flash there holds data (read back) */
uint32_t flash_refused(void);                                 /* calls refused by the range guard */
/* build 105: flash the app reads or runs in place (its resource area), set by the app: its cached lines are dropped
 * after every erase / program (flash.c). len 0: not (USB "restest nofix", to test that it matters). */
extern uint32_t flash_xip_base, flash_xip_len;
extern volatile uint32_t flash_beat, flash_busy;              /* v69: progress of long work; a read / write under way */
