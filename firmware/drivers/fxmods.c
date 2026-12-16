/* The effect engines on the pedal: dsp/fx_host.h's host, with every engine a module (fxmods.h). */
#include "fxmods.h"
#include "fxstore.h"
#include "flash.h"
#include "modfx.h"
#include "../dsp/fx_host.h"
#include "rt.h"

extern uint8_t __modcode_start[], __modcode_end[];         /* app.ld: the ITCM after the app */

#define STAGE      FXSTORE_FILE_MAX                        /* (v77: an installed module can be this big) */

/* each slot's module RAM (in FXMODS_RAM_BASE's 4 MB): OD/FX and Mod 32 KB, Reverb 224 KB, Delay 1 MB + 32 KB */
static const uint32_t ram_off[FXH_SLOTS] = {0x000000u, 0x008000u, 0x010000u, 0x018000u, 0x020000u, 0x028000u,
                                            0x0A0000u, 0x1A8000u, 0x2B0000u, 0x030000u, 0x068000u};
static const uint32_t ram_len[FXH_SLOTS] = {0x8000u, 0x8000u, 0x8000u, 0x8000u, 0x8000u, 0x8000u,
                                            0x108000u, 0x108000u, 0x108000u, 0x38000u, 0x38000u};

struct slot {
    struct modfx m;
    volatile int state, why;                               /* published (FXH_*), for the DSP */
    volatile int32_t type;
    /* the DSP's latest request: kind and type (-1: none), then req (written last; the main loop reads req, the two,
     * req again: the same, or it reads again) */
    volatile int32_t req_type;
    volatile int req_kind;
    volatile uint32_t req;
    uint32_t done;                                         /* the request the main loop carried out last */
    uint32_t code_off, code_len;                           /* its code, in the pool (len 0: none) */
    uint32_t loads;
    const struct fxreg *reg;                               /* v77: what it plays (the registry's entry) */
    uint32_t reg_num;                                      /* build 80: which module that was (fxmods_reload): its */
    uint8_t reg_where, reg_at;                             /* number, factory or installed, and its place */
};
static struct slot S[FXH_SLOTS];
static uint32_t seq;
static float fs_ = 48000.0f;
static __attribute__((section(".sdram.stage"), aligned(8))) uint8_t stage[STAGE];   /* (the file, read out of flash
                                                              first: the copy into ITCM runs with interrupts off; build
                                                              139: in SDRAM, to leave OCRAM for the second Amp, Cab) */
volatile float fxmods_bpm = 120.0f;                        /* v77: the tempo modules get (tap tempo, MIDI clock) */
volatile uint32_t fxmods_fails;                            /* how many times a module failed (the UI watches it) */
volatile int fxmods_fail_slot = -1;

static int ok(int s) { return s >= 0 && s < FXH_SLOTS; }

/* ---- the DSP's side ------------------------------------------------------------------------------------------ */
void fxh_init(float fs)
{
    fs_ = fs;
    for (int s = 0; s < FXH_SLOTS; s++) fxh_drop(s);
}
void fxh_tick(void) {}                                     /* (the main loop loads: fxmods_poll) */
int fxh_state(int s) { return ok(s) ? S[s].state : FXH_EMPTY; }
int32_t fxh_type(int s) { return ok(s) ? S[s].type : -1; }
void fxh_want(int s, int kind, int32_t type)
{
    if (!ok(s)) return;
    S[s].state = FXH_LOADING;                              /* (first: from here the DSP doesn't run it) */
    S[s].req_kind = kind; S[s].req_type = type < 0 ? 0 : type;
    __asm volatile("dmb" ::: "memory");
    S[s].req = ++seq;
}
void fxh_drop(int s)
{
    if (!ok(s)) return;
    S[s].state = FXH_EMPTY;
    S[s].req_type = -1;
    __asm volatile("dmb" ::: "memory");
    S[s].req = ++seq;
}
int fxh_stereo(int s)
{
    return ok(s) && S[s].state == FXH_READY && (S[s].m.h.flags & OSFX_FLAG_STEREO) ? 1 : 0;
}
int fxh_process(int s, float *x, float *y, int n, int on, const float *k, float k_ctl, unsigned flags)
{
    if (!ok(s) || S[s].state != FXH_READY) return 0;
    struct slot *p = &S[s];
    p->m.call->flags = flags;
    if (modfx_process(&p->m, x, y, n, on, k, k_ctl, fxmods_bpm)) return 1;
    if (p->m.state == MODFX_OFF) {                         /* it failed now: dry from here, until asked again */
        p->why = p->m.why;
        p->state = FXH_FAILED;
        fxmods_fail_slot = s;
        fxmods_fails++;
    }
    return 0;
}

