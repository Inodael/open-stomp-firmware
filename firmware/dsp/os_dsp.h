/* Open Stomp DSP chain: hardware-independent, shared by the firmware and the desktop harness.
 * Mono in; out mono, or stereo (build 77, out_stereo); float samples in -1..1, any block size up to DSP_MAX_BLOCK
 * (the cab only runs on multiples of 32).
 *
 * Chain: DC block -> the eight blocks in `order` (default Gate, Drive, Amp, Cab, EQ, Mod, Delay, Reverb)
 *        -> the preset's volume (build 92) -> Output level -> global EQ -> safety limiter. The app loads the NAM model (nam_load) before audio starts.
 * Every field is read once per block and smoothed inside, so the UI may write them at any time.
 * On/off flags are floats (0 = off, 1 = on) so the UI treats every control the same way.
 *
 * Stereo (out_stereo 1), as Helix does it: the chain starts mono (the input); an effect that plays stereo (a module
 * with OSFX_FLAG_STEREO, fxh_stereo) makes it stereo from there on; a mono block after that plays the two sides' mix
 * ((L + R) / 2) and its output goes to both (the chain is mono again). Mono blocks: the amp, the cab, the wah, the
 * OD/FX types, every mono module; the gate detects on the mix and gates both sides alike. Both sides: the EQs, the
 * output level, the duck, the global EQ; the limiter is linked. Where a block turns from stereo to mono or back (a
 * type change, a module loading) the sides glide (10 ms). A change of out_stereo switches at the bottom of the
 * chain's duck (as a new order; the first block after dsp_init takes it as it is). Mono (out_stereo 0) is the chain as
 * before, sample for sample. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define DSP_MAX_BLOCK 64
#define DSP_DELAY_MAX_MS 2000.0f
#define DSP_BLOCKS 8           /* 0 gate, 1 drive, 2 amp, 3 cab, 4 eq, 5 mod, 6 delay, 7 reverb */
#define DSP_NX     13          /* v58: extra instances: 2 OD/FX, 2 EQ, 2 Mod, 2 Delay, 1 Reverb; v60e: + the Wah;
                                  build 83: + the Split; build 139: + a second Amp and Cab */
#define DSP_X0     DSP_BLOCKS  /* the first extra instance's id in a chain */
#define DSP_INST   (DSP_BLOCKS + DSP_NX)
#define DSP_CHAIN  12          /* the longest free chain */
#define DSP_XK     16          /* knobs per extra instance (the Parametric EQ's 16) */
#define DSP_XKIND(i) ((i) < 2 ? 1 : (i) < 4 ? 4 : (i) < 6 ? 5 : (i) < 8 ? 6 : (i) < 9 ? 7 : (i) < 10 ? 8 : (i) < 11 ? 9 : \
                      (i) < 12 ? 2 : 3)
/* v60e: kind 8, the Wah (extra instance 9 only; no main block): type = its model, k[0] position (0 heel .. 1 toe),
 * k[1] mix, k[2] level (dB) */
#define DSP_WAH    9
#define DSP_WAH_MODELS 5
/* build 83: kind 9, the Split (extra instance 10 only): two rows that run side by side, then the Merge. In a free chain
 * the instances right after it whose row (dsp_params.row) is 1 (A) or 2 (B) are its rows, in chain order; the first
 * one with row 0, or the end of the chain, is the Merge. Each row starts from the chain's signal at the Split (the
 * mix of the sides, if it was stereo) and is mono (a stereo effect plays mono there). The Merge: row A at k[0] dB
 * panned k[2] (-1 left .. 1 right), row B at k[1] dB panned k[3]; the pans are balance-style (a side at 1 until the
 * pan leaves it), so A hard left and B hard right give each side its row as it is. After it the chain is stereo; with
 * the Mono output the two sides' mix ((L + R) / 2), so the rest of the chain is as before. type: 0 (Y: both rows get
 * the signal). Off: the rows are skipped and the signal passes (crossfaded). A change of the rows (which instances,
 * in which row) is a change of the chain: it switches at the bottom of the duck. */
#define DSP_SPLIT  10
#define DSP_SPLIT_TYPES 1
/* build 139: the second Amp (extra instance 11: NAM engine 1, nam_a2.h) and Cab (12: IR engine 1, ir_conv.h). Their
 * model / IR is the app's (it loads the engine); type is unused. Amp: k[0] input dB (-24..24), k[1] output dB (the
 * model's loudness matching added, as amp_out_db), k[2] the engine (0 Native, 1 Light: as amp_light). Cab: k[0] level dB
 * (-24..12), k[1] low cut Hz, k[2] high cut Hz (as cab_lcut / cab_hcut). Each as the first Amp / Cab otherwise. */
#define DSP_AMP2   11
#define DSP_CAB2   12
/* the kind (0..7) of a chain instance */
#define DSP_KIND(inst) ((inst) < DSP_BLOCKS ? (inst) : DSP_XKIND((inst) - DSP_BLOCKS))

