/* Drum machine (v51): see drums.h. */
#include "drums.h"

#define FS 48000.0f
#define MIX 0.45f                   /* the voices together peak just under 1 at level 1 (Disco: 2.15 before) */

/* Patterns: one string a voice (kick, snare, closed hat, open hat, rim), `len` steps each (or NULL: silent).
 * X accent (1.0), x hit (0.7), o ghost (0.4), . rest. */
struct pattern {
    const char *name;
    uint8_t len, per_beat;
    float swing;                    /* the off-steps late by this much of a step (sixteenth feels only) */
    const char *v[DR_VOICES];
};
static const struct pattern pats[] = {
    {"Metronome", 16, 4, 0, {0, 0, 0, 0,
        "X...x...x...x..."}},
    {"Rock", 16, 4, 0, {
        "x.......x.x.....",
        "....X.......X...",
        "x.x.x.x.x.x.x.x.", 0, 0}},
    {"Rock 16ths", 16, 4, 0, {
        "x.....x.x.......",
        "....X.......X...",
        "xoxoxoxoxoxoxoxo", 0, 0}},
    {"Pop", 16, 4, 0, {
        "x.....x...x.....",
        "....X.......X...",
        "x.x.x.x.x.x.x.x.", 0, 0}},
    {"Half-time", 16, 4, 0, {
        "x.....x....x....",
        "........X.......",
        "x.x.x.x.x.x.x.x.", 0, 0}},
    {"Funk", 16, 4, 0.05f, {
        "x.x....x..x.....",
        "....X..o.o..X..o",
        "xoxoxoxoxoxoxoxo", 0, 0}},
    {"Disco", 16, 4, 0, {
        "x...x...x...x...",
        "....X.......X...",
        "x...x...x...x...",
        "..x...x...x...x.", 0}},
    {"Hip-hop", 16, 4, 0.12f, {
        "x......x.x....x.",
        "....X.......X...",
        "x.x.x.x.x.x.x.x.", 0, 0}},
    {"Metal", 16, 4, 0, {
        "xxxxxxxxxxxxxxxx",
        "....X.......X...",
        "x...x...x...x...", 0, 0}},
    {"Shuffle", 12, 3, 0, {
        "x.....x.....",
        "...X.....X..",
        "x.xx.xx.xx.x", 0, 0}},
    {"Blues 12/8", 12, 3, 0, {
        "x.....x.....",
        "...X.....X..",
        "XooxooXooxoo", 0, 0}},
    {"Waltz", 12, 4, 0, {
        "x...........",
        "....x...x...",
        "x.x.x.x.x.x.", 0, 0}},
    {"Country", 16, 4, 0, {
        "x.......x.......",
        "ooooXoooooooXooo",
        0, 0, 0}},
    {"Reggae", 16, 4, 0.08f, {
        "........X.......",
        0,
        "x.x.x.x.x.x.x.x.", 0,
        "........X......."}},
    {"Bossa nova", 32, 4, 0, {
        "x..xx..xx..xx..xx..xx..xx..xx..x",
        0,
        "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.", 0,
        "x..x..x...x..x....x..x...x..x..."}},
};
#define NPATS (int)(sizeof pats / sizeof pats[0])
_Static_assert(sizeof pats / sizeof pats[0] == DRUMS_PATTERNS, "drums.h: DRUMS_PATTERNS");

int drums_count(void) { return NPATS; }
const char *drums_name(int i) { return i >= 0 && i < NPATS ? pats[i].name : ""; }
int drums_steps(int i) { return i >= 0 && i < NPATS ? pats[i].len : 16; }
int drums_per_beat(int i) { return i >= 0 && i < NPATS ? pats[i].per_beat : 4; }
char drums_mark(int i, int voice, int step)
{
    if (i < 0 || i >= NPATS || voice < 0 || voice >= DR_VOICES || !pats[i].v[voice]) return '.';
    return pats[i].v[voice][step % pats[i].len];
}

