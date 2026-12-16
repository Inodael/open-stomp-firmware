/* Looper (v45; build 140): see looper.h. */
#include "looper.h"

static inline int16_t sat16(float x)
{
    x *= 32767.0f;
    if (x > 32767.0f) return 32767;
    if (x < -32768.0f) return -32768;
    return (int16_t)(x + (x >= 0.0f ? 0.5f : -0.5f));
}
static inline float abs_f(float x) { return x < 0.0f ? -x : x; }

void looper_init(struct looper *L, int16_t *mem, uint32_t total, int16_t *bk, uint32_t bk_cap, int16_t *pre)
{
    L->mem = mem; L->total = total; L->cap = total / 2u; L->bk = bk; L->bk_cap = bk_cap; L->pre = pre;
    L->restore_n = 0; L->p0 = 0;
    L->len = L->pos = L->lap = 0;
    L->state = LOOP_EMPTY; L->cur = 0; L->slots = 2; L->layer = 0; L->swap_at_end = 1;
    L->can_undo = L->can_redo = 0; L->clearing = 0; L->after_rec_dub = 0;
    L->ig = L->pg = 0.0f;
    L->pre_w = L->pre_n = L->seam_at = L->seam_n = 0;
    L->start_in = L->end_at = L->bar = 0; L->rec_bar = 0; L->thresh = 0.0f;
    L->stop_mode = LOOP_STOP_NOW; L->fb = 1.0f; L->rev = L->half = 0; L->max_slots = (int)LOOP_SLOTS;
    L->stopping = 0; L->ev = L->ev_irq = 0; L->fade_n = 0;
    L->dir = L->ldir = 1; L->ph = 0; L->lfb = 1.0f; L->hin = 0.0f;
}

static void ev(struct looper *L, uint32_t e) { L->ev |= e; L->ev_irq |= e; }
static int nxt(const struct looper *L, int c) { return c + 1 < L->slots ? c + 1 : 0; }
static int prv(const struct looper *L, int c) { return c > 0 ? c - 1 : L->slots - 1; }
/* the undo levels a layer leaves before it: the next slot it writes may be the oldest version */
static int kept(const struct looper *L) { return L->prev_undo < L->slots - 2 ? L->prev_undo : L->slots - 2; }
static uint32_t step(uint32_t p, int dir, uint32_t len, int *wrap)
{
    if (dir > 0) { if (++p >= len) { p = 0; *wrap = 1; } return p; }
    if (p == 0) { *wrap = 1; return len - 1; }
    return p - 1;
}

static void empty(struct looper *L)
{
    if (L->state == LOOP_PLAY || L->state == LOOP_DUB) ev(L, LOOP_EV_STOP);
    L->state = LOOP_EMPTY; L->len = L->pos = L->lap = 0; L->layer = 0;
    L->can_undo = L->can_redo = 0; L->clearing = 0; L->restore_n = 0;
    L->stopping = 0; L->start_in = 0; L->end_at = 0; L->rec_bar = 0; L->pre_n = 0;
}

/* a recording begins: `late` samples of the ring first (what was just played), the crossfade's before them */
static void rec_begin(struct looper *L, uint32_t late, int on_bar)
{
    uint32_t avail = L->pre_n;
    if (late > avail) late = avail;
    if (late > L->cap) late = 0;
    uint32_t start = (L->pre_w + LOOP_PRE - late) % LOOP_PRE;
    for (uint32_t i = 0; i < late; i++) L->mem[i] = L->pre[(start + i) % LOOP_PRE];
    L->seam_n = avail - late >= LOOP_XF ? LOOP_XF : 0;
    L->seam_at = (start + LOOP_PRE - L->seam_n) % LOOP_PRE;
    L->cur = 0; L->pos = late; L->len = 0; L->layer = 0; L->end_at = 0; L->rec_bar = on_bar; L->start_in = 0;
    L->ig = late || L->seam_n ? 1.0f : 0.0f;              /* (the playing goes on from the ring: no fade in) */
    L->state = LOOP_REC; ev(L, LOOP_EV_REC);
}

static void layer_start(struct looper *L)
{
    L->prev_undo = L->can_undo; L->prev_redo = L->can_redo;
    L->layer = 1; L->lap = 0; L->p0 = L->pos; L->swap_at_end = 1; L->can_undo = L->can_redo = 0;
    L->ldir = L->rev ? -1 : 1; L->lfb = L->fb;
}

