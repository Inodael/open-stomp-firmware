/* One effect type's engine (dsp/fx_engine.h) as a module (sdk/os/osfx_abi.h): tools/fxmods.py compiles this once per
 * type with -DENG_KIND=fxe::K_* -DENG_TYPE=n and packs the modules into the firmware's resource area. Unlike an SDK
 * effect's module (sdk/module/entry.cpp), no os::Slot: the engine does On / Off and glides itself, as the block
 * always did, so a module sounds exactly as the built-in block did. A STEREO engine's module is OSFX_FLAG_STEREO
 * (tools/fxmods.py). */
#include "fx_engine.h"
#include "../../sdk/os/osfx_abi.h"
#include <new>

using E = fxe::Pick<ENG_KIND, ENG_TYPE>::E;
alignas(64) static unsigned char obj[sizeof(E)];
static_assert(E::NK <= OSFX_MAX_KNOBS, "knobs");

extern "C" void __cxa_pure_virtual() { for (;;) {} }

extern "C" __attribute__((section(".text.osfx_entry"), used)) void osfx_entry(osfx_call *c)
{
    if (c->op == OSFX_OP_START) {
        if (c->arena_floats < E::ARENA) { c->result = 0; return; }
        E *e = new (obj) E;
        c->result = e->start(c->arena, c->fs) ? 1 : 0;
    } else if (c->op == OSFX_OP_PROCESS) {
        int n = c->n > OSFX_MAX_BLOCK ? OSFX_MAX_BLOCK : c->n;
        float *y = E::STEREO && c->chans == 2 ? c->y : nullptr;     /* (chans 1: x alone, as a mono block) */
        reinterpret_cast<E *>(obj)->process(c->x, y, n, c->on != 0, c->kn, c->k_ctl, c->flags);
        c->result = 1;
    }
}
