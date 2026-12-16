/* Looper (v45; build 140: undo levels, the loop point, stop modes, decay, half speed / reverse, armed starts, bars):
 * one mono int16 loop in the SDRAM.
 *
 * Memory: one block of `total` samples. Recording writes slot 0 (at most `cap` samples, total / 2). Once the loop's
 * length is known the block holds `slots` copies of it (2 .. LOOP_SLOTS, as many as fit, at most `max_slots`): the one
 * that plays (cur), the versions before it (undo, up to slots - 1) and after it (redo).
 *
 * The loop plays from slot cur. Overdubbing writes slot cur + the input into the next slot (cur + 1, round the
 * block), from where the layer began, for one lap of the loop; when the lap is done that slot plays (the one before
 * holds the loop as it was: undo goes back a slot, redo forward), and further laps of the same overdub add in place:
 * one overdub (A to A) is one layer, however long. Stopping an overdub within its first lap lets the layer finish the
 * lap (copying the rest of the loop: no input) while it plays, so the change happens back where it began; stopped,
 * the main loop copies the rest (looper_poll). The slot a layer writes is the oldest version (or the redo): it is lost.
 *
 * A footswitch press that begins an overdub and is then held (undo) must not cost the undo: the first bk_cap samples
 * an overdub writes over in the next slot are kept in bk, and dropping the overdub puts them back (looper_poll).
 *
 * The loop point (build 140): while nothing records, the input goes into a short ring (pre). A recording begins with
 * its last `late` samples (what was played just before the press: a late press doesn't cut the first note), and the
 * LOOP_XF samples before those are crossfaded into the recording's end, so the loop's last sample leads into its
 * first as the playing did: no click, no gap. Without them (just after power-on) the ends fade instead.
 *
 * Threads: looper_process runs in the DSP interrupt; looper_cmd in the main loop with interrupts off (it only
 * changes a few fields, and the loop point at the end of a recording: LOOP_XF samples); looper_poll in the main loop
 * while stopped (the interrupt doesn't touch the slots then). Gains ramp over a block: no clicks at starts / stops. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { LOOP_EMPTY, LOOP_REC, LOOP_PLAY, LOOP_DUB, LOOP_STOP,
       LOOP_ARM };     /* build 140: waiting to record (for the bar: start_in, or for playing: thresh) */
enum { LOOP_A = 1,     /* record -> play (or overdub) -> overdub -> play ...; stopped: play */
       LOOP_B,         /* stop; stopped: play from the start */
       LOOP_UNDO,      /* recording: cancel; overdubbing: drop it (the whole overdub); else undo (none left: redo) */
       LOOP_CLEAR,     /* fade out, then empty */
       LOOP_REDO };    /* build 140: redo (none: -1) */
enum { LOOP_STOP_NOW, LOOP_STOP_FADE, LOOP_STOP_END };   /* build 140: how B stops a playing loop */
#define LOOP_FADE  64u              /* samples faded at a recording's ends (without the loop point) */
#define LOOP_MIN   4800u            /* a recording shorter than this (0.1 s) is dropped */
#define LOOP_SLOTS 9u               /* versions at most: 8 levels of undo */
#define LOOP_XF    480u             /* the loop point's crossfade (10 ms) */
#define LOOP_LATE  960u             /* a press starts the recording this much earlier (20 ms) */
#define LOOP_PRE   2048u            /* the ring (pre): LOOP_XF + LOOP_LATE and some */
#define LOOP_FADE_OUT 96000u        /* Stop: Fade out (2 s) */
/* events for the main loop / the drums (ev, bits; whoever reads them clears them) */
#define LOOP_EV_START 1u            /* the loop began playing from its top (a recording ended, or a start) */
#define LOOP_EV_STOP  2u            /* the loop stopped */
#define LOOP_EV_REC   4u            /* a recording began */