static void layer_done(struct looper *L)                   /* the layer's first lap is written */
{
    if (L->layer == 1) {                                   /* still overdubbing: it plays now, and the next laps add to it
                                                              in place (the loop as it was stays in the slot before) */
        L->cur = nxt(L, L->cur); L->layer = 3;
        return;
    }
    L->layer = 0;
    if (L->swap_at_end) { L->cur = nxt(L, L->cur); L->can_undo = kept(L) + 1; L->can_redo = 0; }
    else { L->can_undo = kept(L); L->can_redo = 1; }
}

static void dub_end(struct looper *L)                      /* overdubbing stops */
{
    if (L->layer == 3) { L->layer = 0; L->can_undo = kept(L) + 1; L->can_redo = 0; }   /* (the first lap was done) */
    else L->layer = 2;                                     /* the first lap: it finishes (without input) */
}

static void set_slots(struct looper *L, uint32_t n)       /* the versions of a loop n long that fit */
{
    uint32_t k = L->total / n;
    if (k > LOOP_SLOTS) k = LOOP_SLOTS;
    if ((int)k > L->max_slots) k = (uint32_t)L->max_slots;
    if (k < 2) k = 2;
    L->slots = (int)k; L->cur = 0; L->can_undo = L->can_redo = 0;
}

void looper_empty(struct looper *L) { empty(L); L->ig = L->pg = 0.0f; }

int looper_load(struct looper *L, uint32_t len)
{
    if (L->state != LOOP_EMPTY || len < LOOP_MIN || len > L->cap) return -1;
    set_slots(L, len);
    L->len = len; L->pos = 0; L->layer = 0; L->lap = 0; L->restore_n = 0;
    L->ig = L->pg = 0.0f; L->clearing = 0; L->stopping = 0; L->ph = 0;
    L->state = LOOP_STOP;
    return 0;
}

static void rec_end(struct looper *L, int next)            /* the recording is the loop; next: PLAY / DUB / STOP */
{
    uint32_t n = L->pos;
    if (n < LOOP_MIN) { empty(L); return; }
    int16_t *b = L->mem;
    if (L->seam_n == LOOP_XF && n >= 2u * LOOP_XF) {       /* build 140: the loop point: the end leads into the start */
        for (uint32_t i = 0; i < LOOP_XF; i++) {
            float w = (float)(i + 1) / (float)(LOOP_XF + 1);
            float x = (float)b[n - LOOP_XF + i] * (1.0f - w) + (float)L->pre[(L->seam_at + i) % LOOP_PRE] * w;
            b[n - LOOP_XF + i] = (int16_t)(x + (x >= 0.0f ? 0.5f : -0.5f));
        }
    } else {
        for (uint32_t i = 0; i < LOOP_FADE && i < n; i++)
            b[n - 1 - i] = (int16_t)((int32_t)b[n - 1 - i] * (int32_t)i / (int32_t)LOOP_FADE);
    }
    set_slots(L, n);
    L->len = n; L->pos = 0; L->pg = 0.0f; L->end_at = 0; L->stopping = 0; L->ph = 0;
    L->state = next;
    if (next == LOOP_STOP) ev(L, LOOP_EV_STOP);
    else ev(L, LOOP_EV_START);
    if (next == LOOP_DUB) layer_start(L);
}

static void stop_now(struct looper *L)
{
    L->state = LOOP_STOP; L->stopping = 0; ev(L, LOOP_EV_STOP);
}

/* nothing recording: the ring, the armed start; returns the sample a recording began at (n: none) */
static int idle_in(struct looper *L, const float *in, int n)
{
    if (!L->pre) return n;                                 /* (not set up) */
    for (int i = 0; i < n; i++) {
        if (L->state == LOOP_ARM && L->start_in && --L->start_in == 0) { rec_begin(L, 0, 1); return i; }
        L->pre[L->pre_w] = sat16(in[i]);
        L->pre_w = L->pre_w + 1 < LOOP_PRE ? L->pre_w + 1 : 0;
        if (L->pre_n < LOOP_PRE) L->pre_n++;
        if (L->state == LOOP_ARM && !L->start_in && L->thresh > 0.0f && abs_f(in[i]) >= L->thresh) {
            rec_begin(L, LOOP_LATE / 4u, 0);               /* (5 ms: the note's attack) */
            return i + 1;
        }
    }
    return n;
}

