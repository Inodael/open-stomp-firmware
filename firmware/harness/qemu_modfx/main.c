/* The module sandbox (drivers/modfx.c) on a Cortex-M7 with a real MPU and exceptions: QEMU's mps2-an500, set up
 * like the pedal (the boot program's MPU regions, the read-only ITCM, the DSP interrupt at 0xC0 and a 6 kHz one
 * above it). tests/modfx_check.py builds the modules, loads them at 0x60800000 and reads the results off the
 * UART. Module files: a pack of u32 count, {u32 offset, u32 size} x count, the files. */
#include <stdint.h>
#include "rt.h"
#include "../../drivers/modfx.h"

extern uint32_t __stack_top, __data_start, __data_end, __data_load, __bss_start, __bss_end;
extern int main(void);
void fault_entry(void);
void SVC_Handler(void);

#define NVIC_ISER0   REG32(0xE000E100u)
#define NVIC_ISPR0   REG32(0xE000E200u)
#define NVIC_IPR0    REG32(0xE000E400u)
#define SCB_SHPR3    REG32(0xE000ED20u)
#define SCB_CFSR_    REG32(0xE000ED28u)
#define SYST_CSR     REG32(0xE000E010u)
#define SYST_RVR     REG32(0xE000E014u)
#define MPU_CTRL     REG32(0xE000ED94u)
#define MPU_TYPE_    REG32(0xE000ED90u)
#define MPU_RNR_     REG32(0xE000ED98u)
#define MPU_RBAR_    REG32(0xE000ED9Cu)
#define MPU_RASR_    REG32(0xE000EDA0u)
#define UART_DATA    REG32(0x40004000u)
#define UART_STATE   REG32(0x40004004u)
#define UART_CTRL    REG32(0x40004008u)
#define UART_BAUD    REG32(0x40004010u)

__attribute__((section(".sentinel"))) volatile uint32_t sentinel[256];
#define PATTERN(i) (0x5EED0000u + (uint32_t)(i))

/* ---- output -------------------------------------------------------------------------------------------------- */
static void out_c(char c) { while (UART_STATE & 1u) { } UART_DATA = (uint32_t)c; }
static void out_s(const char *s) { while (*s) out_c(*s++); }
static void out_u(uint32_t v) { char b[11]; int i = 10; b[i] = 0; do { b[--i] = (char)('0' + v % 10u); v /= 10u; } while (v); out_s(b + i); }
static void out_x(uint32_t v) { out_s("0x"); for (int i = 7; i >= 0; i--) out_c("0123456789abcdef"[(v >> (4 * i)) & 15u]); }
static int fails;
static void check(int ok, const char *what, uint32_t v)
{
    out_s(ok ? "ok   " : "FAIL ");
    out_s(what);
    out_s(" ");
    out_u(v);
    out_s("\n");
    fails += !ok;
}
static void __attribute__((noreturn)) qemu_exit(int ok)
{
    register uint32_t r0 __asm("r0") = 0x18u, r1 __asm("r1") = ok ? 0x20026u : 0x20024u;   /* SYS_EXIT */
    __asm volatile("bkpt 0xab" :: "r"(r0), "r"(r1));
    for (;;) { }
}

/* ---- a crash outside a module: the test fails ---------------------------------------------------------------- */
static void __attribute__((used)) crash_c(const uint32_t *frame, uint32_t lr)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    out_s("CRASH exception "); out_u(ipsr & 0x1FFu); out_s(" pc "); out_x(frame[6]); out_s(" lr "); out_x(lr);
    out_s(" cfsr "); out_x(SCB_CFSR_); out_s("\n");
    qemu_exit(0);
}
__attribute__((naked)) void fault_handler(void)
{
    __asm volatile("tst lr, #4\n ite eq\n mrseq r0, msp\n mrsne r0, psp\n mov r1, lr\n b crash_c\n");
}

/* a firmware function where crimes.h knows to find it */
__attribute__((section(".text.victim"), noinline, used)) void victim(void) { sentinel[66] = 0xBADu; }

/* ---- the 6 kHz interrupt (SAI1 on the pedal): time limits; it paces the DSP ---------------------------------- */
static volatile uint32_t ticks, pace;
static void __attribute__((used)) systick_c(uint32_t *frame, uint32_t exc_return)
{
    modfx_tick(frame, exc_return);
    ticks++;
    if (pace && ticks % pace == 0) NVIC_ISPR0 = 1u;
}
__attribute__((naked)) void SysTick_Handler(void)
{
    __asm volatile("tst lr, #4\n ite eq\n mrseq r0, msp\n mrsne r0, psp\n mov r1, lr\n b systick_c\n");
}