/* ---- the main loop's side ------------------------------------------------------------------------------------ */

/* first fit in the pool, among the other slots' code (8-aligned) */
static int code_alloc(int s, uint32_t len, uint32_t *off)
{
    uint32_t pool = (uint32_t)(__modcode_end - __modcode_start), at = 0;
    len = (len + 7u) & ~7u;
    for (int moved = 1; moved; ) {                         /* (at only grows: past each block it overlaps) */
        moved = 0;
        for (int i = 0; i < FXH_SLOTS; i++) {
            if (i == s || !S[i].code_len) continue;
            uint32_t a = S[i].code_off, e = a + S[i].code_len;
            if (a < at + len && e > at) { at = (e + 7u) & ~7u; moved = 1; }
        }
    }
    if (at + len > pool) return -1;
    *off = at;
    return 0;
}

uint32_t fxmods_code_free(void)
{
    uint32_t used = 0;
    for (int i = 0; i < FXH_SLOTS; i++) used += S[i].code_len;
    return (uint32_t)(__modcode_end - __modcode_start) - used;
}
uint32_t fxmods_code_size(void) { return (uint32_t)(__modcode_end - __modcode_start); }

/* load and start what a slot was asked for */
static void carry_out(int s, uint32_t r, int kind, int32_t type)
{
    struct slot *p = &S[s];
    int st = FXH_EMPTY, why = FXH_WHY_NONE;
    p->m.state = MODFX_EMPTY;                              /* (the DSP isn't running it: it asked for this) */
    p->code_len = 0;
    p->reg = 0;
    if (type >= 0) {
        uint32_t size = 0, off = 0, fo = 0;
        const uint8_t *f = 0;
        const struct fxreg *g = fxreg_play(kind, type, &f, &fo);   /* v77: factory (the pack) or installed (flash) */
        st = FXH_FAILED;
        if (g) size = g->size;
        if (!g) why = FXH_WHY_MISSING;
        else if (size > STAGE || size < sizeof(struct osfx_header)) why = FXH_WHY_BAD;
        else if (!f && flash_read(fo, stage, size)) why = FXH_WHY_BAD;
        else {
            p->reg = g; p->reg_num = g->num; p->reg_where = g->where; p->reg_at = g->at;
            if (f) for (uint32_t i = 0; i < size; i++) stage[i] = f[i];
            const struct osfx_header *h = (const struct osfx_header *)stage;
            if (code_alloc(s, h->code_size, &off)) why = FXH_WHY_ROOM;
            else {
                int e = modfx_load(&p->m, stage, size, __modcode_start + off, (h->code_size + 7u) & ~7u,
                                   (uint8_t *)(FXMODS_RAM_BASE + ram_off[s]), ram_len[s]);
                if (e == MODFX_E_ROOM) why = FXH_WHY_ROOM;
                else if (e) why = FXH_WHY_BAD;
                else {
                    p->code_off = off;
                    p->code_len = (h->code_size + 7u) & ~7u;
                    p->loads++;
                    int w = modfx_start(&p->m, fs_);
                    if (w) why = w;                         /* (MODFX_FAULT .. MODFX_REFUSED = FXH_WHY_*) */
                    else st = FXH_READY;
                }
            }
        }
    }
    uint32_t pm = irq_save();
    if (p->req == r) {                                     /* (not asked for something else meanwhile) */
        p->type = type; p->why = why; p->state = st;
        if (st == FXH_FAILED) { fxmods_fail_slot = s; fxmods_fails++; }
    }
    irq_restore(pm);
    p->done = r;
}

