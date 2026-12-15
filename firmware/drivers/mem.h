/* SDRAM memory types (MPU) and D-cache maintenance (v35, analysis/ui-speed.md).
 * The boot program's MPU makes all of 0x80000000..0xBFFFFFFF Device (uncached, one bus access per load / store);
 * the stock app makes its SDRAM cacheable. sdram_mem() gives a 1 MB piece of the SDRAM its own type. */
#pragma once
#include <stdint.h>

enum { MEM_DEVICE, MEM_UNCACHED, MEM_WT, MEM_WB, MEM_TYPES };   /* as boot / Normal uncached / write-through / write-back */

/* MPU region `region` (8, 9: above the boot program's 0..7) = 1 MB at base (1 MB aligned) as `type`. Interrupts are
 * off for the change; the D-cache is cleaned and invalidated around it. Returns -1 if the MPU has no such region. */
int sdram_mem(int region, uint32_t base, int type);
int mpu_region(int region, uint32_t base, int size_log2, int type);   /* 2^size_log2 bytes (>= 32) */
void dcache_set(int on);                                    /* the D-cache on / off (off at boot: mem.c) */
int dcache_enabled(void);
void dcache_clean(const volatile void *p, uint32_t bytes);   /* write dirty lines back (before a DMA reads them) */
void dcache_clean_inval_all(void);
/* build 105: drop the lines of p..p+bytes without writing them back: only for memory nothing writes through the cache
 * (the flash, after an erase or program) */
void dcache_inval(const volatile void *p, uint32_t bytes);
void icache_on(void);                                       /* build 105: the instruction cache on (off at boot) */
void icache_inval(void);                                    /* build 105: drop every cached instruction */
