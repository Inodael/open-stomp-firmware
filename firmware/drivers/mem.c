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

void dcache_clean_inval_all(void)
{
    if (!dcache_on()) return;
    SCB_CSSELR = 0;                                       /* level 1 data cache */
    dsb();
    uint32_t id = SCB_CCSIDR, sets = (id >> 13) & 0x7FFFu, ways = (id >> 3) & 0x3FFu;
    for (uint32_t s = 0; s <= sets; s++)
        for (uint32_t w = 0; w <= ways; w++) SCB_DCCISW = (s << 5) | (w << 30);   /* M7: 32-byte lines, 4 ways */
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
    uint32_t pm;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(pm) :: "memory");
    if (on && !dcache_on()) {
        SCB_CSSELR = 0;
        dsb();
        uint32_t id = SCB_CCSIDR, sets = (id >> 13) & 0x7FFFu, ways = (id >> 3) & 0x3FFu;
        for (uint32_t s = 0; s <= sets; s++)
            for (uint32_t w = 0; w <= ways; w++) SCB_DCISW = (s << 5) | (w << 30);   /* invalidate: nothing stale */
        dsb();
        SCB_CCR |= 1u << 16;
        dsb(); isb();
    } else if (!on && dcache_on()) {
        SCB_CCR &= ~(1u << 16);                           /* off, then write back what was dirty */
        dsb(); isb();
        SCB_CSSELR = 0;
        dsb();
        uint32_t id = SCB_CCSIDR, sets = (id >> 13) & 0x7FFFu, ways = (id >> 3) & 0x3FFu;
        for (uint32_t s = 0; s <= sets; s++)
            for (uint32_t w = 0; w <= ways; w++) SCB_DCCISW = (s << 5) | (w << 30);
        dsb(); isb();
    }
    __asm volatile("msr primask, %0" :: "r"(pm) : "memory");
}

int mpu_region(int region, uint32_t base, int size_log2, int type)
{
    if (((MPU_TYPE >> 8) & 0xFFu) <= (uint32_t)region || type < 0 || type >= MEM_TYPES || size_log2 < 5) return -1;
    uint32_t pm;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(pm) :: "memory");
    dcache_clean_inval_all();                             /* nothing of the old type stays dirty in the cache */
    MPU_RNR = (uint32_t)region;
    MPU_RASR = 0;                                         /* off while its base changes */
    MPU_RBAR = base & ~((1u << size_log2) - 1u);
    /* XN, read / write for privileged code only (v75: AP 001; was 011, everyone: unprivileged code is the effect
     * modules', which may write their own RAM only, drivers/modfx.h), on */
    MPU_RASR = (1u << 28) | (1u << 24) | attr[type] | ((uint32_t)(size_log2 - 1) << 1) | 1u;
    dsb(); isb();
    dcache_clean_inval_all();
    __asm volatile("msr primask, %0" :: "r"(pm) : "memory");   /* (interrupts as they were) */
    return 0;
}

int sdram_mem(int region, uint32_t base, int type) { return mpu_region(region, base, 20, type); }
