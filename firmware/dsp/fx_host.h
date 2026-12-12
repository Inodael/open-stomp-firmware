/* The effect engines' host (dsp/fx_engine.h): os_dsp.cpp keeps one engine slot per OD/FX, Mod, Delay and Reverb
 * instance and asks the host for the engine of the type each one plays.
 *   - the pedal (drivers/fxmods.c): every engine is a module, packed into the firmware's resource area; the main
 *     loop (fxmods_poll) loads the one a slot wants into the module areas and starts it, in the sandbox
 *     (drivers/modfx.h). While it loads, and if it can't or fails, the block passes the dry signal.
 *   - the desktop builds (dsp/fx_host_builtin.cpp): the same engines compiled in, made and started at the start of
 *     the next block (fxh_tick): one block "loading", as on the pedal when the main loop is quick.
 * fxh_want / fxh_drop / fxh_process / fxh_state come from the DSP (on the pedal: the DSP interrupt). */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* slots: 0..2 OD/FX (the main block, extra instances 0, 1), 3..5 Mod, 6..8 Delay, 9..10 Reverb */
#define FXH_SLOTS 11
enum { FXH_EMPTY, FXH_LOADING, FXH_READY, FXH_FAILED };
enum { FXH_WHY_NONE, FXH_WHY_FAULT, FXH_WHY_TIME, FXH_WHY_NAN, FXH_WHY_REFUSED, FXH_WHY_MISSING, FXH_WHY_ROOM,
       FXH_WHY_BAD };                                     /* why a slot failed (the first four: modfx's MODFX_*) */

void fxh_init(float fs);                                  /* every slot empty; engines start at fs (dsp_init) */
int fxh_state(int slot);                                  /* FXH_* */
int32_t fxh_type(int slot);                                   /* the type it holds (ready or failed) */
/* make (again: from scratch) the engine of kind (fx_engine.h K_*) and type in the slot: FXH_LOADING until it runs.
 * type: the factory index (0, 1, ...) or an installed module's number (>= OSFX_NUM_BASE, v77) */
void fxh_want(int slot, int kind, int32_t type);
void fxh_drop(int slot);                                  /* nothing there (FXH_EMPTY) */
void fxh_tick(void);                                      /* the start of every block (dsp_process) */
/* build 77: 1 if the slot's engine is ready and plays stereo (OSFX_FLAG_STEREO: it takes y) */
int fxh_stereo(int slot);
/* a block through it (fx_engine.h process): 1 if it ran; 0 if it isn't ready, or failed now (x, y as they came).
 * y: NULL, a mono block (x alone: the module's chans 1); else the right side (chans 2: only where fxh_stereo) */
int fxh_process(int slot, float *x, float *y, int n, int on, const float *k, float k_ctl, unsigned flags);

#ifdef __cplusplus
}
#endif
