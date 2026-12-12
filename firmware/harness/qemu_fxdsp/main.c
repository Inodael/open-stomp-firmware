/* The pedal's DSP chain (dsp/os_dsp.cpp, built for the pedal: libdsp.a) with its effect engines run two ways on QEMU's
 * Cortex-M7 (mps2-an500), with the pedal's MPU layout and interrupt priorities:
 *   -DMODULES: as on the pedal: every OD/FX, Mod, Delay and Reverb engine a module from the pack (drivers/fxmods.c),
 *              loaded by the main loop, run in the sandbox (drivers/modfx.c) from the DSP interrupt;
 *   -DBUILTIN: the same engines compiled in (dsp/fx_host_builtin.cpp).
 * A scripted session (every type of every block, on / off, knobs moving, the extra instances in a free chain, a
 * preset change's cut, instances leaving the chain) through both; tests/fxdsp_check.py compares the outputs, which
 * each writes to out.f32 and outr.f32 (the right side; semihosting), and reads what the run reports on the UART.
 * -DSTEREO: the session with the stereo output (dsp_params.out_stereo; build 77).
 * Build 80, -DMODULES: then a module hidden and shown again (fxstore_del, fxstore_restore): only the slots playing it
 * load again (fxmods_reload); "reload ok" on the UART, else "FAIL reload ...". */
#include <stdint.h>
#include "rt.h"
#include "os_dsp.h"
#include "fx_host.h"
#ifdef MODULES
#include "../../drivers/fxmods.h"
#include "../../drivers/modfx.h"
#include "../../drivers/fxstore.h"
#include "../../drivers/flash.h"
/* v77: no flash here: the store reads as empty (the registry: the pack alone). Build 80: its first sector (place 0:
 * the hidden list) in RAM, so a factory module can be hidden and shown again; the rest reads erased */
static uint8_t fl0[4096];
static int fl0_set;
static uint8_t *fl0_at(uint32_t off, uint32_t len)
{
    if (!fl0_set) { for (uint32_t i = 0; i < sizeof fl0; i++) fl0[i] = 0xFFu; fl0_set = 1; }
    return off >= FXSTORE_BASE && off + len <= FXSTORE_BASE + sizeof fl0 ? fl0 + (off - FXSTORE_BASE) : 0;
}
int flash_read(uint32_t off, void *buf, uint32_t len)
{
    const uint8_t *f = fl0_at(off, len);
    for (uint32_t i = 0; i < len; i++) ((uint8_t *)buf)[i] = f ? f[i] : 0xFFu;
    return 0;
}
int flash_erase_4k(uint32_t off)
{
    uint8_t *f = fl0_at(off, 4096u);
    if (f) for (uint32_t i = 0; i < 4096u; i++) f[i] = 0xFFu;
    return 0;
}
int flash_program(uint32_t off, const void *data, uint32_t len)
{
    uint8_t *f = fl0_at(off, len);
    if (!f) return -1;
    for (uint32_t i = 0; i < len; i++) f[i] &= ((const uint8_t *)data)[i];
    return 0;
}

#endif

extern uint32_t __stack_top, __data_start, __data_end, __data_load, __bss_start, __bss_end;
extern void (*__init_array_start[])(void), (*__init_array_end[])(void);
int main(void);

#define NVIC_ISER0   REG32(0xE000E100u)
#define NVIC_ISPR0   REG32(0xE000E200u)
#define NVIC_IPR0    REG32(0xE000E400u)
#define SCB_SHPR3    REG32(0xE000ED20u)
#define SCB_CFSR_    REG32(0xE000ED28u)
#define SYST_CSR     REG32(0xE000E010u)
#define SYST_RVR     REG32(0xE000E014u)
#define MPU_CTRL     REG32(0xE000ED94u)
#define MPU_RNR_     REG32(0xE000ED98u)
#define MPU_RBAR_    REG32(0xE000ED9Cu)
#define MPU_RASR_    REG32(0xE000EDA0u)
#define UART_DATA    REG32(0x40004000u)
#define UART_STATE   REG32(0x40004004u)
#define UART_CTRL    REG32(0x40004008u)
#define UART_BAUD    REG32(0x40004010u)

