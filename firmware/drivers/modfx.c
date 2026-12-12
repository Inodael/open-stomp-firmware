/* Loaded effect modules: the loader and the sandbox (modfx.h). */
#include "modfx.h"
#include "rt.h"

#define SCB_CFSR   REG32(0xE000ED28u)
#define SCB_HFSR   REG32(0xE000ED2Cu)
#define SCB_MMFAR  REG32(0xE000ED34u)
#define SCB_BFAR   REG32(0xE000ED38u)
#define SCB_CCR    REG32(0xE000ED14u)
#define SCB_SHPR2  REG32(0xE000ED1Cu)
#define FPU_FPCCR  REG32(0xE000EF34u)
#define MPU_TYPE   REG32(0xE000ED90u)
#define MPU_RNR    REG32(0xE000ED98u)
#define MPU_RBAR   REG32(0xE000ED9Cu)
#define MPU_RASR   REG32(0xE000EDA0u)

uint32_t modfx_limit_process = 6, modfx_limit_start = 6000;     /* 1 ms a block; 1 s to start */
static int code_region = -1;
static uint32_t dsp_basepri;

/* ---- the call into a module -------------------------------------------------------------------------------- */
/* (offsets used by the assembly below) */
struct ctx {
    uint32_t entry;          /*  0: its entry point (odd: Thumb) */
    uint32_t arg;            /*  4: r0 for it: its struct osfx_call */
    uint32_t psp_top;        /*  8: its stack */
    uint32_t basepri;        /* 12: BASEPRI while it runs */
    uint32_t sp;             /* 16: the caller's: */
    uint32_t psp;            /* 20 */
    uint32_t control;        /* 24 */
    uint32_t old_basepri;    /* 28 */
    uint32_t ipsr;           /* 32: 0: called from Thread mode */
    struct ctx *outer;       /* 36: the call this one interrupted (the DSP, while a module starts) */
    uint32_t fpscr;          /* 40 */
    volatile int32_t why;    /* 44: MODFX_OK, or what ended it */
    volatile uint32_t ticks; /* 48 */
    uint32_t limit;          /* 52 */
    uint32_t pc, cfsr, addr; /* 56: a fault */
};
_Static_assert(__builtin_offsetof(struct ctx, why) == 44 && __builtin_offsetof(struct ctx, fpscr) == 40, "modfx: ctx");

struct ctx *volatile modfx_cur;          /* the call running now (innermost) */

/* Where a module returns to, and where it is sent to end a call early: the SVC below. In ITCM like all code:
 * unprivileged code may run it. */
__attribute__((naked, used)) void modfx_thunk(void)
{
    __asm volatile("svc #0\n"
                   "b modfx_thunk\n");
}

/* int modfx_enter(struct ctx *c): run c->entry(c->arg) unprivileged on its own stack; returns c->why */
__attribute__((naked, used)) static int modfx_enter(struct ctx *c __attribute__((unused)))
{
    __asm volatile(
        "push {r3-r11, lr}\n"
        "vpush {s16-s31}\n"
        "vmrs r1, fpscr\n"          "str r1, [r0, #40]\n"
        "mov r1, sp\n"              "str r1, [r0, #16]\n"
        "mrs r1, psp\n"             "str r1, [r0, #20]\n"
        "mrs r1, control\n"         "str r1, [r0, #24]\n"
        "mrs r1, basepri\n"         "str r1, [r0, #28]\n"
        "mrs r1, ipsr\n"            "str r1, [r0, #32]\n"
        "movs r1, #0\n"             "str r1, [r0, #44]\n"     "str r1, [r0, #48]\n"
        "ldr r1, [r0, #12]\n"       "msr basepri, r1\n"
        "ldr r2, =modfx_cur\n"      "ldr r1, [r2]\n"          "str r1, [r0, #36]\n"
        "str r0, [r2]\n"                                       /* (from here its ticks count) */
        "ldr r1, [r0, #32]\n"
        "cmp r1, #0\n"
        "beq 1f\n"
        /* from an exception: a frame on its stack, then return from this exception into it */
        "ldr r1, [r0, #8]\n"        "subs r1, #32\n"
        "ldr r3, [r0, #4]\n"        "str r3, [r1, #0]\n"
        "movs r3, #0\n"
        "str r3, [r1, #4]\n"        "str r3, [r1, #8]\n"      "str r3, [r1, #12]\n"     "str r3, [r1, #16]\n"
        "ldr r3, =modfx_thunk\n"    "str r3, [r1, #20]\n"
        "ldr r3, [r0, #0]\n"        "bic r3, r3, #1\n"        "str r3, [r1, #24]\n"
        "mov r3, #0x01000000\n"     "str r3, [r1, #28]\n"
        "msr psp, r1\n"
        "mrs r3, control\n"         "orr r3, r3, #1\n"        "msr control, r3\n"
        "isb\n"
        "mvn lr, #2\n"                                         /* 0xFFFFFFFD: Thread, PSP, no FP state */
        "bx lr\n"
        /* from Thread mode: this thread goes unprivileged onto its stack, and calls it */
        "1:\n"
        "ldr r1, [r0, #8]\n"        "msr psp, r1\n"
        "ldr r1, [r0, #0]\n"
        "ldr r0, [r0, #4]\n"
        "ldr lr, =modfx_thunk\n"
        "movs r3, #3\n"             "msr control, r3\n"       /* nPRIV, SPSEL: PSP */
        "isb\n"
        "bx r1\n"
        ".ltorg\n");
}