struct looper {
    int16_t *mem;
    uint32_t total, cap;            /* samples in the block; the longest recording (total / 2) */
    volatile uint32_t len, pos;     /* the loop's length (0: none); where it plays / records (stopped: see above) */
    volatile int state;             /* LOOP_* */
    volatile int cur;               /* the slot that plays */
    int slots;                      /* slots of len in the block (set when a recording ends) */
    volatile int layer;             /* 0 none, 1 overdubbing (its first lap, into the next slot), 2 finishing that lap,
                                       3 overdubbing past it (in place in slot cur) */
    volatile int swap_at_end;       /* the finished layer becomes the loop (0: undone while finishing) */
    volatile uint32_t lap;          /* samples of the layer done */
    volatile int can_undo, can_redo;   /* levels (build 140: counts; was 0 / 1) */
    volatile int clearing;          /* LOOP_CLEAR: empty once faded out */
    int16_t *bk;                    /* what an overdub's start wrote over (see above) */
    uint32_t bk_cap, p0;            /* its size; where the overdub began */
    volatile uint32_t restore_n;    /* dropped: samples of bk to put back (looper_poll) */
    int prev_undo, prev_redo;       /* undo / redo as they were before the overdub */
    float ig, pg;                   /* input (record) / playback gains, ramped per block */
    /* build 140 */
    int16_t *pre;                   /* the ring (LOOP_PRE samples) */
    uint32_t pre_w, pre_n;          /* where it writes next; samples in it (to LOOP_PRE) */
    uint32_t seam_at, seam_n;       /* the crossfade's samples in pre (written no more while recording) */
    volatile uint32_t start_in;     /* LOOP_ARM for the bar: samples to go (set before LOOP_A; 0: not that) */
    volatile uint32_t end_at;       /* recording: ends at this position (on a bar; 0: on the press) */
    volatile uint32_t bar;          /* the main loop: a bar's samples while the drums lead (0: they don't) */
    int rec_bar;                    /* the recording began on a bar (its end goes on one too) */
    volatile float thresh;          /* the main loop: LOOP_ARM for playing: the input level that starts it (0: off) */
    volatile int after_rec_dub;     /* after recording: overdub (1) or play (0) (the main loop sets it) */
    volatile int stop_mode;         /* LOOP_STOP_* (the main loop) */
    volatile float fb;              /* the main loop: the loop's level each overdub lap (1: kept; build 140: decay) */
    volatile int rev, half;         /* the main loop: plays backwards; at half speed (an octave down) */
    volatile int max_slots;         /* the main loop: versions at most (2: one undo level, as before build 140) */
    volatile int stopping;          /* B pressed: 1 fading out (fade_n samples left), 2 at the loop's end */
    volatile uint32_t ev, ev_irq;   /* LOOP_EV_* (the same twice: the main loop's, the interrupt's) */
    uint32_t fade_n;
    int dir, ldir;                  /* playing: +1 / -1; the layer's (a reverse waits for its first lap) */
    int ph;                         /* half speed: the half step between two samples */
    float lfb, hin;                 /* the layer's decay; half speed: the input sample before */
};

/* mem: `total` samples; pre: LOOP_PRE samples */
void looper_init(struct looper *L, int16_t *mem, uint32_t total, int16_t *bk, uint32_t bk_cap, int16_t *pre);
/* the slot s's samples */
static inline int16_t *looper_slot(const struct looper *L, int s) { return L->mem + (uint32_t)s * L->len; }
/* Interrupt: records `in` (when recording / overdubbing), writes the loop's playback to `out` (0 when none). */
void looper_process(struct looper *L, const float *in, float *out, int n);
/* Main loop, interrupts off. Returns: LOOP_UNDO / LOOP_REDO 1 undone, 2 redone, 3 dropped; others 0; -1 nothing to
 * do. */
int looper_cmd(struct looper *L, int cmd);
/* Main loop: put back what a dropped overdub wrote over; stopped with a layer still finishing: copy up to `max`
 * samples of the rest (0: all). 1 = still busy. */
int looper_poll(struct looper *L, uint32_t max);
/* Main loop, interrupts off (build 140): slot 0 holds `len` samples written while empty: they are the loop, stopped.
 * 0, or -1 (empty first; a length out of range). */
int looper_load(struct looper *L, uint32_t len);
/* Main loop, interrupts off (build 140): empty at once (no fade: a load follows) */
void looper_empty(struct looper *L);
/* Main loop: looper_poll may run (stopped, faded out). */
int looper_idle(const struct looper *L);
/* Main loop: the loop's peaks (0..255) in `bins` pieces of it, `max` samples of it a call from where *at is (0 at
 * first), recording: of what is recorded (the pieces of cap). 1 when the whole loop was seen. */
int looper_peaks(const struct looper *L, uint8_t *peak, int bins, uint32_t *at, uint32_t max);

#ifdef __cplusplus
}
#endif
