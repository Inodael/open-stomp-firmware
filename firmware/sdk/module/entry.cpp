/* An effect module's one entry point (sdk/os/osfx_abi.h). tools/osfx.py build compiles this with
 * -DEFFECT_PATH="effect.h" -DEFFECT_NAME=Name. The pedal runs os::Slot here, inside the module, so a module does
 * On / Off, tails and restarts the way built-in blocks do. */
#include "../os/osfx.h"
#include "../os/slot.h"
#include "../os/osfx_abi.h"
#include EFFECT_PATH

#define OSFX_CAT(a, b) a##b
#define OSFX_D(n) OSFX_CAT(os_effect_, n)

static os::Slot slot;                                   /* (constant-initialised: no constructors to run) */
alignas(64) static unsigned char obj[sizeof(EFFECT_NAME)];

extern "C" void __cxa_pure_virtual() { for (;;) {} }
extern "C" int *__errno(void) { static int e; return &e; }    /* (the C maths library's: DaisySP uses it) */

extern "C" __attribute__((section(".text.osfx_entry"), used)) void osfx_entry(osfx_call *c)
{
    if (c->op == OSFX_OP_START) {
        c->result = slot.start(OSFX_D(EFFECT_NAME), obj, c->arena, c->arena_floats, c->fs, 32) ? 1 : 0;
    } else if (c->op == OSFX_OP_PROCESS) {
        int n = c->n > OSFX_MAX_BLOCK ? OSFX_MAX_BLOCK : c->n;
        float *y = OSFX_D(EFFECT_NAME).info->is_stereo() && c->chans == 2 ? c->y : nullptr;   /* (chans 1: x alone) */
        slot.process(c->x, y, n, c->on != 0, c->kn, c->k_ctl, c->bpm);
        c->result = 1;
    }
}