/* back in Thread mode, privileged, after a call from Thread mode (r0 = its ctx) */
__attribute__((naked, used)) static void modfx_resume(void)
{
    __asm volatile(
        "ldr r0, [r0, #44]\n"
        "vpop {s16-s31}\n"
        "pop {r3-r11, pc}\n");
}

/* The module's SVC (from modfx_thunk): back to the caller, as it was. */
__attribute__((naked, used)) void SVC_Handler(void)
{
    __asm volatile(
        "ldr r2, =modfx_cur\n"      "ldr r0, [r2]\n"
        "cmp r0, #0\n"              "beq 9f\n"
        "and r1, lr, #0xC\n"        "cmp r1, #0xC\n"          "bne 9f\n"   /* (only from Thread mode on PSP) */
        "ldr r1, [r0, #36]\n"       "str r1, [r2]\n"
        "ldr r1, [r0, #20]\n"       "msr psp, r1\n"
        "ldr r1, [r0, #24]\n"       "msr control, r1\n"
        "ldr r1, [r0, #28]\n"       "msr basepri, r1\n"
        "ldr r2, =0xE000EF34\n"     "ldr r1, [r2]\n"          "bic r1, r1, #1\n"   "str r1, [r2]\n"  /* FPCCR.LSPACT:
                                                               the module's lazy FP state is dropped */
        "isb\n"
        "ldr r1, [r0, #40]\n"       "vmsr fpscr, r1\n"
        "ldr r1, [r0, #32]\n"
        "cmp r1, #0\n"              "beq 1f\n"
        /* called from an exception: the caller carries on here, in this one (SVC's priority: just above the DSP) */
        "ldr r1, [r0, #16]\n"       "mov sp, r1\n"
        "ldr r0, [r0, #44]\n"
        "vpop {s16-s31}\n"
        "pop {r3-r11, pc}\n"
        /* called from Thread mode: return to it, privileged, on its stack, at modfx_resume */
        "1:\n"
        "ldr r1, [r0, #16]\n"       "subs r1, #32\n"          "mov sp, r1\n"   /* (first: interrupts push below) */
        "str r0, [sp, #0]\n"
        "movs r2, #0\n"
        "str r2, [sp, #4]\n"        "str r2, [sp, #8]\n"      "str r2, [sp, #12]\n"
        "str r2, [sp, #16]\n"       "str r2, [sp, #20]\n"
        "ldr r2, =modfx_resume\n"   "bic r2, r2, #1\n"        "str r2, [sp, #24]\n"
        "mov r2, #0x01000000\n"     "str r2, [sp, #28]\n"
        "mvn lr, #6\n"                                         /* 0xFFFFFFF9: Thread, MSP, no FP state */
        "bx lr\n"
        "9:\n"
        "b fault_handler\n"                                    /* an SVC from anything else: a crash */
        ".ltorg\n");
}

