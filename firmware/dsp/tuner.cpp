/* Tuner (tuner.h): the pitch of the dry input.
 *
 * Capture, tuner_feed (audio interrupt, ~10 operations a sample): DC block (5 Hz) -> 4th-order Butterworth low-pass at
 * 2 kHz -> a 48 kHz ring; every 4th sample of it -> a 12 kHz ring.
 *
 * Analysis, tuner_estimate (main loop, ~10 ms of audio apart, on the latest 85 ms):
 *  1. Level: RMS of the window; below GATE_DB there is no pitch.
 *  2. Coarse period at 12 kHz: McLeod's normalised square difference function (NSDF) over 1024 samples for lags up to
 *     480 (25 Hz), its key maxima (the highest point of each positive lobe after the first zero crossing), the first
 *     one >= K_MPM x the highest (so a period twice too long, which is also "periodic", is not taken: no octave-down
 *     errors), parabolic interpolation. Its value is the clarity (1 = perfectly periodic).
 *  3. Fine period at 48 kHz, on the window low-passed again at ~1.3 x that pitch (two 2nd-order Butterworths, in
 *     double): the fundamental alone. Stiff strings (a bass's especially) have sharp upper partials; measured with
 *     them, the period comes out sharp by several cents and drifts as they die away. The NSDF is maximised around
 *     the period, then around multiples m of it (4, 16, 64, then the most that fit in 2048 samples), each time
 *     +-3 lags around m x the last estimate, parabolic interpolation: an error of a few hundredths of a sample over
 *     ~2000 samples, well under 0.1 cent. Sums in double.
 *
 * Tracking, tuner_poll: the note changes only past +-60 cents (two analyses in a row) or at once after a new attack;
 * the median of the last three estimates; the cents glide (a ~25 ms time constant; a jump of more than 8 cents is
 * taken at once); after the signal stops the reading is held for HOLD_S (dimmed by the screen), then cleared. */
#include "tuner.h"
#include "os_math.h"

#if defined(__arm__)
#define TUNER_MEM __attribute__((section(".tuner"), aligned(8)))   /* SDRAM, cached (app.ld, main.c perf_apply) */
#else
#define TUNER_MEM
#endif