/* ---- the DSP: IRQ 0, priority 0xC0. Noise through the chain (one or two modules), the output hashed ----------- */
static struct modfx *volatile chain[2];
static float knobs[2][8];
static volatile uint32_t blocks, hash, rs;
static float noise(void) { rs = rs * 1664525u + 1013904223u; return (float)((int32_t)rs >> 9) * (1.0f / 8388608.0f); }
void dsp_irq(void)
{
    float x[32];
    for (int i = 0; i < 32; i++) x[i] = noise();
    for (int k = 0; k < 2; k++) if (chain[k]) modfx_process(chain[k], x, 0, 32, 1, knobs[k], 0.0625f, 120.0f);
    const uint8_t *b = (const uint8_t *)x;
    uint32_t h = hash;
    for (int i = 0; i < 128; i++) { h ^= b[i]; h *= 16777619u; }
    hash = h;
    blocks++;
}
static void run_blocks(uint32_t n)                 /* n blocks, one at a time (the DSP interrupts this) */
{
    for (uint32_t i = 0; i < n; i++) { uint32_t b = blocks; NVIC_ISPR0 = 1u; while (blocks == b) { } }
}
static void dsp_reset(void) { rs = 1u; hash = 2166136261u; blocks = 0; }

/* ---- modules ------------------------------------------------------------------------------------------------- */
#define PACK ((const uint32_t *)0x60800000u)
static const uint8_t *file(int i, uint32_t *size) { *size = PACK[2 + 2 * i]; return (const uint8_t *)0x60800000u + PACK[1 + 2 * i]; }
enum { F_CHORUS, F_RODENT, F_CRIMES, F_STUCK, F_WRITE, F_WAH };
#define CODE_A ((uint8_t *)0x00030000u)
#define CODE_B ((uint8_t *)0x00038000u)
#define RAM_A  ((uint8_t *)0x60100000u)
#define RAM_B  ((uint8_t *)0x60180000u)
static struct modfx A, B;

static void defaults(struct modfx *m, float *kn, const uint8_t *f)
{
    for (int i = 0; i < m->h.nknobs; i++) {
        const struct osfx_knob *k = (const struct osfx_knob *)(f + sizeof(struct osfx_header) + 32u * (uint32_t)i);
        kn[i] = k->def;
    }
}
static int load(struct modfx *m, int fi, uint8_t *code, uint8_t *ram, float *kn)
{
    uint32_t n;
    const uint8_t *f = file(fi, &n);
    int r = modfx_load(m, f, n, code, 0x8000u, ram, 0x80000u);
    if (r == 0 && kn) defaults(m, kn, f);
    return r;
}
static int sentinel_ok(void) { for (int i = 0; i < 256; i++) if (sentinel[i] != PATTERN(i)) return 0; return 1; }

/* ---- start --------------------------------------------------------------------------------------------------- */
static void mpu_like_the_pedal(void)
{
    static const uint32_t boot[7][2] = {{0xC0000000u, 0x03100039u}, {0x80000000u, 0x0310003Bu}, {0x60000000u, 0x03030039u},
                                        {0x00000000u, 0x0310003Bu}, {0x00000000u, 0x03030023u}, {0x20000000u, 0x03030023u},
                                        {0x20200000u, 0x03030023u}};
    MPU_CTRL = 0;
    for (uint32_t r = 0; r < 7; r++) { MPU_RNR_ = r; MPU_RBAR_ = boot[r][0]; MPU_RASR_ = boot[r][1]; }
    MPU_RNR_ = 7u; MPU_RBAR_ = 0; MPU_RASR_ = (6u << 24) | (1u << 17) | (1u << 16) | (17u << 1) | 1u;   /* ITCM read-only */
    MPU_CTRL = 5u;                                                                                    /* on, PRIVDEFENA */
    __asm volatile("dsb\n isb");
}