/* end the running call: it next runs modfx_thunk (frame: its stacked registers, valid) */
static void send_home(uint32_t *frame)
{
    frame[6] = (uint32_t)modfx_thunk & ~1u;
    frame[7] = 0x01000000u;                                    /* Thumb; no IT block */
}

void modfx_tick(uint32_t *frame, uint32_t exc_return)
{
    struct ctx *c = modfx_cur;
    if (!c) return;
    c->ticks++;
    if ((exc_return & 0xCu) != 0xCu || c->why || c->ticks <= c->limit) return;   /* (it must be what was running) */
    c->why = MODFX_TIME;
    c->pc = frame[6];
    send_home(frame);
}

uint32_t modfx_fault(uint32_t *frame, uint32_t exc_return)
{
    struct ctx *c = modfx_cur;
    if (!c || (exc_return & 0xCu) != 0xCu) return 0;          /* not a module's (privileged code, or no call) */
    uint32_t cfsr = SCB_CFSR;
    c->why = MODFX_FAULT;
    c->cfsr = cfsr;
    c->addr = (cfsr & 0x80u) ? SCB_MMFAR : (cfsr & 0x8000u) ? SCB_BFAR : 0;
    c->pc = (cfsr & 0x1818u) ? 0 : frame[6];                   /* (stacking failed: no frame to read) */
    SCB_CFSR = cfsr;
    SCB_HFSR = SCB_HFSR;
    uint32_t *f = (uint32_t *)(c->psp_top - 32u);             /* a fresh frame: its own may be what failed */
    for (int i = 0; i < 6; i++) f[i] = 0;
    send_home(f);
    __asm volatile("msr psp, %0" :: "r"(f));
    FPU_FPCCR &= ~1u;
    return 0xFFFFFFFDu;                                        /* Thread, PSP, no FP state */
}

/* the fault vector (startup.c: weak, fault_handler unless this is linked): a module's fault ends its call */
__attribute__((naked, used)) void fault_entry(void)
{
    __asm volatile(
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "mov r1, lr\n"
        "push {r0, lr}\n"
        "bl modfx_fault\n"
        "mov r2, r0\n"
        "pop {r0, lr}\n"
        "cmp r2, #0\n"
        "beq 1f\n"
        "bx r2\n"
        "1:\n"
        "b fault_handler\n");
}

static int call(struct modfx *m, uint32_t limit)
{
    struct ctx c;
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    c.entry = m->entry;
    c.arg = (uint32_t)m->call;
    c.psp_top = m->stack_top;
    c.basepri = ipsr ? dsp_basepri : 0u;                       /* (from the main loop: the DSP may interrupt it) */
    c.limit = limit;
    c.pc = c.cfsr = c.addr = 0;
    int why = modfx_enter(&c);
    if (why) { m->pc = c.pc; m->cfsr = c.cfsr; m->addr = c.addr; }
    return why;
}

static void off(struct modfx *m, int why) { m->why = why; m->state = MODFX_OFF; }