namespace {

constexpr int R48 = 16384;                 /* 48 kHz ring: 340 ms */
constexpr int R12 = 2048;                  /* 12 kHz ring */
constexpr int W12 = 1024;                  /* coarse window: 85 ms */
constexpr int TAU_MIN = 9;                 /* 12 kHz lags: 1333 Hz .. */
constexpr int TAU_MAX = 480;               /* .. 25 Hz */
constexpr int N48 = 4096;                  /* fine window: 85 ms; */
constexpr int N48_LOW = 8192;              /* 170 ms below LOW_T (~47 Hz): 4096 would overlap under two periods */
constexpr int LOW_T = 1024;
constexpr int WARM = 2048;                 /* the fine low-pass settles over this before the window */
constexpr int OVERLAP = 2048;              /* the longest fine lag leaves at least this much overlap */
constexpr uint32_t HOP = 480;              /* analyse every 10 ms of audio */
constexpr float K_MPM = 0.9f;
constexpr float CLARITY_MIN = 0.80f;
constexpr float GATE_DB = -66.0f;
constexpr float HOLD_S = 1.5f;             /* a reading stays this long after the note */
constexpr float FORGET_S = 0.25f;          /* silence this long: the next note starts a fresh history */
constexpr float SWITCH = 0.60f;            /* semitones from the shown note before it changes */

TUNER_MEM float r48[R48];
TUNER_MEM float r12[R12];
TUNER_MEM float x12[W12];
TUNER_MEM float nsdf[TAU_MAX + 2];
TUNER_MEM float xf[N48_LOW + WARM];
TUNER_MEM double pe[N48_LOW + 1];          /* the fine window's running energy: pe[j] = sum of x[i]^2, i < j */
constexpr int NF = 2 * W12;                /* the coarse autocorrelation's FFT (zero-padded: no wrap-around) */
TUNER_MEM float fre[NF], fim[NF];
TUNER_MEM float tw_c[NF / 2], tw_s[NF / 2];   /* exp(-2 pi i k / NF) */
int tw_ok;

volatile uint32_t w48, w12, w_start;       /* samples written at 48 / 12 kHz; w48 when the last reset was applied */
volatile int reset_req = 1;

/* ---- capture (interrupt) ---- */
struct Bq {                                /* transposed direct form II, float */
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline float tick(float x) { float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
struct Bqd {                               /* the same in double: low cut-offs (30 Hz at 48 kHz) need it */
    double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline double tick(double x) { double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
template <class B> void lowpass(B &f, float fc, float q)      /* RBJ low-pass */
{
    float w = 2.0f * 3.14159265f * fc / (float)TUNER_FS, cw = osm::cos(w), alpha = osm::sin(w) / (2.0f * q);
    double a0 = 1.0 + alpha;
    f.b0 = (1.0 - cw) * 0.5 / a0; f.b1 = (1.0 - cw) / a0; f.b2 = f.b0;
    f.a1 = -2.0 * cw / a0; f.a2 = (1.0 - alpha) / a0;
    f.z1 = f.z2 = 0;
}
Bq lp1, lp2;
float dc_x1, dc_y1;
constexpr float DC_R = 0.99935f;           /* 1 - 2 pi 5 Hz / 48 kHz */

/* ---- tracking (main loop) ---- */
struct Track {
    int cur = -1;                          /* the note shown (MIDI), -1 none */
    int live = 0;
    float c_s = 0;                         /* smoothed cents (from cur) */
    float hist[3] = {0, 0, 0};             /* the last estimates, in semitones (MIDI, fractional) */
    int nh = 0;
    int away = 0;                          /* analyses in a row far from cur */
    uint32_t quiet = 0;                    /* samples since the last estimate */
    float db = -120;
    uint32_t last_w = 0;
} tr;

float median3(float a, float b, float c)
{
    if (a > b) { float t = a; a = b; b = t; }
    if (b > c) b = c;
    return a > b ? a : b;
}

/* the NSDF at 48 kHz lag L over the fine window (sums in double; the energy from pe[]). Four sums: the M7's double
 * adds then don't wait on each other. */
int nwin = N48;                            /* the fine window in use (N48 or N48_LOW) */
double nsdf48(const float *x, int L)
{
    const int n = nwin - L;
    const float *b = x + L;
    double r0 = 0, r1 = 0, r2 = 0, r3 = 0;
    int j = 0;
    for (; j + 4 <= n; j += 4) {
        r0 += (double)(x[j] * b[j]); r1 += (double)(x[j + 1] * b[j + 1]);
        r2 += (double)(x[j + 2] * b[j + 2]); r3 += (double)(x[j + 3] * b[j + 3]);
    }
    for (; j < n; j++) r0 += (double)(x[j] * b[j]);
    double m = pe[n] + (pe[nwin] - pe[L]);
    return m > 0 ? 2.0 * ((r0 + r1) + (r2 + r3)) / m : 0.0;
}

/* The NSDF's maximum near lag `at` (+-rad, moving on if the edge is still rising), refined by a parabola.
 * Returns the lag (0: none in range) and its value in *val. A wide search (rad > 3) first steps through the range
 * rad / 4 lags at a time: around its peak the NSDF of the low-passed fundamental is a smooth lobe ~a period wide,
 * so a parabola through the best step and its neighbours lands within a lag or so; then +-1 from there. */
double fine_peak(const float *x, double at, int rad, double *val)
{
    int lmax = nwin - OVERLAP;
    if (rad > 3) {
        const int s = rad / 4, K = (rad + s - 1) / s, c = (int)(at + 0.5);
        double g[64];
        int k0 = -K, k1 = K;
        while (k0 <= k1 && c + k0 * s < 2) k0++;
        while (k1 >= k0 && c + k1 * s > lmax - 1) k1--;
        if (k0 > k1) return 0;
        int kb = k0;
        for (int k = k0; k <= k1; k++) { g[k + 32] = nsdf48(x, c + k * s); if (g[k + 32] > g[kb + 32]) kb = k; }
        while (kb == k0 && k0 > -31 && c + (k0 - 1) * s >= 2) {          /* still rising at an edge: go on */
            k0--; g[k0 + 32] = nsdf48(x, c + k0 * s);
            if (g[k0 + 32] > g[kb + 32]) kb = k0; else break;
        }
        while (kb == k1 && k1 < 31 && c + (k1 + 1) * s <= lmax - 1) {
            k1++; g[k1 + 32] = nsdf48(x, c + k1 * s);
            if (g[k1 + 32] > g[kb + 32]) kb = k1; else break;
        }
        double d = 0;
        if (kb > k0 && kb < k1) {
            double a = g[kb + 31], b = g[kb + 32], cc = g[kb + 33], den = a - 2.0 * b + cc;
            d = den < 0 ? 0.5 * (a - cc) / den : 0.0;
            d = d > 0.5 ? 0.5 : d < -0.5 ? -0.5 : d;
        }
        at = (double)(c + kb * s) + d * (double)s;
        rad = 1;
    }
    int lo = (int)(at + 0.5) - rad, hi = (int)(at + 0.5) + rad;
    if (lo < 2) lo = 2;
    if (hi > lmax - 1) hi = lmax - 1;
    if (lo > hi) return 0;
    int best = lo;
    double bv = -2, v[2 * 64 + 3];
    for (int L = lo; L <= hi; L++) { v[L - lo] = nsdf48(x, L); if (v[L - lo] > bv) { bv = v[L - lo]; best = L; } }
    double a, c;
    for (int k = 0; best == lo && k < 8 * rad && best > 2; k++) {   /* the peak lies lower */
        a = nsdf48(x, best - 1);
        if (a <= bv) break;
        best--; bv = a;
    }
    for (int k = 0; best == hi && k < 8 * rad && best < lmax - 1; k++) {
        c = nsdf48(x, best + 1);
        if (c <= bv) break;
        best++; bv = c;
    }
    a = best - 1 >= lo && best - 1 <= hi ? v[best - 1 - lo] : nsdf48(x, best - 1);
    c = best + 1 >= lo && best + 1 <= hi ? v[best + 1 - lo] : nsdf48(x, best + 1);
    double den = a - 2.0 * bv + c, d = den < 0 ? 0.5 * (a - c) / den : 0.0;
    if (d > 0.5) d = 0.5;
    if (d < -0.5) d = -0.5;
    *val = bv - 0.25 * (a - c) * d;
    return best + d;
}

/* in-place radix-2 FFT of NF points (forward) */
void fft(float *re, float *im)
{
    if (!tw_ok) {                          /* the twiddles: a rotation in double from a series for the first step */
        double x = 2.0 * 3.14159265358979324 / NF, x2 = x * x;
        double c1 = 1.0 - x2 / 2.0 * (1.0 - x2 / 12.0 * (1.0 - x2 / 30.0)), s1 = x * (1.0 - x2 / 6.0 * (1.0 - x2 / 20.0 * (1.0 - x2 / 42.0)));
        double c = 1.0, sn = 0.0;
        for (int k = 0; k < NF / 2; k++) {
            tw_c[k] = (float)c; tw_s[k] = (float)-sn;
            double t = c * c1 - sn * s1;
            sn = sn * c1 + c * s1; c = t;
        }
        tw_ok = 1;
    }
    for (int i = 1, j = 0; i < NF; i++) {
        int bit = NF >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= NF; len <<= 1) {
        const int half = len >> 1, step = NF / len;
        for (int i = 0; i < NF; i += len)
            for (int k = 0; k < half; k++) {
                const float wr = tw_c[k * step], wi = tw_s[k * step];
                const int a = i + k, b = a + half;
                const float xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr; im[b] = im[a] - xi;
                re[a] += xr; im[a] += xi;
            }
    }
}

/* one analysis of the latest audio; false until enough has arrived */
float short_db;                            /* the newest 10 ms's level (attacks) */
float lev[4] = {999, 999, 999, 999};       /* the last analyses' short_db (999: not known yet) */
int attacked;                              /* the last analysis found an attack */
int attack_seen;
uint32_t attack_w;                         /* w48 at the last attack: until the windows have passed it, they start
                                              ATTACK_SKIP after it (the attack and the fine low-pass's ringing on it
                                              would pull the pitch for ~100 ms) */
constexpr uint32_t ATTACK_SKIP = 1200;     /* 25 ms */
#define STAGE inline __attribute__((always_inline))   /* (the stages of analyse(): one body, as before they were split) */

/* 1. The coarse window (x12) and its level; a new attack. Returns the samples since the last attack that may be used
 *    (all, if none was seen). */
STAGE uint32_t level_and_attack(uint32_t w, uint32_t v, float *level_db)
{
    double ss = 0;
    for (int i = 0; i < W12; i++) { float s = r12[(v - W12 + (uint32_t)i) & (R12 - 1)]; x12[i] = s; ss += (double)(s * s); }
    float ms = (float)(ss / W12);
    *level_db = ms > 1e-12f ? 3.01029996f * osm::log2(ms) : -120.0f;
    float s10 = 0;
    for (int i = W12 - 120; i < W12; i++) s10 += x12[i] * x12[i];
    s10 *= 1.0f / 120.0f;
    short_db = s10 > 1e-12f ? 3.01029996f * osm::log2(s10) : -120.0f;
    /* a new attack: the newest 10 ms are 8 dB above the loudest 10 ms of the ~40 ms before (that spans a whole
     * period of the lowest notes, whose 10 ms level swings within a period) */
    float hi = lev[0];
    for (int i = 1; i < 4; i++) hi = lev[i] > hi ? lev[i] : hi;
    attacked = short_db > hi + 8.0f && short_db > GATE_DB + 6.0f;
    if (attacked) { attack_w = w - 480u; attack_seen = 1; }
    for (int i = 0; i < 3; i++) lev[i] = lev[i + 1];
    lev[3] = short_db;
    uint32_t post = attack_seen ? w - attack_w : 0xFFFFFFFFu;
    return post > ATTACK_SKIP ? post - ATTACK_SKIP : 0;
}

/* 2. The coarse period at 12 kHz (in samples): NSDF over the newest W samples of x12 (all of it, or since the
 *    attack): n(t) = 2 r(t) / m(t), r(t) = sum x[j] x[j+t], m(t) = sum x[j]^2 + x[j+t]^2 (j < W - t); lags up to
 *    W / 2. Returns -1 to wait (just after an attack), 0 for no pitch; *clar: the clarity found (0: none). */
STAGE float coarse_period(uint32_t use, float *clar)
{
    *clar = 0;
    int W = use / 4 < (uint32_t)W12 ? (int)(use / 4) : W12, tmax = W / 2 < TAU_MAX ? W / 2 : TAU_MAX;
    if (tmax < TAU_MIN + 2) return -1.0f;
    const float *y = x12 + (W12 - W);
    /* r(t) for every lag at once: the inverse FFT of the power spectrum (which is real and even: a forward FFT
     * gives NF r(t)); W <= NF / 2, so no lag wraps around */
    for (int j = 0; j < NF; j++) { fre[j] = j < W ? y[j] : 0.0f; fim[j] = 0.0f; }
    fft(fre, fim);
    for (int j = 0; j < NF; j++) { fre[j] = fre[j] * fre[j] + fim[j] * fim[j]; fim[j] = 0.0f; }
    fft(fre, fim);
    double m = 0;
    for (int j = 0; j < W; j++) m += (double)(y[j] * y[j]);
    m *= 2.0;
    for (int t = 0; t <= tmax + 1; t++) {
        if (t) m -= (double)(y[t - 1] * y[t - 1]) + (double)(y[W - t] * y[W - t]);
        nsdf[t] = m > 0 ? (float)(2.0 * (double)fre[t] / ((double)NF * m)) : 0.0f;
    }
    /* key maxima: each positive lobe's highest point, after the first zero crossing */
    int key[48], nk = 0, in = 0, best = 0;
    float kv[48], bv = 0, top = 0;
    int t = 1;
    while (t <= tmax && nsdf[t] > 0.0f) t++;
    for (; t <= tmax && nk < 48; t++) {
        if (nsdf[t] > 0.0f) {
            if (!in) { in = 1; best = t; bv = nsdf[t]; }
            else if (nsdf[t] > bv) { bv = nsdf[t]; best = t; }
        } else if (in) {
            in = 0;
            if (best >= TAU_MIN) { key[nk] = best; kv[nk++] = bv; if (bv > top) top = bv; }
        }
    }
    if (in && best < tmax && best >= TAU_MIN && nk < 48) { key[nk] = best; kv[nk++] = bv; if (bv > top) top = bv; }
    int k = -1;
    for (int i = 0; i < nk && k < 0; i++) if (kv[i] >= K_MPM * top) k = key[i];
    if (k < 0) return 0;
    float a = nsdf[k - 1], b = nsdf[k], c = nsdf[k + 1], den = a - 2.0f * b + c;
    float d = den < 0.0f ? 0.5f * (a - c) / den : 0.0f;
    d = d > 0.5f ? 0.5f : d < -0.5f ? -0.5f : d;
    float tau = (float)k + d;
    *clar = b - 0.25f * (a - c) * d;
    if (*clar < CLARITY_MIN) return 0;
    float f0 = 12000.0f / tau;
    return f0 < TUNER_LO_HZ || f0 > TUNER_HI_HZ ? 0 : tau;
}

/* 3. The fine period at 48 kHz (in samples) on the fundamental: the latest nwin samples, low-passed after a warm-up,
 *    around 4 x tau (the coarse period). Returns -1 to wait (too little audio since the attack), 0 for none. */
STAGE double fine_period(uint32_t w, uint32_t use, float tau)
{
    nwin = 4.0f * tau > (float)LOW_T && w - w_start >= (uint32_t)(N48_LOW + WARM) && use >= (uint32_t)N48_LOW
           ? N48_LOW : N48;
    if ((uint32_t)nwin > use) {                            /* since the attack only: at least 2.5 periods */
        if ((float)use < 10.0f * tau) return -1;
        nwin = (int)use;
    }
    const int lmax = nwin - (nwin / 2 < OVERLAP ? nwin / 2 : OVERLAP);
    Bqd f1, f2;
    float f0 = 12000.0f / tau, fc = 1.3f * f0;
    fc = fc < 30.0f ? 30.0f : fc > 2000.0f ? 2000.0f : fc;
    lowpass(f1, fc, 0.70710678f);
    lowpass(f2, fc, 0.70710678f);
    for (int i = 0; i < nwin + WARM; i++)
        xf[i] = (float)f2.tick(f1.tick((double)r48[(w - (uint32_t)(nwin + WARM) + (uint32_t)i) & (R48 - 1)]));
    const float *x = xf + WARM;
    pe[0] = 0;
    for (int j = 0; j < nwin; j++) pe[j + 1] = pe[j] + (double)(x[j] * x[j]);
    double val = 0, T = fine_peak(x, 4.0 * (double)tau, 3 + (int)(0.02f * 4.0f * tau), &val);
    if (T <= 0) return 0;
    int mlast = 1;
    static const int mult[3] = {4, 16, 64};
    for (int i = 0; i < 3 && mult[i] * T <= lmax - 4; i++) {
        double L = fine_peak(x, mult[i] * T, 1, &val);
        if (L <= 0) break;
        T = L / mult[i]; mlast = mult[i];
    }
    int mm = (int)((lmax - 4) / T);
    if (mm > mlast) { double L = fine_peak(x, mm * T, 1, &val); if (L > 0) T = L / mm; }
    return T;
}

/* one analysis of the latest audio; false until enough has arrived. *hz: -1 waiting after an attack, 0 no pitch */
bool analyse(float *hz, float *clarity, float *level_db)
{
    uint32_t w = w48, v = w12;
    *hz = 0; *clarity = 0; *level_db = -120;
    short_db = -120.0f;
    attacked = 0;
    if (w - w_start < (uint32_t)(N48 + WARM)) return false;
    uint32_t use = level_and_attack(w, v, level_db);
    if (*level_db < GATE_DB) return true;
    float clar, tau = coarse_period(use, &clar);
    if (tau < 0) { *hz = -1.0f; return true; }
    if (tau == 0) { if (clar < CLARITY_MIN) *clarity = clar; return true; }
    double T = fine_period(w, use, tau);
    if (T < 0) *hz = -1.0f;
    else if (T > 0) { *hz = (float)(TUNER_FS / T); *clarity = clar; }
    return true;
}

} // namespace

extern "C" void tuner_reset(void)
{
    tr = Track();
    for (float &l : lev) l = 999.0f;
    attack_w = 0; attack_seen = 0;
    reset_req = 1;                                         /* the interrupt clears the capture at its next feed */
}

extern "C" void tuner_feed(const float *x, int n)
{
    if (reset_req) {
        lowpass(lp1, 2000.0f, 0.54119610f);                /* 4th-order Butterworth: Q 0.541, 1.307 */
        lowpass(lp2, 2000.0f, 1.30656296f);
        dc_x1 = dc_y1 = 0;
        w_start = w48;
        reset_req = 0;
    }
    uint32_t w = w48, v = w12;
    for (int i = 0; i < n; i++) {
        float s = x[i], dcy = s - dc_x1 + DC_R * dc_y1;
        dc_x1 = s; dc_y1 = dcy;
        float y = lp2.tick(lp1.tick(dcy));
        r48[w & (R48 - 1)] = y;
        if ((++w & 3u) == 0) r12[v++ & (R12 - 1)] = y;
    }
    w12 = v;                                               /* after the samples */
    w48 = w;
}

extern "C" int tuner_estimate(float *hz, float *clarity, float *level_db)
{
    return analyse(hz, clarity, level_db) ? 1 : 0;
}

extern "C" int tuner_poll(float a4, struct tuner_reading *r)
{
    uint32_t w = w48;
    if (w - w_start < (uint32_t)(N48 + WARM)) {            /* starting: nothing to show yet */
        r->valid = r->live = 0; r->level_db = -120;
        tr.last_w = w;
        return 0;
    }
    uint32_t hop = w - tr.last_w;
    if (hop < HOP) return 0;
    if (hop > (uint32_t)TUNER_FS) hop = TUNER_FS;
    tr.last_w = w;
    float hz, clar, db;
    analyse(&hz, &clar, &db);
    tr.db = db;
    if (attacked) tr.nh = 0;                               /* a new attack: a fresh history */
    if (a4 < 400.0f || a4 > 480.0f) a4 = 440.0f;
    if (hz < 0.0f) { /* waiting for enough audio after an attack: the reading stays as it is */ }
    else if (hz > 0.0f) {
        float nn = 69.0f + 12.0f * osm::log2(hz / a4);
        if (tr.nh < 3) tr.hist[tr.nh++] = nn;
        else { tr.hist[0] = tr.hist[1]; tr.hist[1] = tr.hist[2]; tr.hist[2] = nn; }
        float med = tr.nh == 3 ? median3(tr.hist[0], tr.hist[1], tr.hist[2]) : nn;
        int near = (int)(med + 0.5f);
        float d = med - (float)tr.cur;
        if (tr.cur < 0 || tr.nh == 1) {                    /* nothing shown, or a fresh note: take it now */
            tr.cur = near; tr.c_s = (med - (float)near) * 100.0f; tr.away = 0;
        } else if (d > SWITCH || d < -SWITCH) {
            if (++tr.away >= 2) { tr.cur = near; tr.c_s = (med - (float)near) * 100.0f; tr.away = 0; }
        } else {
            tr.away = 0;
            float c = d * 100.0f, dc = c - tr.c_s;
            if (dc > 8.0f || dc < -8.0f) tr.c_s = c;       /* a real change: no lag */
            else tr.c_s += (1.0f - osm::exp2(-(float)hop / (0.025f * (float)TUNER_FS) * 1.44269504f)) * dc;   /* 25 ms */
        }
        tr.quiet = 0;
        tr.live = 1;
    } else {
        tr.quiet += hop;
        if (tr.quiet >= (uint32_t)(0.03f * TUNER_FS)) tr.live = 0;
        if (tr.quiet >= (uint32_t)(FORGET_S * TUNER_FS)) tr.nh = 0;
        if (tr.quiet >= (uint32_t)(HOLD_S * TUNER_FS)) tr.cur = -1;
    }
    r->valid = tr.cur >= 0;
    r->live = (uint8_t)(r->valid && tr.live);
    r->note = (int16_t)(tr.cur < 0 ? 0 : tr.cur);
    r->cents = tr.c_s;
    r->hz = tr.cur < 0 ? 0.0f : a4 * osm::exp2(((float)(tr.cur - 69) + tr.c_s * 0.01f) * (1.0f / 12.0f));   /* (as shown) */
    r->level_db = db;
    return 1;
}

extern "C" const char *tuner_note_name(int note)
{
    static const char *const nm[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return nm[((note % 12) + 12) % 12];
}

extern "C" int tuner_note_octave(int note) { return (note < 0 ? note - 11 : note) / 12 - 1; }
