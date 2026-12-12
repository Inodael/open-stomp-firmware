/* Loaded effect modules (.osfx, sdk/os/osfx_abi.h): the loader and the sandbox they run in.
 *
 * A module's code goes into a module area in ITCM, its memory (stack, state, arena) into module RAM: one MPU
 * region, the only memory unprivileged code may write. Every call into a module runs it unprivileged, in Thread
 * mode on its own stack (entered by an exception return when called from an interrupt), and it comes back
 * through SVC. Whatever it does wrong ends the call instead of the pedal:
 *   - a write (or read) outside its RAM, an undefined instruction, a jump into nowhere: the fault handler
 *     (modfx_fault, through fault_entry) sends it to the SVC that ends the call;
 *   - too long: modfx_tick, from an interrupt above the DSP (SAI1, 6 kHz), does the same past the limit;
 *   - NaN or infinity out: caught after the call.
 * The module is then switched off (state MODFX_OFF, why = the reason) and its block passes the dry signal.
 *
 * Interrupts above the DSP keep running while a module does (they are privileged: the MPU doesn't restrict
 * them). START runs from the main loop, unprivileged too, with the DSP free to interrupt it: an effect's init()
 * can take a while without the audio dropping. */
#pragma once
#include <stdint.h>
#include "../sdk/os/osfx_abi.h"

enum { MODFX_EMPTY, MODFX_LOADED, MODFX_READY, MODFX_OFF };
enum { MODFX_OK, MODFX_FAULT, MODFX_TIME, MODFX_NAN, MODFX_REFUSED };          /* why a module was switched off */
enum { MODFX_E_FORMAT = -1, MODFX_E_CRC = -2, MODFX_E_LAYOUT = -3, MODFX_E_ROOM = -4, MODFX_E_STATE = -5 };

struct modfx {
    struct osfx_header h;
    uint8_t *code, *ram;                  /* where it was loaded */
    struct osfx_call *call;
    uint32_t entry, stack_top, ram_used;
    volatile int state;
    int why;                              /* MODFX_FAULT ...: what switched it off */
    uint32_t pc, cfsr, addr;              /* what ended it: the pc (0: unknown), fault status, address */
};

/* The MPU for the sandbox, once at start (interrupts off, MPU on):
 *   every region but code_region loses unprivileged access (privileged code sees no change); code_region (the
 *   ITCM, read-only) stays readable and runnable by all: module code runs from it;
 *   ram_region = the module RAM, ram_base / 2^ram_log2 bytes: read / write for all, never run, write-back; ram_srd:
 *   eighths of it left out (MPU subregions: bit i = the i-th eighth is not module RAM; 0: all of it);
 *   the SVC priority just above dsp_prio (the DSP interrupt's): modules called by the DSP run with BASEPRI at
 *   dsp_prio, so the DSP can't re-enter. Returns -1 if the MPU lacks the regions. */
int modfx_sandbox_init(int code_region, int ram_region, uint32_t ram_base, int ram_log2, uint32_t ram_srd,
                       uint32_t dsp_prio);

/* file[0..size): check it (format and ABI: OSFX_FORMAT / OSFX_ABI only, else MODFX_E_FORMAT; CRC; layout) and
 * place it: code at code_at (8-aligned, code_room bytes, in the code region's ITCM), RAM at ram_at (64-aligned, ram_room bytes, in the module RAM). 0 or MODFX_E_*.
 * From the main loop, with m not in use by the DSP (m->state is MODFX_EMPTY while it loads). */
int modfx_load(struct modfx *m, const uint8_t *file, uint32_t size, uint8_t *code_at, uint32_t code_room,
               uint8_t *ram_at, uint32_t ram_room);
uint32_t modfx_ram_need(const struct osfx_header *h);   /* bytes of module RAM it takes */

/* Make the effect (its init()): from the main loop. MODFX_READY when it worked. */
int modfx_start(struct modfx *m, float fs);

/* One block, in place (n <= OSFX_MAX_BLOCK, kn: h.nknobs values): from the DSP. y: 0, a mono block (chans 1: x
 * alone); else the right side, x the left (chans 2; a module without OSFX_FLAG_STEREO gets a mono block anyway, y
 * untouched). 1 if the module ran; 0 if it isn't ready or was switched off now (x, y are then left as they came in:
 * the dry signal). */
int modfx_process(struct modfx *m, float *x, float *y, int n, int on, const float *kn, float k_ctl, float bpm);

/* time limits, in modfx_tick calls (6 kHz on the pedal: 6 = 1 ms) */
extern uint32_t modfx_limit_process, modfx_limit_start;

/* From an interrupt above the DSP, regularly: frame = the stacked registers of what it interrupted (from PSP when
 * exc_return says so), exc_return = its LR on entry. */
void modfx_tick(uint32_t *frame, uint32_t exc_return);

/* From the fault handler (fault_entry, in modfx.c, does this): if the fault is a module's, end its call and
 * return the EXC_RETURN to leave the handler with; else 0. */
uint32_t modfx_fault(uint32_t *frame, uint32_t exc_return);