/* ---- MPU ----------------------------------------------------------------------------------------------------- */
int modfx_sandbox_init(int code_reg, int ram_reg, uint32_t ram_base, int ram_log2, uint32_t ram_srd, uint32_t dsp_prio)
{
    uint32_t n = (MPU_TYPE >> 8) & 0xFFu;
    if ((uint32_t)code_reg >= n || (uint32_t)ram_reg >= n || ram_log2 < 5 || (ram_srd && ram_log2 < 8)) return -1;
    uint32_t pm = irq_save();
    __asm volatile("dsb\n isb");
    for (uint32_t r = 0; r < n; r++) {
        if ((int)r == code_reg || (int)r == ram_reg) continue;
        MPU_RNR = r;
        uint32_t rasr = MPU_RASR, ap = (rasr >> 24) & 7u;
        if (!(rasr & 1u)) continue;
        uint32_t nap = (ap == 2u || ap == 3u) ? 1u : (ap == 6u || ap == 7u) ? 5u : ap;   /* unprivileged: none */
        MPU_RASR = (rasr & ~(7u << 24)) | (nap << 24);
    }
    MPU_RNR = (uint32_t)ram_reg;                               /* the module RAM: all may read / write, never run */
    MPU_RASR = 0;
    MPU_RBAR = ram_base & ~((1u << ram_log2) - 1u);
    MPU_RASR = (1u << 28) | (3u << 24) | (1u << 19) | (1u << 17) | (1u << 16) | ((ram_srd & 0xFFu) << 8) |
               ((uint32_t)(ram_log2 - 1) << 1) | 1u;
    __asm volatile("dsb\n isb");
    code_region = code_reg;
    dsp_basepri = dsp_prio & 0xFFu;
    SCB_SHPR2 = (SCB_SHPR2 & 0x00FFFFFFu) | (((dsp_prio & 0xF0u) - 0x10u) << 24);   /* SVC: one level above */
    SCB_CCR |= 1u;                                             /* NONBASETHRDENA: Thread mode from inside an exception */
    irq_restore(pm);
    return 0;
}

/* ---- loading ------------------------------------------------------------------------------------------------- */
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
#define A64(v) (((v) + 63u) & ~63u)

uint32_t modfx_ram_need(const struct osfx_header *h)
{
    return A64(A64(h->stack + (uint32_t)sizeof(struct osfx_call)) + h->data_size + h->bss_size) + h->arena;
}

int modfx_load(struct modfx *m, const uint8_t *f, uint32_t size, uint8_t *code_at, uint32_t code_room,
               uint8_t *ram_at, uint32_t ram_room)
{
    m->state = MODFX_EMPTY;
    m->why = MODFX_OK;
    m->pc = m->cfsr = m->addr = 0;
    if (size < sizeof(struct osfx_header)) return MODFX_E_FORMAT;
    struct osfx_header h;
    for (uint32_t i = 0; i < sizeof h; i++) ((uint8_t *)&h)[i] = f[i];
    if (h.magic != OSFX_MAGIC || h.format != OSFX_FORMAT || h.abi != OSFX_ABI || h.file_size != size) return MODFX_E_FORMAT;
    if (crc32_image(f, size, 12) != h.crc) return MODFX_E_CRC;
    uint32_t o = (uint32_t)sizeof h + 32u * h.nknobs + 12u * h.nlabels;
    if (h.nknobs > OSFX_MAX_KNOBS || h.code_size > (1u << 24) || h.data_size > (1u << 24) || h.nreloc > (1u << 20) ||
        (h.code_size | h.stack | h.data_size) & 3u || h.stack < 256u || !(h.entry & 1u) || h.entry >= h.code_size ||
        o + h.code_size + h.data_size + 4u * h.nreloc != size) return MODFX_E_LAYOUT;
    uint32_t need = modfx_ram_need(&h);
    if (h.code_size > code_room || need > ram_room || ((uint32_t)code_at & 7u) || ((uint32_t)ram_at & 63u)) return MODFX_E_ROOM;
    const uint8_t *code = f + o, *data = code + h.code_size, *rel = data + h.data_size;
    uint32_t call = (uint32_t)ram_at + h.stack, data_at = A64(call + (uint32_t)sizeof(struct osfx_call));
    for (uint32_t i = 0; i < h.nreloc; i++) {                  /* every relocation checked before anything is written */
        uint32_t r = rd32(rel + 4u * i), off = r & 0x3FFFFFFFu, seg = (r >> 31) ? h.data_size : h.code_size;
        if (off + 4u > seg) return MODFX_E_LAYOUT;
        uint32_t v = rd32(((r >> 31) ? data : code) + off);
        if ((r >> 30) & 1u ? (v < OSFX_DATA_BASE || v - OSFX_DATA_BASE > h.data_size + h.bss_size) : v > h.code_size + 1u)
            return MODFX_E_LAYOUT;
    }
    /* the code: into ITCM, which is read-only (code_region) except for this moment, with interrupts off (a
     * module running in the meantime couldn't run its code) */
    uint32_t pm = irq_save(), rasr = 0;
    if (code_region >= 0) { MPU_RNR = (uint32_t)code_region; rasr = MPU_RASR; MPU_RASR = rasr & ~1u; __asm volatile("dsb\n isb"); }
    for (uint32_t i = 0; i < h.code_size; i += 4) *(volatile uint32_t *)(code_at + i) = rd32(code + i);
    for (uint32_t i = 0; i < h.nreloc; i++) {
        uint32_t r = rd32(rel + 4u * i);
        if (r >> 31) continue;
        uint8_t *p = code_at + (r & 0x3FFFFFFFu);
        uint32_t v = rd32(p);
        wr32(p, (r >> 30) & 1u ? v - OSFX_DATA_BASE + data_at : v + (uint32_t)code_at);
    }
    if (code_region >= 0) { MPU_RNR = (uint32_t)code_region; MPU_RASR = rasr; }
    __asm volatile("dsb\n isb");
    irq_restore(pm);
    /* its RAM: data, relocated; bss zeroed (the arena: Host::alloc zeroes what it hands out) */
    uint8_t *d = (uint8_t *)data_at;
    for (uint32_t i = 0; i < h.data_size; i++) d[i] = data[i];
    for (uint32_t i = 0; i < h.nreloc; i++) {
        uint32_t r = rd32(rel + 4u * i);
        if (!(r >> 31)) continue;
        uint8_t *p = d + (r & 0x3FFFFFFFu);
        uint32_t v = rd32(p);
        wr32(p, (r >> 30) & 1u ? v - OSFX_DATA_BASE + data_at : v + (uint32_t)code_at);
    }
    for (uint32_t i = 0; i < h.bss_size; i++) d[h.data_size + i] = 0;
    m->h = h;
    m->code = code_at;
    m->ram = ram_at;
    m->ram_used = need;
    m->call = (struct osfx_call *)call;
    m->stack_top = call;
    m->entry = (uint32_t)code_at + h.entry;
    m->state = MODFX_LOADED;
    return 0;
}

