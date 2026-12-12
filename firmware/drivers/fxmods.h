/* The pedal's effect engines: every OD/FX, Mod, Delay and Reverb type is a module (tools/fxmods.py packs them into
 * the resource area), loaded when a block plays it. This is dsp/fx_host.h's host on the pedal:
 *   - the DSP asks for an engine (fxh_want) and runs it (fxh_process: modfx_process, in the sandbox);
 *   - the main loop (fxmods_poll) loads what was asked: the file out of flash into RAM, its code into the code pool
 *     (the ITCM after the app: app.ld __modcode_start), its RAM in the slot's part of the module RAM, then starts
 *     it (modfx_start: from the main loop, the DSP running meanwhile).
 * A module that can't be loaded or fails (modfx: a fault, too long, NaN) leaves its block dry: the pedal plays on. */
#pragma once
#include <stdint.h>

#ifndef FXMODS_RAM_BASE                                    /* (harness/qemu_fxdsp: elsewhere) */
#define FXMODS_RAM_BASE 0x80300000u                        /* 4 MB of module RAM (the looper starts after it) */
/* ... as MPU subregions 3..6 of an 8 MB region at 0x80000000 (0..2: the framebuffer, .sdram, .tuner; 7: the looper) */
#define FXMODS_MPU_BASE 0x80000000u
#define FXMODS_MPU_LOG2 23
#define FXMODS_MPU_SRD  0x87u
#endif

int fxmods_init(void);                                     /* the sandbox (the MPU set up first): 0 if it worked */
int fxmods_poll(void);                                     /* the main loop: 1 if it loaded something */
void fxmods_reload(void);                                  /* v77: the modules changed: what plays loads again */

struct fxmods_info {
    int state, type, why;                                  /* fx_host.h FXH_*, FXH_WHY_* */
    uint32_t code, ram, loads, pc, cfsr, addr;
    const char *name;
};
void fxmods_slot(int slot, struct fxmods_info *o);
const char *fxmods_why(int why);
uint32_t fxmods_code_free(void), fxmods_code_size(void);
extern volatile uint32_t fxmods_fails;
extern volatile float fxmods_bpm;                          /* v77: the tempo the modules get (beats per minute) */                     /* counts failures (the UI shows the newest) */
extern volatile int fxmods_fail_slot;