static void rec_in(struct looper *L, const float *in, int from, int n)
{
    float i0 = L->ig, ti = 1.0f, inv = 1.0f / (float)(n - from > 0 ? n - from : 1);
    L->ig = ti;
    uint32_t pos = L->pos;
    int16_t *b = L->mem;
    for (int i = from; i < n; i++) {
        if (pos >= L->cap) break;
        b[pos++] = sat16(in[i] * (i0 + (ti - i0) * (float)(i - from + 1) * inv));
        if (L->end_at && pos >= L->end_at) break;
    }
    L->pos = pos;
    if (L->end_at && pos >= L->end_at) rec_end(L, L->after_rec_dub ? LOOP_DUB : LOOP_PLAY);   /* (on the bar) */
    else if (pos >= L->cap) rec_end(L, L->after_rec_dub ? LOOP_DUB : LOOP_PLAY);   /* full: as if A was pressed */
}

void looper_process(struct looper *L, const float *in, float *out, int n)
{
    int st = L->state;
    if (st == LOOP_EMPTY || st == LOOP_ARM) {
        for (int i = 0; i < n; i++) out[i] = 0.0f;
        L->ig = L->pg = 0.0f;
        int at = idle_in(L, in, n);
        if (at < n && L->state == LOOP_REC) rec_in(L, in, at, n);
        return;
    }
    float ti = st == LOOP_REC || st == LOOP_DUB ? 1.0f : 0.0f;
    float tp = (st == LOOP_PLAY || st == LOOP_DUB) && !L->clearing ? 1.0f : 0.0f;
    float i0 = L->ig, p0 = L->pg, inv = 1.0f / (float)n;
    if (st == LOOP_STOP && p0 == 0.0f && i0 == 0.0f) {
        for (int i = 0; i < n; i++) out[i] = 0.0f;
        if (L->clearing) empty(L);                         /* (faded out: now empty) */
        return;
    }
    if (st == LOOP_REC) {
        for (int i = 0; i < n; i++) out[i] = 0.0f;
        rec_in(L, in, 0, n);
        return;
    }
    L->ig = ti; L->pg = tp;
    /* B with Stop: Fade out: the playback's own fade (to 0, then stopped) */
    float s0 = 1.0f, s1 = 1.0f;
    if (L->stopping == 1) {
        s0 = (float)L->fade_n / (float)LOOP_FADE_OUT;
        L->fade_n = L->fade_n > (uint32_t)n ? L->fade_n - (uint32_t)n : 0u;
        s1 = (float)L->fade_n / (float)LOOP_FADE_OUT;
    }
    uint32_t pos = L->pos, len = L->len;
    int layer = L->layer;
    if (layer == 0 || layer == 3) L->dir = L->rev ? -1 : 1;   /* (a layer's first lap keeps its direction) */
    else L->dir = L->ldir;
    int dir = L->dir, half = L->half, ph = L->ph, wrap = 0;
    float fb = layer == 3 ? L->fb : L->lfb;
    int16_t *c = looper_slot(L, L->cur), *o = looper_slot(L, nxt(L, L->cur));
    for (int i = 0; i < n; i++) {
        float f = (float)(i + 1) * inv, s = (float)c[pos] * (1.0f / 32767.0f), play = s;
        if (half && ph) { int w2 = 0; play = 0.5f * (s + (float)c[step(pos, dir, len, &w2)] * (1.0f / 32767.0f)); }
        out[i] = play * (p0 + (tp - p0) * f) * (s0 + (s1 - s0) * f);
        float x = in[i] * (i0 + (ti - i0) * f);
        int adv = 1;
        if (half) {                                        /* (an octave down: a loop sample a two input samples) */
            if (!ph) { L->hin = x; adv = 0; } else x = 0.5f * (x + L->hin);
            ph ^= 1;
        }
        if (!adv) continue;
        if (layer == 3) c[pos] = sat16(s * fb + x);        /* overdubbing, after the first lap: in place */
        else if (layer) {
            if (layer <= 2 && L->lap < L->bk_cap) L->bk[L->lap] = o[pos];   /* (kept: see looper.h; v59h: the
                                                              finishing lap too, which an A press can turn back into an
                                                              overdub that is then dropped) */
            o[pos] = sat16(s * fb + x);
            if (++L->lap >= len) {
                layer_done(L);
                layer = L->layer;
                c = looper_slot(L, L->cur); o = looper_slot(L, nxt(L, L->cur));
                fb = layer == 3 ? L->fb : L->lfb;
                if (layer == 0 || layer == 3) dir = L->dir = L->rev ? -1 : 1;
            }
        }
        pos = step(pos, dir, len, &wrap);
        if (wrap && L->stopping == 2) { wrap = 0; pos = 0; stop_now(L); }   /* Stop: End of loop (the next
                                                              block fades out: its first samples) */
    }
    L->pos = pos; L->ph = ph;
    if (L->stopping == 1 && L->fade_n == 0) { stop_now(L); L->pg = 0.0f; L->pos = 0; }
}

