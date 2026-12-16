/* Drum machine (v51): synthesised drums playing a pattern, mixed into the outputs.
 *
 * Five voices, each a few operations a sample: kick (a sine falling in pitch, and a click), snare (two tones and
 * high-passed noise), closed and open hi-hat (high-passed noise; the closed one chokes the open), rim (a short tone
 * and click; also the metronome). Patterns are steps (sixteenths, or triplet eighths for 12/8 feels), written as
 * text in drums.c: X accent, x hit, o ghost, . rest.
 *
 * Threads: drums_process runs in the DSP interrupt. The main loop sets `pat`, `bpm`, `level` at any time (read once
 * a step / a block) and starts / stops with drums_cmd (the interrupt acts on it at its next block: a start begins
 * the pattern from its first step at once; a stop lets the voices ring out). */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DRUMS_PATTERNS 15            /* (drums.c checks it) */
enum { DR_KICK, DR_SNARE, DR_HAT, DR_OHAT, DR_RIM, DR_VOICES };

struct drums {
    /* set by the main loop */
    volatile int pat;               /* pattern index (drums_count()) */
    volatile float bpm;             /* beats a minute (30..300) */
    volatile float level;           /* linear */
    volatile int cmd;               /* 1 start, 2 stop: taken by the interrupt */
    /* read by the main loop */
    volatile int run;               /* playing */
    volatile uint32_t now;          /* the step playing now (in the pattern) */
    volatile uint32_t steps;        /* steps begun since the start */
    uint32_t step;                  /* the next step */
    uint32_t clock;                 /* samples since the start (tests: when a hit came) */
    /* the interrupt's own */
    float t;                        /* samples left in this step */
    uint32_t rng;
    float g;                        /* level, ramped per block */
    /* voices */
    float k_ph, k_penv, k_amp, k_click;
    float s_ph1, s_ph2, s_tamp, s_namp, s_x1, s_y;
    float h_amp, oh_amp, h_x1, h_x2, h_y1, h_y2;
    float r_ph, r_amp;
    float active;                   /* the voices' total envelope (0: silent: nothing computed) */
    /* constants (drums_init) */
    float k_pk, k_ak, k_ck, s_tk, s_nk, s_hpa, h_ck, h_ok, r_k;
    float hb0, hb1, hb2, ha1, ha2;  /* the hi-hats' high-pass (a biquad) */
    /* tests: each trigger's voice, step and sample (NULL: none kept) */
    void (*on_hit)(int voice, float vel, uint32_t step);
};

void drums_init(struct drums *D);
void drums_cmd(struct drums *D, int start);          /* main loop: 1 start (from the first step), 0 stop */
/* Interrupt: n samples of the drums (mono, level applied) into out (written, not added). */
void drums_process(struct drums *D, float *out, int n);
int drums_count(void);
const char *drums_name(int i);
int drums_steps(int i);                             /* steps in pattern i */
int drums_per_beat(int i);                          /* its steps a beat (4: sixteenths, 3: triplet eighths) */
/* build 140 (the looper's sync), main loop, interrupts off: samples from the next one processed until the next bar
 * (4 beats from the start) begins (0: stopped), and a bar's samples at the tempo */
uint32_t drums_to_bar(const struct drums *D);
uint32_t drums_bar_len(const struct drums *D);
/* For tests: pattern i's mark for a voice at a step ('.' none) */
char drums_mark(int i, int voice, int step);

#ifdef __cplusplus
}
#endif