/* The firmware has no libm: the constants, worked out (tools: exp(-1 / (tau * 48000)); an RBJ high-pass) */
void drums_init(struct drums *D)
{
    *D = (struct drums){0};
    D->pat = 1; D->bpm = 100.0f; D->level = 0.5f; D->rng = 0x9E3779B9u;
    D->k_pk = 0.999305797f;                 /* kick: pitch falls, tau 30 ms */
    D->k_ak = 0.999877458f;                 /*   level, 170 ms */
    D->k_ck = 0.986207117f;                 /*   click, 1.5 ms */
    D->s_tk = 0.99958342f;                  /* snare: tones, 50 ms */
    D->s_nk = 0.999810624f;                 /*   noise, 110 ms */
    D->h_ck = 0.999053479f;                 /* closed hat, 22 ms */
    D->h_ok = 0.999913198f;                 /* open hat, 240 ms */
    D->r_k  = 0.998265395f;                 /* rim, 12 ms */
    D->s_hpa = 0.864244752f;                /* the snare noise's high-pass: one pole at 1.2 kHz */
    D->hb0 = 0.537743058f; D->hb1 = -1.07548612f; D->hb2 = D->hb0;   /* hats: biquad high-pass, 7 kHz, Q 0.8 */
    D->ha1 = -0.813936054f; D->ha2 = 0.337036177f;
}

void drums_cmd(struct drums *D, int start) { D->cmd = start ? 1 : 2; }

static inline float absf(float x) { return x < 0.0f ? -x : x; }
static inline float sin01(float p)                         /* sin(2 pi p), p in [0, 1): a refined parabola (~0.1 %) */
{
    float x = p < 0.5f ? p : p - 1.0f;
    float y = 8.0f * x - 16.0f * x * absf(x);
    return y * (0.775f + 0.225f * absf(y));
}
static inline float noise(struct drums *D)
{
    uint32_t r = D->rng;
    r ^= r << 13; r ^= r >> 17; r ^= r << 5;
    D->rng = r;
    return (float)(int32_t)r * (1.0f / 2147483648.0f);
}

static void hit(struct drums *D, int v, float vel)
{
    switch (v) {
    case DR_KICK: D->k_ph = 0.0f; D->k_penv = 1.0f; D->k_amp = vel; D->k_click = vel; break;
    case DR_SNARE: D->s_tamp = vel * 0.55f; D->s_namp = vel; break;
    case DR_HAT: D->h_amp = vel * 0.55f; D->oh_amp = 0.0f; break;   /* (chokes the open one) */
    case DR_OHAT: D->oh_amp = vel * 0.5f; break;
    case DR_RIM: D->r_ph = 0.0f; D->r_amp = vel * 0.6f; break;
    }
}

static float step_len(const struct pattern *P, float bpm, uint32_t step)
{
    if (!(bpm >= 30.0f)) bpm = 30.0f;
    if (bpm > 300.0f) bpm = 300.0f;
    float base = FS * 60.0f / (bpm * (float)P->per_beat);
    if (P->per_beat == 4 && P->swing > 0.0f) base *= (step & 1u) ? 1.0f - P->swing : 1.0f + P->swing;
    return base;
}

static void step_start(struct drums *D)                    /* the step at D->step begins: its hits, its length */
{
    int pi = D->pat;
    if (pi < 0 || pi >= NPATS) pi = 0;
    const struct pattern *P = &pats[pi];
    uint32_t s = D->step % P->len;
    D->step = s;
    D->now = s;
    for (int v = 0; v < DR_VOICES; v++) {
        if (!P->v[v]) continue;
        char m = P->v[v][s];
        float vel = m == 'X' ? 1.0f : m == 'x' ? 0.7f : m == 'o' ? 0.4f : 0.0f;
        if (vel > 0.0f) {
            hit(D, v, vel);
            if (D->on_hit) D->on_hit(v, vel, D->steps);
        }
    }
    D->t += step_len(P, D->bpm, s);
}