int looper_cmd(struct looper *L, int cmd)
{
    int st = L->state;
    if (L->clearing && cmd != LOOP_CLEAR) { empty(L); st = LOOP_EMPTY; }   /* (mid-fade) */
    switch (cmd) {
    case LOOP_A:
        if (st == LOOP_EMPTY) {
            if (L->start_in || L->thresh > 0.0f) { L->state = LOOP_ARM; return 0; }   /* build 140 */
            rec_begin(L, LOOP_LATE, 0);
            return 0;
        }
        if (st == LOOP_ARM) { rec_begin(L, L->start_in ? 0 : LOOP_LATE, 0); return 0; }   /* (pressed again: now) */
        if (st == LOOP_REC) {
            uint32_t bar = L->bar, pos = L->pos;
            if (bar && L->rec_bar && !L->end_at) {         /* build 140: on a bar (just past one: that one) */
                uint32_t r = pos % bar;
                if (pos >= bar && r < bar / 4u) L->pos = pos - r;
                else { L->end_at = pos + (bar - r); if (L->end_at <= L->cap) return 0; L->end_at = 0; }
            }
            rec_end(L, L->after_rec_dub ? LOOP_DUB : LOOP_PLAY);
            return 0;
        }
        if (st == LOOP_PLAY) {
            if (L->stopping) { L->stopping = 0; return 0; }   /* (stopping: it plays on) */
            /* the last layer still finishing its lap: overdub into it (one layer); undone meanwhile: a new one, which
             * rewrites a whole lap before it counts */
            if (L->layer == 2 && L->swap_at_end) L->layer = 1;
            else layer_start(L);
            L->state = LOOP_DUB;
            return 0;
        }
        if (st == LOOP_DUB) { dub_end(L); L->state = LOOP_PLAY; return 0; }
        if (st == LOOP_STOP) {
            if (L->layer != 2) { L->pos = 0; L->ph = 0; ev(L, LOOP_EV_START); }   /* (see looper_poll) */
            L->state = LOOP_PLAY; return 0;
        }
        return -1;
    case LOOP_B:
        if (st == LOOP_ARM) { empty(L); return 0; }
        if (st == LOOP_REC) { rec_end(L, LOOP_STOP); return 0; }
        if (st == LOOP_PLAY || st == LOOP_DUB) {
            if (st == LOOP_DUB) { dub_end(L); L->state = LOOP_PLAY; }
            if (L->stopping || L->stop_mode == LOOP_STOP_NOW) { stop_now(L); return 0; }   /* (again: now) */
            L->stopping = L->stop_mode == LOOP_STOP_FADE ? 1 : 2;
            L->fade_n = LOOP_FADE_OUT;
            return 0;
        }
        if (st == LOOP_STOP) {
            if (L->layer != 2) { L->pos = 0; L->ph = 0; ev(L, LOOP_EV_START); }
            L->state = LOOP_PLAY; return 0;
        }
        return -1;
    case LOOP_UNDO:
        if (st == LOOP_REC || st == LOOP_ARM) { empty(L); return 3; }
        if (L->layer == 1) {                               /* dropped: the next slot as it was, if bk holds it */
            int ok = L->lap <= L->bk_cap;
            L->restore_n = ok ? L->lap : 0;
            L->can_undo = ok ? L->prev_undo : kept(L); L->can_redo = ok ? L->prev_redo : 0;
            L->layer = 0;
            if (st == LOOP_DUB) L->state = LOOP_PLAY;
            return 3;
        }
        if (L->layer == 3) {
            L->cur = prv(L, L->cur); L->layer = 0; L->can_undo = kept(L); L->can_redo = 1; L->state = LOOP_PLAY;
            return 1;
        }
        if (L->layer == 2) { L->swap_at_end = !L->swap_at_end; return L->swap_at_end ? 2 : 1; }
        if (L->can_undo) { L->cur = prv(L, L->cur); L->can_undo--; L->can_redo++; return 1; }
        __attribute__((fallthrough));                      /* (nothing to undo: redo) */
    case LOOP_REDO:
        if (L->layer == 2 && !L->swap_at_end) { L->swap_at_end = 1; return 2; }
        if (L->layer || !L->can_redo) return -1;
        L->cur = nxt(L, L->cur); L->can_redo--; L->can_undo++;
        return 2;
    case LOOP_CLEAR:
        if (st == LOOP_EMPTY) return -1;
        if (st == LOOP_REC || st == LOOP_ARM) { empty(L); return 0; }
        if (L->layer == 1 || L->layer == 3) L->layer = 0;
        if (st != LOOP_STOP) ev(L, LOOP_EV_STOP);
        L->clearing = 1; L->stopping = 0; L->state = LOOP_STOP;
        return 0;
    }
    return -1;
}