struct dsp_params {
    float gate_on;           /* 0/1 */
    float gate_thresh_db;    /* -80..-20 dBFS: closes below this (6 dB hysteresis) */
    float drive_on;          /* 0/1: off = clean signal (crossfaded) */
    float drive;             /* 0..1 -> 0..40 dB into the 4x oversampled clipper */
    float tone;              /* 0..1 -> low-pass 800 Hz .. 16 kHz */
    float mix;               /* 0..1 dry/driven blend */
    float amp_on;            /* 0/1: NAM amp (crossfaded); without a loaded model it passes through */
    float amp_in_db;         /* -24..+24 dB into the model */
    float amp_out_db;        /* -36..+12 dB after it */
    float delay_on;          /* 0/1: off stops feeding the delay; the tail rings out */
    float delay_ms;          /* 20..DSP_DELAY_MAX_MS */
    float delay_fb;          /* 0..0.9 feedback */
    float delay_mix;         /* 0..1 echo level */
    float level;             /* 0..1 output gain (the master volume curve) */
    /* appended, so older positional initializers leave the cab off */
    float cab_on;            /* 0/1: cabinet IR after the amp (crossfaded); without an IR it passes through */
    float cab_level_db;      /* -24..+12 dB after it */
    float eq_on;             /* 0/1: off = flat (everything glides to flat); the EQ's type and knobs: eq_type, eq_k */
    float eq_unused[4];      /* (v28's bass / mid / mid Hz / treble; now eq_k) */
    float mod_on;            /* 0/1: chorus (its mix glides to 0 when off) */
    float mod_rate_hz;       /* 0.1..5 Hz */
    float mod_depth;         /* 0..1 */
    float mod_mix;           /* 0..1 */
    float rev_on;            /* 0/1: off stops feeding the reverb; the tail rings out */
    float rev_decay;         /* 0..1 */
    float rev_tone;          /* 0..1 dark..bright */
    float rev_mix;           /* 0..1 */
    int8_t order[DSP_BLOCKS]; /* chain order (block ids); not a permutation of 0..7 (e.g. all 0) = default */
    float *tap;              /* optional (NULL: none): n samples of the chain's output before the level, through
                                their own peak limiter (USB recording, independent of the master knob) */
    float od_type;           /* OD/FX type (od_fx.h): 0 = the drive above (drive/tone/mix), 1..9 stock-style types */
    float od_k[4];           /* that type's knobs, 0..1, in the UI's order; a type change glides through clean (8 ms) */
    float eq_type;           /* EQ type (eq_design.h): 0 Parametric, 1 6-band, 2 10-band; a change glides through flat */
    float eq_k[16];          /* that type's knobs in natural units (eq_design.h, EQ_K) */
    float geq_on;            /* global EQ (Parametric) after the output level, on the outputs only (not tap) */
    float geq_k[16];
    /* v34: the mod / delay / reverb types (fx_types.h) and their knobs in natural units, in the UI's order. The
     * fields above for them are unused now (mod_rate_hz .. mod_mix, delay_fb, delay_mix, rev_decay .. rev_mix),
     * except delay_on, delay_ms, mod_on and rev_on. */
    float mod_type;          /* 0 Chorus, 1 Vibrato, 2 Flanger, 3 Phaser, 4 Uni-Vibe, 5 Tremolo, 6 Rotary, 7 Env filter, 8 Detune */
    float mod_k[5];
    float delay_type;        /* 0 Digital, 1 Analog, 2 Tape, 3 Mod, 4 Reverse: k = feedback, mix, then the type's own */
    float delay_k[4];
    float rev_type;          /* 0 Room, 1 Hall, 2 Plate, 3 Spring, 4 Shimmer */
    float rev_k[4];
    /* v39: the cab's own low and high cut (12 dB/oct, on the IR's output; the EQ engine's cuts, gliding). Off at or
     * below EQ_LCUT_OFF / at or above EQ_HCUT_OFF; 0 (older callers' zero-filled params) is off too. */
    float cab_lcut;          /* Hz */
    float cab_hcut;          /* Hz */
    /* v58: the free chain. chain_n > 0: the chain is chain[0..chain_n) (block instances: 0..7 the eight blocks above,
     * DSP_X0 + i the extra instance i; a block not listed doesn't run), instead of order. Extra instances (x[i]):
     * DSP_XKIND(i) is their kind (1 OD/FX, 4 EQ, 5 Mod, 6 Delay, 7 Reverb), each with its own state; k: the type's
     * knobs in natural units in the order the main block gets them (OD/FX type 0: gain, tone, blend; a delay: feedback,
     * mix, its own; then k[4] = the time in ms). A delay, mod or reverb that leaves the chain is cleared while it is
     * out (a slice per block), so it comes back silent. chain_n -1: an empty chain (0: order, as before v58). */
    int8_t chain_n;
    int8_t chain[DSP_CHAIN];
    struct dsp_x { float on, type; float k[DSP_XK]; } x[DSP_NX];
    /* v59e: 1 on the first block after the app paused the DSP (silent) to change presets: the new chain at once (no
     * duck running the old chain with the new values), fading in from silence */
    int8_t cut;
    /* v73: the amp's engine: 0 Native (the NAM model), 1 Light (dsp/nam_light.h: falls back to passing through when
     * none is loaded, so the app sends 1 only with one loaded). A change crossfades over 20 ms. */
    float amp_light;
    /* build 77: the output, 0 Mono (as before: out_r, tap_r copies of out, tap) or 1 Stereo (above); out_r: the right
     * output (NULL: none: out alone); tap_r: the tap's right side (NULL: none). Appended: older callers' zero-filled
     * params are mono, as before. */
    float out_stereo;
    float *out_r;
    float *tap_r;
    /* build 77: an installed module's knobs on the four main blocks (natural units, its own order: OSFX_MAX_KNOBS):
     * 0 OD/FX, 1 Mod, 2 Delay, 3 Reverb, used instead of od_k / mod_k / delay_k / rev_k while the block's type is a
     * module's number (>= OSFX_NUM_BASE). The copies (x[i]) take theirs in x[i].k. */
    float mk[4][8];
    /* build 83: each instance's row after the Split (0 the main chain, 1 row A, 2 row B; see DSP_SPLIT), and its
     * Stereo / Mono switch (1: a stereo effect plays mono; the sides glide over 10 ms as for a type change).
     * Appended: zero-filled params are the main chain, stereo effects in stereo, as before. */
    int8_t row[DSP_INST];
    int8_t st_mono[DSP_INST];
    /* build 88 (issue #1): delay and reverb tails at a preset change (cut): 0 Ring out (the engines of the blocks the
     * new chain has, on or off, carry on: no F_CUT for them), 1 Cut (every delay and reverb engine starts over from
     * silence), 2 As before (F_CUT to every engine: an off reverb drops its tail, an off delay rings on). Appended:
     * zero-filled params ring out. */
    uint8_t tails;
    /* build 92 (issue #19): the preset's own volume (the Mixer's This preset, key p_vol), dB: on the tap and on the
     * output, after the chain and before the level, gliding as the level does. Appended: zero-filled params are 0 dB. */
    float vol_db;
    /* build 92: level meters (NULL: off, nothing measured). Each block raises meter[] to its peaks (max |x|, both sides
     * when stereo): [DSP_MTR_IN(i)] / [DSP_MTR_OUT(i)] instance i's input / output (where it is in the chain; not in
     * it: untouched), [DSP_MTR_CHAIN] the chain's output with vol_db, before the level. The reader zeroes them. */
    float *meter;
};
#define DSP_MTR_IN(i)  (2 * (i))
#define DSP_MTR_OUT(i) (2 * (i) + 1)
#define DSP_MTR_CHAIN  (2 * DSP_INST)
#define DSP_METERS     (2 * DSP_INST + 1)