int fxmods_poll(void)
{
    for (int s = 0; s < FXH_SLOTS; s++) {
        uint32_t r = S[s].req;
        if (r == S[s].done) continue;
        int kind;
        int32_t type;
        do { r = S[s].req; __asm volatile("dmb" ::: "memory"); kind = S[s].req_kind; type = S[s].req_type;
             __asm volatile("dmb" ::: "memory"); } while (r != S[s].req);
        carry_out(s, r, kind, type);                       /* (one a pass: each takes a while) */
        return 1;
    }
    return 0;
}

/* v77: the modules changed (one installed, deleted, hidden, shown again): a slot whose type value now means another
 * module, or none, or one where there was none, loads again. Build 80: only those; the rest play on (every slot
 * reloaded before: a short silence in each). An install always goes to a new place, so the same id installed again
 * is another module here. The registry was built again: each slot's entry is looked up afresh. */
void fxmods_reload(void)
{
    for (int s = 0; s < FXH_SLOTS; s++) {
        struct slot *p = &S[s];
        if (p->done != p->req || p->req_type < 0 || p->state == FXH_EMPTY) continue;   /* (one asked for: loads anyway) */
        const uint8_t *f;
        uint32_t fo;
        const struct fxreg *g = fxreg_play(p->req_kind, p->req_type, &f, &fo);
        if (g && p->reg && g->num == p->reg_num && g->where == p->reg_where && g->at == p->reg_at) {
            p->reg = g;                                    /* the same module: it plays on */
            continue;
        }
        if (!g && p->state == FXH_FAILED && p->why == FXH_WHY_MISSING) continue;   /* (still none) */
        p->reg = 0;
        p->state = FXH_LOADING;                            /* (the DSP: dry until it's back) */
        p->done = p->req - 1u;
    }
}

uint32_t fxmods_ram_room(int kind)
{
    uint32_t m = 0;
    for (int s = 0; s < FXH_SLOTS; s++) {
        int k = s < 3 ? 1 : s < 6 ? 5 : s < 9 ? 6 : 7;
        if (k == kind && ram_len[s] > m) m = ram_len[s];
    }
    return m;
}

int fxmods_init(void)
{
    int r = modfx_sandbox_init(7, 15, FXMODS_MPU_BASE, FXMODS_MPU_LOG2, FXMODS_MPU_SRD, 0xC0u);   /* (fxmods.h) */
    for (int s = 0; s < FXH_SLOTS; s++) {
        S[s].req = S[s].done = 0; S[s].req_type = -1; S[s].state = FXH_EMPTY; S[s].type = -1; S[s].code_len = 0; S[s].reg = 0;
    }
    return r;
}

void fxmods_slot(int s, struct fxmods_info *o)
{
    if (!ok(s)) return;
    o->state = S[s].state; o->type = S[s].type; o->why = S[s].why;
    o->code = S[s].code_len; o->ram = S[s].m.ram_used; o->loads = S[s].loads;
    o->pc = S[s].m.pc; o->cfsr = S[s].m.cfsr; o->addr = S[s].m.addr;
    o->name = S[s].reg ? S[s].reg->name : "";
}

const char *fxmods_why(int why)
{
    static const char *const t[] = {"", "it crashed", "took too long", "bad output", "refused to start", "not installed",
                                    "no room", "damaged"};
    return why >= 0 && why < (int)(sizeof t / sizeof t[0]) ? t[why] : "?";
}