int looper_idle(const struct looper *L) { return L->state == LOOP_STOP && L->pg == 0.0f && L->ig == 0.0f; }

int looper_poll(struct looper *L, uint32_t max)
{
    if (L->restore_n && L->layer == 0 && L->len) {         /* (the interrupt doesn't write the next slot now) */
        int16_t *o = looper_slot(L, nxt(L, L->cur));
        uint32_t p = L->p0, len = L->len;
        int w = 0;
        for (uint32_t i = 0; i < L->restore_n; i++) { o[p] = L->bk[i]; p = step(p, L->ldir, len, &w); }
        L->restore_n = 0;
    }
    if (L->layer != 2 || !looper_idle(L)) return 0;
    uint32_t len = L->len, pos = L->pos, k = len - L->lap;
    if (max && k > max) k = max;
    const int16_t *c = looper_slot(L, L->cur);
    int16_t *o = looper_slot(L, nxt(L, L->cur));
    float fb = L->lfb;
    int w = 0;
    for (uint32_t i = 0, b = L->lap; i < k; i++, b++) {
        if (b < L->bk_cap) L->bk[b] = o[pos];              /* (v59h: as looper_process) */
        o[pos] = fb == 1.0f ? c[pos] : sat16((float)c[pos] * (1.0f / 32767.0f) * fb);
        pos = step(pos, L->ldir, len, &w);
    }
    L->pos = pos; L->lap += k;
    if (L->lap >= len) { layer_done(L); return 0; }
    return 1;
}

int looper_peaks(const struct looper *L, uint8_t *peak, int bins, uint32_t *at, uint32_t max)
{
    uint32_t span, have;
    const int16_t *b;
    if (L->state == LOOP_REC) { span = L->cap; have = L->pos; b = L->mem; }
    else if (L->len && L->state != LOOP_EMPTY) { span = have = L->len; b = looper_slot(L, L->cur); }
    else { for (int i = 0; i < bins; i++) peak[i] = 0; *at = 0; return 1; }
    uint32_t a = *at;
    if (a >= have) a = 0;
    if (a == 0)                                            /* (a pass begins: the pieces not reached are empty) */
        for (int i = have ? (int)((uint64_t)(have - 1) * (uint32_t)bins / span) + 1 : 0; i < bins; i++) peak[i] = 0;
    uint32_t end = max && have - a > max ? a + max : have;
    if (a >= end) { *at = 0; return 1; }
    int bin = (int)((uint64_t)a * (uint32_t)bins / span);
    int m = a == 0 || (int)((uint64_t)(a - 1) * (uint32_t)bins / span) != bin ? 0 : peak[bin] << 7;
    for (uint32_t p = a; p < end; p++) {
        int bp = (int)((uint64_t)p * (uint32_t)bins / span);
        if (bp != bin) { peak[bin] = (uint8_t)(m >> 7); bin = bp; m = 0; }
        int v = b[p] < 0 ? -(int)b[p] : b[p];
        if (v > m) m = v;
    }
    peak[bin] = (uint8_t)((m > 32767 ? 32767 : m) >> 7);
    *at = end >= have ? 0 : end;
    return end >= have;
}