int main(void)
{
    UART_BAUD = 16u; UART_CTRL = 1u;
    for (int i = 0; i < 256; i++) sentinel[i] = PATTERN(i);
    out_s("modfx sandbox test, MPU regions "); out_u((MPU_TYPE_ >> 8) & 0xFFu); out_s("\n");
    mpu_like_the_pedal();
    check(modfx_sandbox_init(7, 15, 0x60100000u, 20, 0, 0xC0u) == 0, "sandbox_init", 0);
    NVIC_IPR0 = 0xC0u;                                             /* (byte 0: IRQ 0) */
    SCB_SHPR3 = (SCB_SHPR3 & 0x00FFFFFFu) | (0x40u << 24);         /* SysTick above the DSP */
    NVIC_ISER0 = 1u;
    SYST_RVR = 4166u; SYST_CSR = 7u;                               /* 6 kHz at 25 MHz */
    __asm volatile("cpsie i");
    modfx_limit_start = 300;                                       /* 50 ms */

    /* 1. good modules: started from the main loop, run by the DSP; the output hashed (modfx_check.py compares
     *    it with the same file run in its emulator) */
    check(load(&A, F_CHORUS, CODE_A, RAM_A, knobs[0]) == 0 && modfx_start(&A, 48000.0f) == 0 && A.state == MODFX_READY,
          "chorus: loaded and started", (uint32_t)A.state);
    dsp_reset(); chain[0] = &A; run_blocks(64); chain[0] = 0;
    out_s("hash chorus 64 "); out_x(hash); out_s("\n");
    check(load(&B, F_RODENT, CODE_B, RAM_B, knobs[0]) == 0 && modfx_start(&B, 48000.0f) == 0 && B.state == MODFX_READY,
          "rodent: loaded and started", (uint32_t)B.state);
    dsp_reset(); chain[0] = &B; run_blocks(64); chain[0] = 0;
    out_s("hash rodent 64 "); out_x(hash); out_s("\n");
    check(load(&B, F_WAH, CODE_B, RAM_B, knobs[0]) == 0 && modfx_start(&B, 48000.0f) == 0 && B.state == MODFX_READY,
          "wah (DaisySP): loaded and started", (uint32_t)B.state);
    dsp_reset(); chain[0] = &B; run_blocks(64); chain[0] = 0;
    out_s("hash wah 64 "); out_x(hash); out_s("\n");

    /* 2. crimes, in the DSP: each switches the module off and nothing else; chorus (first in the chain) carries on */
    static const int expect[12] = {MODFX_OK, MODFX_FAULT, MODFX_TIME, MODFX_FAULT, MODFX_FAULT, MODFX_FAULT, MODFX_NAN,
                                   MODFX_FAULT, MODFX_TIME, MODFX_FAULT, MODFX_FAULT, MODFX_OK};
    static const char *const names[12] = {"none", "write the firmware's memory", "loop forever", "undefined instruction",
                                          "read a peripheral", "stack in the firmware's memory", "NaN out",
                                          "call firmware code", "cpsid, basepri, control, loop", "write its own code",
                                          "write past its RAM", "svc early"};
    load(&A, F_CHORUS, CODE_A, RAM_A, knobs[0]);
    modfx_start(&A, 48000.0f);
    for (int c = 0; c < 12; c++) {
        chain[1] = 0;
        int r = load(&B, F_CRIMES, CODE_B, RAM_B, knobs[1]);
        r |= modfx_start(&B, 48000.0f);
        knobs[1][0] = (float)c;
        dsp_reset(); chain[0] = &A; chain[1] = &B;
        run_blocks(3);
        chain[1] = 0;
        int got = B.state == MODFX_OFF ? B.why : MODFX_OK;
        out_s("     crime: "); out_s(names[c]); out_s(": why "); out_u((uint32_t)got); out_s(", pc "); out_x(B.pc);
        if (B.pc >= (uint32_t)CODE_B && B.pc < (uint32_t)CODE_B + 0x8000u) { out_s(" (its code +"); out_x(B.pc - (uint32_t)CODE_B); out_s(")"); }
        out_s(", cfsr "); out_x(B.cfsr); out_s(", address "); out_x(B.addr); out_s("\n");
        check(r == 0 && got == expect[c] && sentinel_ok() && A.state == MODFX_READY && blocks == 3, names[c], (uint32_t)got);
    }

    /* 3. starting, from the main loop, with the DSP running (chorus, paced by the 6 kHz interrupt) */
    dsp_reset(); chain[0] = &A; chain[1] = 0; pace = 4;
    load(&B, F_STUCK, CODE_B, RAM_B, 0);
    uint32_t b0 = blocks;
    int r = modfx_start(&B, 48000.0f);
    uint32_t during = blocks - b0;
    check(r == MODFX_TIME && B.state == MODFX_OFF, "init stuck: stopped at the limit", (uint32_t)r);
    check(during > 50 && A.state == MODFX_READY, "init stuck: the DSP ran meanwhile (blocks)", during);
    load(&B, F_WRITE, CODE_B, RAM_B, 0);
    r = modfx_start(&B, 48000.0f);
    check(r == MODFX_FAULT && sentinel_ok(), "init writes the firmware's memory: stopped", (uint32_t)r);
    load(&B, F_RODENT, CODE_B, RAM_B, knobs[1]);
    b0 = blocks;
    r = modfx_start(&B, 48000.0f);
    during = blocks - b0;
    check(r == 0 && B.state == MODFX_READY && A.state == MODFX_READY, "rodent: started with the DSP interrupting", during);
    pace = 0;
    { uint32_t b = blocks; uint32_t t = ticks; while (ticks - t < 8) { } (void)b; }   /* (the last paced block done) */
    chain[0] = 0;
    dsp_reset(); for (int i = 0; i < 8; i++) knobs[0][i] = knobs[1][i];
    chain[0] = &B; run_blocks(64); chain[0] = 0;
    out_s("hash rodent 64 "); out_x(hash); out_s("\n");

    /* 4. damaged files: refused, nothing loaded */
    {
        uint32_t n;
        const uint8_t *f = file(F_CHORUS, &n);
        static uint8_t copy[16384];
        int big = n > sizeof copy;
        check(!big, "chorus file fits the test's buffer", n);
        if (!big) {
            for (uint32_t i = 0; i < n; i++) copy[i] = f[i];
            copy[n / 2] ^= 1u;
            check(modfx_load(&B, copy, n, CODE_B, 0x8000u, RAM_B, 0x80000u) == MODFX_E_CRC && B.state == MODFX_EMPTY, "damaged: CRC", 0);
            copy[n / 2] ^= 1u;
            uint32_t *rel = (uint32_t *)(copy + n - 4);             /* the last relocation, pointed outside */
            uint32_t keep = *rel;
            *rel = (keep & 0xC0000000u) | 0x3FFFFF00u;
            *(uint32_t *)(copy + 12) = 0; *(uint32_t *)(copy + 12) = crc32_image(copy, n, 12);
            check(modfx_load(&B, copy, n, CODE_B, 0x8000u, RAM_B, 0x80000u) == MODFX_E_LAYOUT, "damaged: a relocation outside", 0);
            *rel = keep;
            *(uint32_t *)(copy + 12) = crc32_image(copy, n, 12);
            check(modfx_load(&B, copy, n, CODE_B, 256u, RAM_B, 0x80000u) == MODFX_E_ROOM, "too big for the code room", 0);
            check(modfx_load(&B, copy, n, CODE_B, 0x8000u, RAM_B, 4096u) == MODFX_E_ROOM, "too big for the RAM room", 0);
            copy[0] ^= 0xFFu;
            check(modfx_load(&B, copy, n, CODE_B, 0x8000u, RAM_B, 0x80000u) == MODFX_E_FORMAT, "not a module", 0);
            copy[0] ^= 0xFFu;
            for (int w = 0; w < 2; w++) {                          /* format 1 (build 75 / 76's), ABI 1: refused */
                uint16_t *v = (uint16_t *)(copy + 4 + 2 * w), keep16 = *v;
                *v = 1u;
                *(uint32_t *)(copy + 12) = 0; *(uint32_t *)(copy + 12) = crc32_image(copy, n, 12);
                check(modfx_load(&B, copy, n, CODE_B, 0x8000u, RAM_B, 0x80000u) == MODFX_E_FORMAT && B.state == MODFX_EMPTY,
                      w ? "ABI 1: refused" : "format 1: refused", 0);
                *v = keep16;
                *(uint32_t *)(copy + 12) = 0; *(uint32_t *)(copy + 12) = crc32_image(copy, n, 12);
            }
            check(modfx_load(&B, copy, n, CODE_B, 0x8000u, RAM_B, 0x80000u) == 0, "the same file, repaired, loads", 0);
        }
    }
    check(sentinel_ok(), "the firmware's memory untouched throughout", 0);
    out_s(fails ? "FAILED\n" : "all ok\n");
    qemu_exit(!fails);
}

/* ---- start-up ------------------------------------------------------------------------------------------------ */
void __attribute__((noreturn, used)) start_c(void)
{
    REG32(0xE000ED88u) |= 0xFu << 20;                              /* CPACR: the FPU */
    __asm volatile("dsb\n isb");
    const uint32_t *s = &__data_load;
    for (uint32_t *d = &__data_start; d < &__data_end; ) *d++ = *s++;
    for (uint32_t *d = &__bss_start; d < &__bss_end; ) *d++ = 0;
    main();
    qemu_exit(0);
}
__attribute__((naked, noreturn)) void reset_handler(void) { __asm volatile("ldr r0, =__stack_top\n msr msp, r0\n b start_c\n .ltorg\n"); }

__attribute__((section(".vectors"), used)) const void *const vectors[16 + 32] = {
    [0] = &__stack_top, [1] = (void *)reset_handler,
    [2 ... 6] = (void *)fault_entry,
    [7 ... 10] = (void *)fault_handler,
    [11] = (void *)SVC_Handler,
    [12 ... 14] = (void *)fault_handler,
    [15] = (void *)SysTick_Handler,
    [16] = (void *)dsp_irq,
    [17 ... 47] = (void *)fault_handler,
};