static const struct pattern *pat_of(const struct drums *D)
{
    int pi = D->pat;
    return &pats[pi < 0 || pi >= NPATS ? 0 : pi];
}
uint32_t drums_bar_len(const struct drums *D)
{
    const struct pattern *P = pat_of(D);
    float s = 0.0f;
    for (uint32_t k = 0; k < (uint32_t)P->per_beat * 4u; k++) s += step_len(P, D->bpm, k);
    return (uint32_t)(s + 0.5f);
}
uint32_t drums_to_bar(const struct drums *D)
{
    if (!D->run) return 0;
    const struct pattern *P = pat_of(D);
    uint32_t spb = (uint32_t)P->per_beat * 4u;
    if (D->steps == 0) return 0;                           /* (none begun yet: the first, a bar, begins next) */
    uint32_t cur = (D->steps - 1u) % spb;
    float t = D->t;
    for (uint32_t j = 0; cur + 1u + j < spb; j++) t += step_len(P, D->bpm, D->step + j);   /* (steps start on t <= 0) */
    if (t <= 0.0f) return 0;
    uint32_t k = (uint32_t)t;
    return (float)k < t ? k + 1u : k;
}

void drums_process(struct drums *D, float *out, int n)
{
    int c = D->cmd;
    if (c) {
        D->cmd = 0;
        if (c == 1) { D->run = 1; D->step = 0; D->steps = 0; D->t = 0.0f; D->clock = 0; }
        else D->run = 0;
    }
    float g0 = D->g, g1 = D->level, dg = (g1 - g0) / (float)n;
    D->g = g1;
    if (!D->run && D->active < 1e-5f) {                    /* stopped and rung out: nothing to compute */
        for (int i = 0; i < n; i++) out[i] = 0.0f;
        return;
    }
    const float kf0 = 48.0f / FS, kf1 = (165.0f - 48.0f) / FS, sf1 = 185.0f / FS, sf2 = 330.0f / FS, rf = 1700.0f / FS;
    float act = 0.0f;
    for (int i = 0; i < n; i++) {
        if (D->run && D->t <= 0.0f) {                      /* the next step: its hits; then on to the one after */
            step_start(D);
            D->step++;
            D->steps++;
        }
        if (D->run) { D->t -= 1.0f; D->clock++; }
        float y = 0.0f;
        if (D->k_amp > 1e-5f) {                            /* kick */
            D->k_ph += kf0 + kf1 * D->k_penv;
            if (D->k_ph >= 1.0f) D->k_ph -= 1.0f;
            y += sin01(D->k_ph) * D->k_amp + noise(D) * D->k_click * 0.25f;
            D->k_penv *= D->k_pk; D->k_amp *= D->k_ak; D->k_click *= D->k_ck;
        }
        if (D->s_namp > 1e-5f || D->s_tamp > 1e-5f) {     /* snare */
            D->s_ph1 += sf1; if (D->s_ph1 >= 1.0f) D->s_ph1 -= 1.0f;
            D->s_ph2 += sf2; if (D->s_ph2 >= 1.0f) D->s_ph2 -= 1.0f;
            float x = noise(D), hp = D->s_hpa * (D->s_y + x - D->s_x1);
            D->s_x1 = x; D->s_y = hp;
            y += (sin01(D->s_ph1) + 0.6f * sin01(D->s_ph2)) * D->s_tamp + hp * D->s_namp * 0.8f;
            D->s_tamp *= D->s_tk; D->s_namp *= D->s_nk;
        }
        if (D->h_amp > 1e-5f || D->oh_amp > 1e-5f) {      /* hi-hats: one filtered noise, two envelopes */
            float x = noise(D);
            float h = D->hb0 * x + D->hb1 * D->h_x1 + D->hb2 * D->h_x2 - D->ha1 * D->h_y1 - D->ha2 * D->h_y2;
            D->h_x2 = D->h_x1; D->h_x1 = x; D->h_y2 = D->h_y1; D->h_y1 = h;
            y += h * (D->h_amp + D->oh_amp);
            D->h_amp *= D->h_ck; D->oh_amp *= D->h_ok;
        }
        if (D->r_amp > 1e-5f) {                            /* rim */
            D->r_ph += rf; if (D->r_ph >= 1.0f) D->r_ph -= 1.0f;
            y += (sin01(D->r_ph) + noise(D) * 0.3f) * D->r_amp;
            D->r_amp *= D->r_k;
        }
        out[i] = y * MIX * (g0 + dg * (float)(i + 1));
    }
    act = D->k_amp + D->s_tamp + D->s_namp + D->h_amp + D->oh_amp + D->r_amp;
    D->active = act;
}