void dsp_init(float fs);
/* Clear every block's history and tails (gate, drive, the amp model's history, cab, EQ, mod, delay, reverb) and start
 * the smoothed controls from silence, keeping the chain order: the next blocks fade in from nothing. Only while
 * dsp_process is not running (the tuner calls it while the chain is idle). */
void dsp_reset(void);
/* n samples of in through the chain: out (the left, in stereo) and, if p->out_r, the right */
void dsp_process(const float *in, float *out, int n, const struct dsp_params *p);
/* v59e: the dearest block since the last reset: its cycles (returned) and each instance's (each[0..DSP_INST); each[DSP_INST]:
 * the rest of dsp_process). Zero on the desktop. */
uint32_t dsp_prof(uint32_t *each, int reset);
/* v73: where the Native / Light crossfade is (0 Native .. 1 Light). At 1, Native is idle (its history stale): the app
 * prewarms it (nam_reset, while amp_light is still 1) before sending 0. */
float dsp_amp_light(void);
/* Issue #49: the next change of the Amp's Engine jumps instead of crossfading (both engines run for the 20 ms of a
 * crossfade: too much right after an overload, whose silence and fade-in cover the jump). */
void dsp_amp_light_jump(void);
/* build 139: the same for each Amp: a = 0 the first, 1 the second (DSP_AMP2) */
float dsp_amp_light_at(int a);
void dsp_amp_light_jump_at(int a);
/* Learn Normalize (#98): Amp a's level measurement. on 1 starts it from nothing, 0 stops it. read: the samples counted so
 * far (only those with playing in them: input above -50 dBFS) and the K-weighted energy in and out of the model over
 * them (the Amp's input after its Input gain, its output before its Output gain). */
void dsp_amp_learn(int a, int on);
uint32_t dsp_amp_learn_read(int a, float *e_in, float *e_out);

#ifdef __cplusplus
}
#endif
