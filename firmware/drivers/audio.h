/* Audio I/O: two MS1808 codecs on SAI1 (clock master) and SAI3 (slave), I2S 2x32-bit, 48 kHz.
 * See analysis/audio.md.
 *
 * Engine: the SAI interrupts (priority 0x40) only move samples between rings. Every `block`
 * frames of SAI1 L (the instrument input) the low-priority DSP interrupt (GPR_IRQ, 0xC0) runs the
 * processor on one block of floats; the result goes to all four outputs (left and right slots may differ). */
#pragma once
#include <stdint.h>

#define AUDIO_CH 4          /* channels: SAI1 L, SAI1 R, SAI3 L, SAI3 R */
#define AUDIO_BLOCK_MAX 64

struct audio_stats {
    uint32_t frames[2];     /* frames received on SAI1, SAI3 */
    uint32_t errors[2];     /* FIFO errors (RX overrun / TX underrun) on SAI1, SAI3 */
    uint32_t starved[2];    /* TX frames sent as silence because no processed audio was ready */
    uint32_t peak[AUDIO_CH];/* max |input sample| since last audio_take(), full scale 2^31 */
    uint32_t out_peak;      /* max |output sample| since last audio_take() */
    uint32_t blocks;        /* processed blocks */
    uint32_t late;          /* times the DSP found more than 2 blocks waiting */
    uint32_t dsp_cycles;    /* CPU cycles of the last block (issue #49: of a block, not of an interrupt, which near 100 %
                               runs many blocks back to back and read as thousands of %) */
    uint32_t dsp_cycles_max;/* max since last audio_take() */
    uint32_t overloads;     /* times the DSP fell more than AUDIO_OVL_BLOCKS behind (then: 50 ms of silence) */
    uint32_t ovl_gap;       /* v59g: at the last overload, cycles since the DSP interrupt last finished (large: it was
                               held off; small: its own work fell behind) */
    uint32_t ovl_cyc;       /* v59g: at the last overload, the cycles of the DSP interrupt before it */
    uint32_t ovl_starved;   /* issue #49: overloads called by audio_shed() (the main loop starved; also in overloads) */
};
/* Overload: more than this many blocks waiting means the processor takes longer than real time. The backlog is
 * dropped and AUDIO_SHED_MS of blocks go out as silence without the processor, so everything else (main loop: UI,
 * buttons, USB control) keeps running; then the processor resumes, fading in over one block. */
#define AUDIO_OVL_BLOCKS 4u
#define AUDIO_SHED_MS    50u

typedef void (*audio_proc_fn)(const float *in, float *out, int n);
/* stereo: out_l goes to every output's left slot, out_r to every right slot */
typedef void (*audio_proc2_fn)(const float *in, float *out_l, float *out_r, int n);

/* Returns 0 on success, nonzero if the audio PLL did not lock. */
int audio_init(void);
/* block: frames per DSP call (8..AUDIO_BLOCK_MAX, multiple of 8). */
void audio_start_block(int block);
static inline void audio_start(void) { audio_start_block(32); }
/* Install a block processor (called from the DSP interrupt). NULL = built-in monitor. */
void audio_set_processor(audio_proc_fn fn);      /* mono: the same signal on left and right */
void audio_set_processor2(audio_proc2_fn fn);    /* stereo, instead of the mono one (NULL: back to it) */
/* v48c: in the processor, SAI3's left and right (the Bluetooth module's audio) for the same block. */
void audio_aux(const float **l, const float **r);
/* Called from the DSP interrupt after every run (~1.5 kHz at 32-frame blocks): input polling. */
void audio_set_tick(void (*fn)(void));
/* Called from the SAI1 interrupt (~6 kHz) with the stacked registers of what it interrupted (hang detection) and the
 * interrupt's EXC_RETURN (v75: which stack that frame is on; the module sandbox's time limit, modfx_tick). */
void audio_set_watch(void (*fn)(const uint32_t *frame, uint32_t exc_return));
/* Issue #49: from the hang watch (the SAI1 interrupt) when the main loop is starved by a DSP that keeps up but leaves
 * it almost no time (about 98-100 %: never AUDIO_OVL_BLOCKS behind, so no overload): shed as at an overload, so the
 * main loop runs again and its overload protection switches the heaviest block off. */
void audio_shed(void);
/* CPU cycles spent in the DSP interrupt since start, the run in progress included (wraps: take differences). */
uint32_t audio_busy_cycles(void);
/* Built-in monitor: input 0 (SAI1 L) -> all outputs with DC block and gain glide; -1 = silence. */
void audio_monitor(int ch);
void audio_set_gain(float g);
/* Copies the counters and peaks, and resets the peaks and the cycle maximum. */
void audio_take(struct audio_stats *out);
/* Pause: the DSP interrupt keeps the rings moving but outputs silence and skips the processor,
 * so the main loop may change state the processor uses (e.g. load a NAM model). */
void audio_dsp_pause(int on);
/* Copies the counters only (peaks and the cycle maximum are left alone). */
void audio_take_counters(struct audio_stats *out);
