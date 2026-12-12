/* The effect engines compiled in (fx_host.h): the desktop builds (harness, the browser's simulator), and the QEMU
 * check that compares them with the modules (harness/qemu_fxdsp). An engine asked for is made in its slot's memory
 * and started at the start of the next block (fxh_tick), as the pedal's main loop would have loaded it. */
#include "fx_host.h"
#include "fx_engine.h"
#include <new>

namespace {

struct Ops {
    uint32_t size, arena;
    void (*make)(void *obj);
    bool (*start)(void *obj, float *arena, float fs);
    void (*process)(void *obj, float *x, float *y, int n, bool on, const float *k, float kc, unsigned fl);
    bool stereo;
};
template <class E> struct OpsOf {
    static void make(void *o) { new (o) E; }
    static bool start(void *o, float *a, float fs) { return static_cast<E *>(o)->start(a, fs); }
    static void process(void *o, float *x, float *y, int n, bool on, const float *k, float kc, unsigned fl)
    {
        static_cast<E *>(o)->process(x, E::STEREO ? y : nullptr, n, on, k, kc, fl);
    }
    static constexpr Ops ops = {(uint32_t)sizeof(E), E::ARENA, make, start, process, E::STEREO};
};
const Ops *find(int kind, int32_t t)                       /* (an installed module's number: none here) */
{
    static const Ops od[] = {OpsOf<fxe::OdE<0>>::ops, OpsOf<fxe::OdE<1>>::ops, OpsOf<fxe::OdE<2>>::ops, OpsOf<fxe::OdE<3>>::ops,
                             OpsOf<fxe::OdE<4>>::ops, OpsOf<fxe::OdE<5>>::ops, OpsOf<fxe::OdE<6>>::ops, OpsOf<fxe::OdE<7>>::ops,
                             OpsOf<fxe::OdE<8>>::ops, OpsOf<fxe::OdE<9>>::ops};
    static const Ops mod[] = {OpsOf<fxe::ModE<0>>::ops, OpsOf<fxe::ModE<1>>::ops, OpsOf<fxe::ModE<2>>::ops, OpsOf<fxe::ModE<3>>::ops,
                              OpsOf<fxe::ModE<4>>::ops, OpsOf<fxe::ModE<5>>::ops, OpsOf<fxe::ModE<6>>::ops, OpsOf<fxe::ModE<7>>::ops,
                              OpsOf<fxe::ModE<8>>::ops};
    static const Ops dly[] = {OpsOf<fxe::DlyE<0>>::ops, OpsOf<fxe::DlyE<1>>::ops, OpsOf<fxe::DlyE<2>>::ops, OpsOf<fxe::DlyE<3>>::ops,
                              OpsOf<fxe::DlyE<4>>::ops};
    static const Ops rev[] = {OpsOf<fxe::RevE<0>>::ops, OpsOf<fxe::RevE<1>>::ops, OpsOf<fxe::RevE<2>>::ops, OpsOf<fxe::RevE<3>>::ops,
                              OpsOf<fxe::RevE<4>>::ops};
    static_assert(sizeof od / sizeof od[0] == fxe::TYPES_OD && sizeof mod / sizeof mod[0] == fxe::TYPES_MOD &&
                  sizeof dly / sizeof dly[0] == fxe::TYPES_DLY && sizeof rev / sizeof rev[0] == fxe::TYPES_REV, "engines");
    if (t < 0 || t >= fxe::types_of(kind)) return nullptr;
    switch (kind) {
    case fxe::K_OD: return &od[t];
    case fxe::K_MOD: return &mod[t];
    case fxe::K_DLY: return &dly[t];
    case fxe::K_REV: return &rev[t];
    default: return nullptr;
    }
}

constexpr uint32_t OBJ = 16384;                            /* the largest engine object (checked in fxh_want) */
struct Slot {
    alignas(64) unsigned char obj[OBJ];
    float *arena;
    uint32_t arena_n;
    const Ops *ops;
    int32_t type;
    int state, kind;
};
/* each slot's arena: the most its kind needs (OD/FX none, Mod 8 KB, Delay 1 MB, Reverb Shimmer's) */
constexpr uint32_t ARENA_MOD = fxt::Mod::LEN, ARENA_DLY = fxt::Delay::LEN, ARENA_REV = fxe::rev_arena(fxt::REV_SHIMMER);
float mod_mem[3][ARENA_MOD], dly_mem[3][ARENA_DLY], rev_mem[2][ARENA_REV];
Slot slots[FXH_SLOTS];
float fs_ = 48000.0f;

Slot *at(int s) { return s >= 0 && s < FXH_SLOTS ? &slots[s] : nullptr; }

} // namespace

extern "C" void fxh_init(float fs)
{
    fs_ = fs;
    for (int s = 0; s < FXH_SLOTS; s++) { slots[s].state = FXH_EMPTY; slots[s].ops = nullptr; slots[s].type = -1; }
}

extern "C" int fxh_state(int s) { Slot *p = at(s); return p ? p->state : FXH_EMPTY; }
extern "C" int32_t fxh_type(int s) { Slot *p = at(s); return p ? p->type : -1; }

extern "C" void fxh_drop(int s)
{
    if (Slot *p = at(s)) { p->state = FXH_EMPTY; p->ops = nullptr; }
}

extern "C" void fxh_want(int s, int kind, int32_t type)
{
    Slot *p = at(s);
    if (!p) return;
    p->type = type; p->kind = kind;
    p->ops = nullptr;
    p->state = FXH_LOADING;
}

static void make(int s)
{
    Slot *p = &slots[s];
    int32_t type = p->type;
    int kind = p->kind;
    p->ops = find(kind, type);
    p->arena = s < 3 ? nullptr : s < 6 ? mod_mem[s - 3] : s < 9 ? dly_mem[s - 6] : rev_mem[s - 9];
    p->arena_n = s < 3 ? 0 : s < 6 ? ARENA_MOD : s < 9 ? ARENA_DLY : ARENA_REV;
    if (!p->ops) { p->state = FXH_FAILED; return; }
    if (p->ops->size > OBJ || p->ops->arena > p->arena_n) { p->ops = nullptr; p->state = FXH_FAILED; return; }
    p->ops->make(p->obj);
    p->state = p->ops->start(p->obj, p->arena, fs_) ? FXH_READY : FXH_FAILED;
    if (p->state != FXH_READY) p->ops = nullptr;
}

extern "C" void fxh_tick(void)
{
    for (int s = 0; s < FXH_SLOTS; s++) if (slots[s].state == FXH_LOADING) make(s);
}

extern "C" int fxh_stereo(int s)
{
    Slot *p = at(s);
    return p && p->state == FXH_READY && p->ops && p->ops->stereo;
}

extern "C" int fxh_process(int s, float *x, float *y, int n, int on, const float *k, float k_ctl, unsigned flags)
{
    Slot *p = at(s);
    if (!p || p->state != FXH_READY || !p->ops) return 0;
    p->ops->process(p->obj, x, y, n, on != 0, k, k_ctl, flags);
    return 1;
}