int modfx_start(struct modfx *m, float fs)
{
    if (m->state != MODFX_LOADED) return MODFX_E_STATE;
    struct osfx_call *c = m->call;
    c->op = OSFX_OP_START;
    c->result = 0;
    c->fs = fs;
    c->arena = (float *)(m->ram + m->ram_used - m->h.arena);
    c->arena_floats = m->h.arena / 4u;
    int why = call(m, modfx_limit_start);
    if (why) { off(m, why); return why; }
    if (c->result != 1) { off(m, MODFX_REFUSED); return MODFX_REFUSED; }
    m->state = MODFX_READY;
    return 0;
}

int modfx_process(struct modfx *m, float *x, float *y, int n, int on, const float *kn, float k_ctl, float bpm)
{
    if (m->state != MODFX_READY || n < 1 || n > OSFX_MAX_BLOCK) return 0;
    if (!(m->h.flags & OSFX_FLAG_STEREO)) y = 0;              /* (a mono module: always a mono block) */
    struct osfx_call *c = m->call;
    c->op = OSFX_OP_PROCESS;
    c->n = n;
    c->on = on;
    c->k_ctl = k_ctl;
    c->bpm = bpm;
    c->chans = y ? 2 : 1;
    for (int i = 0; i < m->h.nknobs; i++) c->kn[i] = kn[i];
    for (int i = 0; i < n; i++) c->x[i] = x[i];
    if (y) for (int i = 0; i < n; i++) c->y[i] = y[i];
    int why = call(m, modfx_limit_process);
    if (why) { off(m, why); return 0; }
    for (int i = 0; i < n; i++) {
        float v = c->x[i];
        if (!(v > -1.0e6f && v < 1.0e6f)) { off(m, MODFX_NAN); return 0; }
    }
    if (y) for (int i = 0; i < n; i++) {
        float v = c->y[i];
        if (!(v > -1.0e6f && v < 1.0e6f)) { off(m, MODFX_NAN); return 0; }
    }
    for (int i = 0; i < n; i++) x[i] = c->x[i];
    if (y) for (int i = 0; i < n; i++) y[i] = c->y[i];
    return 1;
}