static void out_c(char c) { while (UART_STATE & 1u) { } UART_DATA = (uint32_t)c; }
static void out_s(const char *s) { while (*s) out_c(*s++); }
static void out_u(uint32_t v) { char b[11]; int i = 10; b[i] = 0; do { b[--i] = (char)('0' + v % 10u); v /= 10u; } while (v); out_s(b + i); }
static void out_x(uint32_t v) { out_s("0x"); for (int i = 7; i >= 0; i--) out_c("0123456789abcdef"[(v >> (4 * i)) & 15u]); }
static int sh(int op, void *arg)
{
    register int r0 __asm("r0") = op;
    register void *r1 __asm("r1") = arg;
    __asm volatile("bkpt 0xab" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
}
static void __attribute__((noreturn)) qemu_exit(int ok)
{
    register uint32_t r0 __asm("r0") = 0x18u, r1 __asm("r1") = ok ? 0x20026u : 0x20024u;   /* SYS_EXIT */
    __asm volatile("bkpt 0xab" :: "r"(r0), "r"(r1));
    for (;;) { }
}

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
#ifndef MODULES
void fault_entry(void) __attribute__((alias("fault_handler")));
void SVC_Handler(void) __attribute__((alias("fault_handler")));
#else
void fault_entry(void);
void SVC_Handler(void);
#endif

/* ---- the 6 kHz interrupt (SAI1 on the pedal): the modules' time limit ---------------------------------------- */
static void __attribute__((used)) systick_c(uint32_t *frame, uint32_t exc_return)
{
#ifdef MODULES
    modfx_tick(frame, exc_return);
#else
    (void)frame; (void)exc_return;
#endif
}
__attribute__((naked)) void SysTick_Handler(void)
{
    __asm volatile("tst lr, #4\n ite eq\n mrseq r0, msp\n mrsne r0, psp\n mov r1, lr\n b systick_c\n");
}

/* ---- the session -------------------------------------------------------------------------------------------- */
#define SEG 300                                            /* blocks a segment (0.2 s) */
#define NSEG 16
#define NB (SEG * NSEG)
static float out[NB * 32], outr[NB * 32];
static struct dsp_params P;
static volatile uint32_t blk, done;
static uint32_t rs = 1u;
static float rnd(void) { rs = rs * 1664525u + 1013904223u; return (float)((int32_t)rs >> 9) * (1.0f / 8388608.0f); }

static float sine(float ph) { ph -= (float)(int)ph; float x = ph < 0.5f ? ph * 4.0f - 1.0f : 3.0f - ph * 4.0f; return x * (1.5f - 0.5f * x * x); }
static void input(uint32_t b, float *x)
{
    for (int i = 0; i < 32; i++) {
        uint32_t n = b * 32u + (uint32_t)i, t = n % 12000u;  /* a pluck every 0.25 s, two notes */
        float env = 1.0f;
        for (uint32_t k = 0; k < t / 600u; k++) env *= 0.7f;
        float f = (n / 12000u) % 2u ? 110.0f : 164.8f;
        x[i] = 0.4f * env * (sine((float)n * f / 48000.0f) + 0.4f * sine((float)n * 2.0f * f / 48000.0f)) + 0.002f * rnd();
    }
}
static void base(struct dsp_params *p)
{
    uint8_t *z = (uint8_t *)p;
    for (unsigned i = 0; i < sizeof *p; i++) z[i] = 0;
    p->gate_thresh_db = -80.0f; p->drive_on = 1.0f; p->drive = 0.5f; p->tone = 0.6f; p->mix = 1.0f;
    p->amp_in_db = 0; p->amp_out_db = 0; p->delay_on = 1.0f; p->delay_ms = 180.0f; p->level = 0.8f;
    p->mod_on = 1.0f; p->rev_on = 1.0f; p->od_type = 6.0f;
    for (int k = 0; k < 4; k++) p->od_k[k] = 0.5f;
    p->mod_type = 0; p->mod_k[0] = 1.2f; p->mod_k[1] = 0.6f; p->mod_k[2] = 0.5f; p->mod_k[3] = 0.5f; p->mod_k[4] = 0.5f;
    p->delay_type = 1; p->delay_k[0] = 0.45f; p->delay_k[1] = 0.4f; p->delay_k[2] = 0.5f; p->delay_k[3] = 0.5f;
    p->rev_type = 1; p->rev_k[0] = 0.5f; p->rev_k[1] = 15.0f; p->rev_k[2] = 0.6f; p->rev_k[3] = 0.35f;
#ifdef STEREO
    p->out_stereo = 1.0f;
#endif
}
static void extras(struct dsp_params *p, int alt)
{
    static const int8_t ch[8] = {1, DSP_X0 + 0, 5, DSP_X0 + 4, 6, DSP_X0 + 6, 7, DSP_X0 + 8};
    p->chain_n = 8;
    for (int k = 0; k < 8; k++) p->chain[k] = ch[k];
    struct dsp_x *x = p->x;
    x[0].on = 1; x[0].type = 0; x[0].k[0] = 0.6f; x[0].k[1] = 0.5f; x[0].k[2] = 1.0f;
    x[4].on = 1; x[4].type = alt ? 8 : 6; x[4].k[0] = alt ? 12.0f : 1.0f; x[4].k[1] = 0.7f; x[4].k[2] = 0.5f;
    x[6].on = alt ? 0 : 1; x[6].type = 2; x[6].k[0] = 0.4f; x[6].k[1] = 0.4f; x[6].k[2] = 0.5f; x[6].k[3] = 0.5f; x[6].k[4] = 250.0f;
    x[8].on = 1; x[8].type = 4; x[8].k[0] = 0.5f; x[8].k[1] = 0.5f; x[8].k[2] = 0.5f; x[8].k[3] = 0.3f;
    if (alt) { p->delay_type = 3; p->mod_on = 0; }
}
static void params(uint32_t b)
{
    int seg = (int)(b / SEG);
    float f = (float)(b % SEG) / (float)SEG;
    base(&P);
    if (seg >= 1 && seg <= 10) {                           /* every type of every block */
        P.od_type = (float)(seg % 10); P.mod_type = (float)((seg + 3) % 9);
        P.delay_type = (float)((seg + 1) % 5); P.rev_type = (float)((seg + 2) % 5);
    }
    if (seg == 11) { P.mod_on = 0; P.delay_on = 0; P.rev_on = 0; P.drive_on = 0; }   /* off: fades, tails */
    if (seg == 12) {                                       /* on again, knobs moving */
        P.mod_k[0] = 0.5f + 3.0f * f; P.delay_ms = 180.0f + 220.0f * f; P.rev_k[0] = 0.2f + 0.7f * f;
        P.od_k[0] = f; P.drive = f;
    }
    if (seg == 13) extras(&P, 0);                          /* the free chain, with extra instances */
    if (seg == 14) { extras(&P, 1); P.cut = b % SEG == 0; }   /* a preset change's cut, other types */
    /* seg 15: back to the fixed chain: the extra instances leave it */
}

void dsp_irq(void)
{
    float x[32];
    uint32_t b = blk;
    input(b, x);
    P.out_r = &outr[b * 32u];
    dsp_process(x, &out[b * 32u], 32, &P);
    done = b + 1u;
}

/* ---- start ---------------------------------------------------------------------------------------------------- */
static void mpu_like_the_pedal(void)
{
    static const uint32_t boot[7][2] = {{0xC0000000u, 0x03100039u}, {0x80000000u, 0x0310003Bu}, {0x60000000u, 0x03030039u},
                                        {0x00000000u, 0x0310003Bu}, {0x00000000u, 0x03030023u}, {0x20000000u, 0x03030023u},
                                        {0x20200000u, 0x03030023u}};
    MPU_CTRL = 0;
    for (uint32_t r = 0; r < 7; r++) { MPU_RNR_ = r; MPU_RBAR_ = boot[r][0]; MPU_RASR_ = boot[r][1]; }
    MPU_RNR_ = 7u; MPU_RBAR_ = 0; MPU_RASR_ = (6u << 24) | (1u << 17) | (1u << 16) | (17u << 1) | 1u;   /* ITCM read-only */
    MPU_CTRL = 5u;
    __asm volatile("dsb\n isb");
}

#ifdef MODULES
/* build 80: hide the module slot s plays, then show it again; after each, only the slots playing it load again */
static int same_str(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static void reload_check(void)
{
    struct fxmods_info fi, before[FXH_SLOTS];
    int s0 = -1;
    for (int s = 0; s < FXH_SLOTS; s++) { fxmods_slot(s, &before[s]); if (s0 < 0 && before[s].state == FXH_READY) s0 = s; }
    if (s0 < 0) { out_s("FAIL reload: no slot playing\n"); return; }
    uint32_t num = 0;
    for (int i = 0; i < fxreg_count(); i++)
        if (same_str(fxreg_at(i)->name, before[s0].name) && fxreg_at(i)->where == FXR_FACTORY) num = fxreg_at(i)->num;
    fxmods_reload();                                       /* nothing changed: nothing loads */
    int n = 0;
    while (fxmods_poll()) n++;
    if (n) { out_s("FAIL reload: nothing changed, "); out_u((uint32_t)n); out_s(" loaded\n"); return; }
    for (int step = 0; step < 2; step++) {
        const char *e = step ? fxstore_restore(num) : fxstore_del(num);
        if (!num || e) { out_s("FAIL reload: "); out_s(step ? "restore " : "del "); out_s(e ? e : "no number"); out_s("\n"); return; }
        fxmods_reload();
        while (fxmods_poll()) { }
        for (int s = 0; s < FXH_SLOTS; s++) {
            fxmods_slot(s, &fi);
            int its = before[s].state == FXH_READY && same_str(before[s].name, before[s0].name);
            int want = !its ? before[s].state : step ? FXH_READY : FXH_FAILED;
            uint32_t loads = before[s].loads + (its ? (uint32_t)step : 0u);   /* (hidden: Missing, no load) */
            if (fi.state != want || fi.loads != loads || (its && !step && fi.why != FXH_WHY_MISSING)) {
                out_s("FAIL reload: step "); out_u((uint32_t)step); out_s(" slot "); out_u((uint32_t)s);
                out_s(" state "); out_u((uint32_t)fi.state); out_s(" loads "); out_u(fi.loads); out_s("\n");
                return;
            }
        }
    }
    out_s("reload ok ("); out_s(before[s0].name); out_s(")\n");
}
#endif

int main(void)
{
    UART_BAUD = 16u; UART_CTRL = 1u;
    mpu_like_the_pedal();
#ifdef MODULES
    out_s("fxdsp: modules\n");
    fxreg_build();                                         /* (as main() does) */
    if (fxmods_init()) { out_s("FAIL sandbox_init\n"); qemu_exit(0); }
#else
    out_s("fxdsp: built in\n");
#endif
    NVIC_IPR0 = 0xC0u;                                     /* the DSP: IRQ 0 at the pedal's 0xC0 */
    SCB_SHPR3 = (SCB_SHPR3 & 0x00FFFFFFu) | (0x40u << 24); /* the 6 kHz one above it */
    NVIC_ISER0 = 1u;
    SYST_RVR = 4166u; SYST_CSR = 7u;
    __asm volatile("cpsie i");
    dsp_init(48000.0f);
    uint32_t loads = 0;
    (void)loads;
    for (uint32_t b = 0; b < NB; b++) {
        params(b);
        blk = b;
        NVIC_ISPR0 = 1u;                                   /* one block in the DSP interrupt */
        while (done != b + 1u) { }
#ifdef MODULES
        while (fxmods_poll()) loads++;                      /* what it asked for: loaded before the next block */
#endif
    }
    SYST_CSR = 0;
#ifdef MODULES
    out_s("loads "); out_u(loads); out_s(" fails "); out_u(fxmods_fails); out_s(" code_free "); out_u(fxmods_code_free()); out_s("\n");
    for (int s = 0; s < FXH_SLOTS; s++) {
        struct fxmods_info fi;
        fxmods_slot(s, &fi);
        out_s("slot "); out_u((uint32_t)s); out_s(" state "); out_u((uint32_t)fi.state); out_s(" why "); out_u((uint32_t)fi.why);
        out_s(" loads "); out_u(fi.loads); out_s(" "); out_s(fi.name); out_s("\n");
    }
    reload_check();
#endif
    static const char *const name[2] = {"out.f32", "outr.f32"};
    for (int f = 0; f < 2; f++) {
        uint32_t a[3] = {(uint32_t)name[f], 5u, f ? 8u : 7u};   /* SYS_OPEN "wb" */
        int fd = sh(0x01, a);
        if (fd < 0) { out_s("FAIL open\n"); qemu_exit(0); }
        uint32_t w[3] = {(uint32_t)fd, (uint32_t)(f ? outr : out), sizeof out};
        if (sh(0x05, w) != 0) { out_s("FAIL write\n"); qemu_exit(0); }
        sh(0x02, &fd);
    }
    out_s("done\n");
    qemu_exit(1);
}

void __attribute__((noreturn, used)) start_c(void)
{
    REG32(0xE000ED88u) |= 0xFu << 20;                      /* CPACR: the FPU */
    __asm volatile("dsb\n isb");
    const uint32_t *s = &__data_load;
    for (uint32_t *d = &__data_start; d < &__data_end; ) *d++ = *s++;
    for (uint32_t *d = &__bss_start; d < &__bss_end; ) *d++ = 0;
    for (void (**f)(void) = __init_array_start; f < __init_array_end; f++) (*f)();
    main();
    qemu_exit(0);
}
__attribute__((naked, noreturn)) void reset_handler(void) { __asm volatile("ldr r0, =__stack_top\n msr msp, r0\n b start_c\n .ltorg\n"); }

__attribute__((section(".vectors"), used)) const void *const vectors[16 + 32] = {
    [0] = &__stack_top, [1] = (void *)reset_handler,
    [2] = (void *)fault_handler,
    [3 ... 6] = (void *)fault_entry,
    [7 ... 10] = (void *)fault_handler,
    [11] = (void *)SVC_Handler,
    [12 ... 14] = (void *)fault_handler,
    [15] = (void *)SysTick_Handler,
    [16] = (void *)dsp_irq,
    [17 ... 47] = (void *)fault_handler,
};
