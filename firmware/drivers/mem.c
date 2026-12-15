/* SDRAM memory types and D-cache maintenance: see mem.h. */
#include "mem.h"
#include "rt.h"

#define SCB_CCR     REG32(0xE000ED14u)
#define SCB_CCSIDR  REG32(0xE000ED80u)
#define SCB_CSSELR  REG32(0xE000ED84u)
#define SCB_DCCMVAC REG32(0xE000EF68u)
#define SCB_DCCISW  REG32(0xE000EF74u)
#define SCB_DCISW   REG32(0xE000EF60u)
#define MPU_TYPE    REG32(0xE000ED90u)
#define MPU_RNR     REG32(0xE000ED98u)
#define MPU_RBAR    REG32(0xE000ED9Cu)
#define MPU_RASR    REG32(0xE000EDA0u)

static inline void dsb(void) { __asm volatile("dsb" ::: "memory"); }
static inline void isb(void) { __asm volatile("isb" ::: "memory"); }
static int dcache_on(void) { return (SCB_CCR >> 16) & 1u; }

/* Every line of the level 1 data cache through one set / way operation register (M7: 32-byte lines; the counts from
 * CCSIDR) */
static void dcache_all(volatile uint32_t *op)
{
    SCB_CSSELR = 0;                                       /* level 1 data cache */
    dsb();
    uint32_t id = SCB_CCSIDR, sets = (id >> 13) & 0x7FFFu, ways = (id >> 3) & 0x3FFu;
    for (uint32_t s = 0; s <= sets; s++)
        for (uint32_t w = 0; w <= ways; w++) *op = (s << 5) | (w << 30);
    dsb(); isb();
}

void dcache_clean_inval_all(void)
{
    if (dcache_on()) dcache_all(&SCB_DCCISW);
}

#define SCB_DCIMVAC REG32(0xE000EF5Cu)
#define SCB_ICIALLU REG32(0xE000EF50u)
/* build 105: the instruction cache. The boot program turns it off and nothing turned it on: code run in place from the
 * flash (UI_COLD, app.ld) was fetched over the 60 MHz flash bus for every instruction, a Settings redraw took up to
 * 2 s (and the hang watch fired). ITCM code is not cached (a TCM), so only that code changes speed. */
void icache_on(void)
{
    dsb(); isb();
    SCB_ICIALLU = 0;
    dsb(); isb();
    SCB_CCR |= 1u << 17;
    dsb(); isb();
}
void icache_inval(void)
{
    if (!((SCB_CCR >> 17) & 1u)) return;
    dsb();
    SCB_ICIALLU = 0;
    dsb(); isb();
}
void dcache_inval(const volatile void *p, uint32_t bytes)
{
    if (!dcache_on() || !bytes) return;
    uint32_t a = (uint32_t)p & ~31u, e = (uint32_t)p + bytes;
    dsb();
    for (; a < e; a += 32) SCB_DCIMVAC = a;
    dsb(); isb();
}

void dcache_clean(const volatile void *p, uint32_t bytes)
{
    if (!dcache_on() || !bytes) return;
    uint32_t a = (uint32_t)p & ~31u, e = (uint32_t)p + bytes;
    dsb();
    for (; a < e; a += 32) SCB_DCCMVAC = a;
    dsb();
}

/* RASR TEX / C / B: Device (boot's 0x80000000 region: TEX 010), Normal uncached (TEX 001), write-through no write
 * allocate (C), write-back read / write allocate (TEX 001 C B; stock's SDRAM region is write-back without write allocate). */
static const uint32_t attr[MEM_TYPES] = {2u << 19, 1u << 19, 1u << 17, (1u << 19) | (1u << 17) | (1u << 16)};

int dcache_enabled(void) { return dcache_on(); }

/* The boot program turns both caches off before it starts the app (analysis/boot: FUN_60004bf4 -> FUN_60004b7e,
 * FUN_60004ba0) and nothing turned them on again: the app ran with no data cache at all (v35 benchmarks). */
void dcache_set(int on)
{
    uint32_t pm = irq_save();
    if (on && !dcache_on()) {
        dcache_all(&SCB_DCISW);                           /* invalidate: nothing stale */
        SCB_CCR |= 1u << 16;
        dsb(); isb();
    } else if (!on && dcache_on()) {
        SCB_CCR &= ~(1u << 16);                           /* off, then write back what was dirty */
        dsb(); isb();
        dcache_all(&SCB_DCCISW);
    }
    irq_restore(pm);
}

int mpu_region(int region, uint32_t base, int size_log2, int type)
{
    if (((MPU_TYPE >> 8) & 0xFFu) <= (uint32_t)region || type < 0 || type >= MEM_TYPES || size_log2 < 5) return -1;
    uint32_t pm = irq_save();
    dcache_clean_inval_all();                             /* nothing of the old type stays dirty in the cache */
    MPU_RNR = (uint32_t)region;
    MPU_RASR = 0;                                         /* off while its base changes */
    MPU_RBAR = base & ~((1u << size_log2) - 1u);
    /* XN, read / write for privileged code only (v75: AP 001; was 011, everyone: unprivileged code is the effect
     * modules', which may write their own RAM only, drivers/modfx.h), on */
    MPU_RASR = (1u << 28) | (1u << 24) | attr[type] | ((uint32_t)(size_log2 - 1) << 1) | 1u;
    dsb(); isb();
    dcache_clean_inval_all();
    irq_restore(pm);                                      /* (interrupts as they were) */
    return 0;
}

int sdram_mem(int region, uint32_t base, int type) { return mpu_region(region, base, 20, type); }
