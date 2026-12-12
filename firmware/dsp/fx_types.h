/* Mod, Delay and Reverb types (v34), written for this project (public-domain designs, no library code):
 *
 * Mod      0 Chorus (the v13 chorus), 1 Vibrato, 2 Flanger, 3 Phaser (6 stages), 4 Uni-Vibe (4 staggered stages,
 *          skewed "photocell" sweep), 5 Tremolo (sine..square), 6 Rotary (horn + drum, crossover 800 Hz, speeds
 *          ramp like a real rotor), 7 Envelope filter (TPT state-variable filter swept by the playing level),
 *          8 Detune (two delay-line pitch shifters, up and down by a few cents)
 * Delay    0 Digital (the v5 delay), 1 Analog (darkening, saturating repeats), 2 Tape (wow, flutter, age),
 *          3 Mod (chorused repeats), 4 Reverse (two crossfaded backwards read heads); up to 2 s, the line in SDRAM
 * Reverb   0 Room (the v13 Freeverb), 1 Hall (8-line feedback delay network, Hadamard mixing, two modulated
 *          lines), 2 Plate (Dattorro 1997, scaled to 48 kHz), 3 Spring (dispersive chirp allpasses into two
 *          feedback loops), 4 Shimmer (the plate with an octave-up pitch shifter in its tank)
 *
 * Stereo (build 77; xr: the right side, nullptr: a mono block, exactly as before): Chorus (the right side's taps on
 * an LFO a quarter turn on), Rotary (the right mic: the horn and drum's far side), Tremolo (both sides alike); every
 * delay (in from the two sides' mix, the repeats to both; Mod's right repeats on the opposite swing); every reverb (in
 * from the mix, its own right output). The left side is always what the mono block makes.
 *
 * Each block's knobs arrive per type in natural units (kn[]), smoothed here per block. A type change fades the
 * effect out (10 ms), switches (states cleared; a delay keeps its line, a reverb starts empty), and fades back in.
 * Off: Mod fades to dry; Delay and Reverb stop being fed and ring out. All float, no allocation, no libm.
 *
 * Each of Mod, Delay and Rev is a template on ONLY: -1 (Mod, Delay, Rev) runs any type; a type number builds just
 * that type's code (dsp/fx_engine.h: one effect type, the engine a module carries). */
#pragma once
#include <stdint.h>
#include "os_math.h"
#include "os_fx.h"

namespace fxt {

constexpr float TWO_PI = 6.28318531f, PI_ = 3.14159265f;
inline float clampf(float v, float lo, float hi) { return !(v >= lo) ? lo : v > hi ? hi : v; }
inline float frac(float x) { return x - (float)(int)x; }                 /* x >= 0 */
inline float sat(float x)                                                /* tanh-like, |y| < 1 */
{
    x = x > 3.0f ? 3.0f : x < -3.0f ? -3.0f : x;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
inline float tanf_(float x) { return osm::sin(x) / osm::cos(x); }
inline float onepole(float fc, float fs) { float w = TWO_PI * fc / fs; return w / (1.0f + w); }   /* lp coefficient */

template <bool B> struct Flag { static constexpr bool value = B; };

/* a ring of 2^b floats: push the newest; read d >= 1 samples back (fractional: linear) */
struct Ring {
    float *b = nullptr;
    uint32_t mask = 0, w = 0;
    void init(float *m, uint32_t n_pow2) { b = m; mask = n_pow2 - 1; w = 0; clear(); }
    void clear() { for (uint32_t i = 0; i <= mask; i++) b[i] = 0.0f; }
    inline void push(float x) { b[w] = x; w = (w + 1) & mask; }
    inline float at(uint32_t d) const { return b[(w - d) & mask]; }
    inline float read(float d) const
    {
        uint32_t i = (uint32_t)d;
        float f = d - (float)i, a = b[(w - i) & mask], c = b[(w - i - 1) & mask];
        return a + (c - a) * f;
    }
};

/* a fixed delay of n samples (any n), with taps; carved from an arena that is already zero (Rev clears it) */
struct DL {
    float *b = nullptr;
    int n = 1, i = 0;
    void init(float *&mem, int len) { b = mem; mem += len; n = len; i = 0; }
    inline float out() const { return b[i]; }                       /* the sample written n samples ago */
    inline void in(float x) { b[i] = x; if (++i >= n) i = 0; }
    inline float tap(int k) const { int j = i - k; if (j < 0) j += n; return b[j]; }   /* written k samples ago */
    inline float tapf(float k) const
    {
        int ki = (int)k;
        float f = k - (float)ki;
        return tap(ki) + (tap(ki + 1) - tap(ki)) * f;
    }
};
/* Schroeder allpass on a DL (g: feedback gain) */
inline float ap(DL &d, float x, float g)
{
    float z = d.out(), v = x + g * z;
    d.in(v);
    return z - g * v;
}

/* a sine LFO evaluated at block edges, linear inside the block */
struct Lfo {
    float ph = 0, a = 0, d = 0;
    void block(float hz, int n, float fs)
    {
        float s0 = osm::sin(TWO_PI * ph);
        ph += hz * (float)n / fs;
        if (ph >= 1.0f) ph -= (float)(int)ph;
        a = s0;
        d = (osm::sin(TWO_PI * ph) - s0) / (float)n;
    }
    inline float at(int i) const { return a + d * (float)(i + 1); }
};

/* first-order allpass (phaser / vibe): y = a x + z; z = x - a y */
struct AP1 {
    float z = 0;
    inline float tick(float x, float a) { float y = a * x + z; z = x - a * y; return y; }
};
inline float ap1_coef(float fc, float fs) { float t = tanf_(PI_ * clampf(fc, 20.0f, 0.45f * fs) / fs); return (t - 1.0f) / (t + 1.0f); }

/* ====================================== Mod ====================================== */
enum { MOD_CHORUS, MOD_VIBRATO, MOD_FLANGER, MOD_PHASER, MOD_VIBE, MOD_TREMOLO, MOD_ROTARY, MOD_ENV, MOD_DETUNE, MOD_TYPES };
constexpr int MOD_K = 5;

template <int ONLY = -1> struct ModT {
    static constexpr uint32_t LEN = 2048;                    /* 42 ms */
    Ring r;
    float fs = 48000.0f, amt = 0.0f, kk[MOD_K] = {0};
    int type = -1;
    bool stale = false;                                     /* it was dry: clear before running again */
    int warm = 0;                                           /* blocks to run silently after a reset (fills its line) */
    Lfo l1, l2, l3;
    osfx::HighPass hp;
    AP1 st[6];
    float last = 0, a_prev[6] = {0}, cell = 0;              /* phaser feedback, stage coefficients, vibe photocell */
    float horn_hz = 0.8f, drum_hz = 0.67f, xo = 0;          /* rotary */
    float env = 0, ic1 = 0, ic2 = 0;                        /* envelope filter */
    float pu = 0, pd = 0;                                   /* detune phases */
    float y[64], yr[64];                                    /* (yr: the right side, stereo types) */
    osfx::HighPass hp2;                                     /* chorus: the right side's */

    void init(float *mem, float f) { fs = f; r.init(mem, LEN); type = -1; amt = 0.0f; }
    __attribute__((cold)) void reset(int t, const float *kn)
    {
        type = t;
        r.clear();
        for (int i = 0; i < MOD_K; i++) kk[i] = kn[i];
        l1 = Lfo(); l2 = Lfo(); l3 = Lfo(); l2.ph = 0.25f;
        hp.init(120.0f, fs);
        hp2.init(120.0f, fs);
        for (auto &s : st) s = AP1();
        last = 0; cell = 0; xo = 0; env = 0; ic1 = ic2 = 0; pu = pd = 0;
        horn_hz = kn[0] > 0.5f ? 6.7f : 0.8f; drum_hz = kn[0] > 0.5f ? 5.8f : 0.67f;
        for (float &a : a_prev) a = 0;
        warm = (int)(0.025f * fs / 32.0f) + 1;              /* 25 ms: longer than any of its delays (detune: 21 ms) */
    }
    void run(const float *x, int n);
    void run2(const float *x, const float *xr, int n);     /* stereo: y and yr */
    static constexpr bool stereo(int t) { return t == MOD_CHORUS || t == MOD_ROTARY || t == MOD_TREMOLO; }
    /* xr: the right side (a stereo type, stereo block), in place like x; nullptr: mono */
    void process(float *x, int n, bool on, int t, const float *kn, float k, float *xr = nullptr)
    {
        if (t < 0 || t >= MOD_TYPES) t = MOD_CHORUS;
        if (type < 0) reset(t, kn);
        float target = on && t == type ? 1.0f : 0.0f, step = (float)n / (0.010f * fs);
        if (amt == 0.0f && target == 0.0f && warm == 0) {   /* dry: nothing to run; switch type here */
            if (t != type) reset(t, kn);
            stale = true;
            return;
        }
        if (stale) { reset(type, kn); stale = false; }
        if (warm > 0) { warm--; target = 0.0f; }            /* filling: stay dry */
        float a0 = amt, a1 = amt < target ? (amt + step > target ? target : amt + step) : (amt - step < target ? target : amt - step);
        if (t == type) for (int i = 0; i < MOD_K; i++) kk[i] += (kn[i] - kk[i]) * k;   /* (fading out: its own knobs, frozen) */
        if (n > 64) n = 64;
        if (xr) run2(x, xr, n);
        else run(x, n);
        if (a0 == 0.0f && a1 == 0.0f) { if (t != type) reset(t, kn); return; }
        float inv = 1.0f / (float)n;
        for (int i = 0; i < n; i++) x[i] += (y[i] - x[i]) * (a0 + (a1 - a0) * (float)(i + 1) * inv);
        if (xr) for (int i = 0; i < n; i++) xr[i] += (yr[i] - xr[i]) * (a0 + (a1 - a0) * (float)(i + 1) * inv);
        amt = a1;
        if (amt == 0.0f && t != type) reset(t, kn);
    }
};

using Mod = ModT<>;

template <int ONLY> inline void ModT<ONLY>::run(const float *x, int n)
{
    switch (ONLY >= 0 ? ONLY : type) {
    case MOD_CHORUS: {                                       /* rate, depth, mix: the v13 chorus */
        l1.block(clampf(kk[0], 0.05f, 10.0f), n, fs);
        float base = 0.008f * fs, range = 0.004f * fs * clampf(kk[1], 0.0f, 1.0f), mix = clampf(kk[2], 0.0f, 1.0f);
        for (int i = 0; i < n; i++) {
            r.push(x[i]);
            float s = l1.at(i), wet = hp.tick(0.5f * (r.read(base + range * s) + r.read(base - range * s)));
            y[i] = x[i] + wet * mix;
        }
        break;
    }
    case MOD_VIBRATO: {                                      /* rate, depth: pitch only */
        l1.block(clampf(kk[0], 0.05f, 12.0f), n, fs);
        float base = 0.005f * fs, range = 0.003f * fs * clampf(kk[1], 0.0f, 1.0f);
        for (int i = 0; i < n; i++) { r.push(x[i]); y[i] = r.read(base + range * l1.at(i)); }
        break;
    }
    case MOD_FLANGER: {                                      /* rate, depth, feedback, mix */
        l1.block(clampf(kk[0], 0.02f, 5.0f), n, fs);
        float lo = 0.0003f * fs, span = (0.0003f + 0.0055f * clampf(kk[1], 0.0f, 1.0f)) * fs;
        float fb = clampf(kk[2], 0.0f, 0.95f), mix = clampf(kk[3], 0.0f, 1.0f), g = 1.0f / (1.0f + 0.5f * mix);
        for (int i = 0; i < n; i++) {
            float d = r.read(lo + span * (0.5f + 0.5f * l1.at(i)));
            r.push(x[i] + fb * d);
            y[i] = (x[i] + mix * d) * g;
        }
        break;
    }
    case MOD_PHASER: {                                       /* rate, depth, feedback, mix: 6 stages, 150 Hz.. */
        float d0 = 0.5f + 0.5f * osm::sin(TWO_PI * l1.ph);
        l1.block(clampf(kk[0], 0.02f, 8.0f), n, fs);
        float d1 = 0.5f + 0.5f * osm::sin(TWO_PI * l1.ph), oct = 4.5f * clampf(kk[1], 0.0f, 1.0f);
        float c0 = ap1_coef(150.0f * osm::exp2(oct * d0), fs), c1 = ap1_coef(150.0f * osm::exp2(oct * d1), fs);
        float fb = clampf(kk[2], 0.0f, 0.9f), m = 0.5f * clampf(kk[3], 0.0f, 1.0f), inv = 1.0f / (float)n;
        for (int i = 0; i < n; i++) {
            float a = c0 + (c1 - c0) * (float)(i + 1) * inv, v = x[i] + fb * last;
            for (int s = 0; s < 6; s++) v = st[s].tick(v, a);
            last = v;
            y[i] = x[i] * (1.0f - m) + v * m;
        }
        break;
    }
    case MOD_VIBE: {                                         /* rate, intensity, mode (0 chorus, 1 vibrato) */
        static const float base[4] = {80.0f, 190.0f, 420.0f, 900.0f};
        l1.block(clampf(kk[0], 0.1f, 10.0f), n, fs);
        float u = 0.5f + 0.5f * (l1.a + l1.d * (float)n);
        float lit = u * u * u;                               /* a lamp lights the photocells unevenly */
        float c_prev = cell;
        cell += (lit - cell) * onepole(8.0f, fs / (float)n); /* ... and they lag */
        float in = clampf(kk[1], 0.0f, 1.0f), inv = 1.0f / (float)n;
        float a0[4], a1[4];
        for (int s = 0; s < 4; s++) {
            a0[s] = a_prev[s] != 0.0f ? a_prev[s] : ap1_coef(base[s] * osm::exp2(3.0f * in * c_prev), fs);
            a1[s] = ap1_coef(base[s] * osm::exp2(3.0f * in * cell), fs);
            a_prev[s] = a1[s];
        }
        bool vib = kk[2] > 0.5f;
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv, v = x[i];
            for (int s = 0; s < 4; s++) v = st[s].tick(v, a0[s] + (a1[s] - a0[s]) * f);
            float am = 1.0f - 0.12f * in * (c_prev + (cell - c_prev) * f);
            y[i] = (vib ? v : 0.5f * (x[i] + v)) * am;
        }
        break;
    }
    case MOD_TREMOLO: {                                      /* rate, depth, shape (0 sine .. 1 square) */
        l1.block(clampf(kk[0], 0.2f, 20.0f), n, fs);
        float dep = clampf(kk[1], 0.0f, 1.0f), a = 12.0f * clampf(kk[2], 0.0f, 1.0f);
        for (int i = 0; i < n; i++) {
            float s = l1.at(i), q = s * (1.0f + a) / (1.0f + a * (s < 0 ? -s : s));
            y[i] = x[i] * (1.0f - dep * (0.5f + 0.5f * q));
        }
        break;
    }
    case MOD_ROTARY: {                                       /* speed (0 slow, 1 fast), depth, mix */
        bool fast = kk[0] > 0.5f;
        float blk = (float)n / fs;
        horn_hz += ((fast ? 6.7f : 0.8f) - horn_hz) * blk / (blk + 0.6f);    /* the horn spins up in ~1 s */
        drum_hz += ((fast ? 5.8f : 0.67f) - drum_hz) * blk / (blk + 2.5f);   /* the drum takes longer */
        l1.block(horn_hz, n, fs); l2.block(horn_hz, n, fs); l3.block(drum_hz, n, fs);
        float dep = clampf(kk[1], 0.0f, 1.0f), mix = clampf(kk[2], 0.0f, 1.0f), c = onepole(800.0f, fs);
        float hd = 0.0012f * fs, hr = 0.0006f * fs * dep;
        for (int i = 0; i < n; i++) {
            xo += c * (x[i] - xo);
            float lo = xo, hi = x[i] - xo;
            r.push(hi);
            float s = l1.at(i), co = l2.at(i);
            float horn = r.read(hd + hr * s) * (1.0f - 0.45f * dep * (0.5f + 0.5f * co));
            float drum = lo * (1.0f - 0.3f * dep * (0.5f + 0.5f * l3.at(i)));
            y[i] = x[i] * (1.0f - mix) + (horn + drum) * mix;
        }
        break;
    }
    case MOD_ENV: {                                          /* sensitivity, range, resonance, mode (LP / BP), mix */
        float ka = 1.0f - osm::exp2(-1.0f / (0.004f * fs) * 1.442695f), kr = 1.0f - osm::exp2(-1.0f / (0.12f * fs) * 1.442695f);
        float e0 = env;
        for (int i = 0; i < n; i++) { float a = x[i] < 0 ? -x[i] : x[i]; env += (a - env) * (a > env ? ka : kr); }
        float sens = 1.0f + 40.0f * clampf(kk[0], 0.0f, 1.0f), oct = 6.5f * clampf(kk[1], 0.0f, 1.0f);
        float e = clampf(0.5f * (e0 + env) * sens, 0.0f, 1.0f);
        float fc = clampf(120.0f * osm::exp2(oct * e), 40.0f, 0.42f * fs), g = tanf_(PI_ * fc / fs);
        float kq = 2.0f - 1.9f * clampf(kk[2], 0.0f, 1.0f);   /* 1/Q: 0.5 .. 10 */
        float a1 = 1.0f / (1.0f + g * (g + kq)), a2 = g * a1, a3 = g * a2;
        bool bp = kk[3] > 0.5f;
        float mix = clampf(kk[4], 0.0f, 1.0f);
        for (int i = 0; i < n; i++) {                        /* TPT state-variable filter (Zavalishin) */
            float v3 = x[i] - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
            float f = bp ? v1 * kq * 1.5f : v2;
            y[i] = x[i] + mix * (f - x[i]);
        }
        break;
    }
    case MOD_DETUNE: {                                       /* cents, mix: up and down voices */
        const float W = 1024.0f;
        float c = clampf(kk[0], 0.0f, 50.0f) / 1200.0f;
        float iu = (osm::exp2(c) - 1.0f) / W, id = (1.0f - osm::exp2(-c)) / W;
        float mix = clampf(kk[1], 0.0f, 1.0f), g = 1.0f / (1.0f + 0.5f * mix);
        for (int i = 0; i < n; i++) {
            r.push(x[i]);
            pu += iu; if (pu >= 1.0f) pu -= 1.0f;
            pd += id; if (pd >= 1.0f) pd -= 1.0f;
            float p2 = pu + 0.5f >= 1.0f ? pu - 0.5f : pu + 0.5f, q2 = pd + 0.5f >= 1.0f ? pd - 0.5f : pd + 0.5f;
            float up = r.read(2.0f + W * (1.0f - pu)) * (1.0f - (2.0f * pu - 1.0f < 0 ? 1.0f - 2.0f * pu : 2.0f * pu - 1.0f))
                     + r.read(2.0f + W * (1.0f - p2)) * (1.0f - (2.0f * p2 - 1.0f < 0 ? 1.0f - 2.0f * p2 : 2.0f * p2 - 1.0f));
            float dn = r.read(2.0f + W * pd) * (1.0f - (2.0f * pd - 1.0f < 0 ? 1.0f - 2.0f * pd : 2.0f * pd - 1.0f))
                     + r.read(2.0f + W * q2) * (1.0f - (2.0f * q2 - 1.0f < 0 ? 1.0f - 2.0f * q2 : 2.0f * q2 - 1.0f));
            y[i] = (x[i] + mix * 0.5f * (up + dn)) * g;
        }
        break;
    }
    default:
        for (int i = 0; i < n; i++) y[i] = x[i];
    }
}

/* stereo: the left side as run() makes it (in from the two sides' mix: exactly x when they are the same), the right
 * its partner; a type without one: both sides the left */
template <int ONLY> inline void ModT<ONLY>::run2(const float *x, const float *xr, int n)
{
    switch (ONLY >= 0 ? ONLY : type) {
    case MOD_CHORUS: {                                       /* the right: its taps on an LFO a quarter turn on (l2) */
        float q = l1.ph + 0.25f;                             /* (from the left's phase: however long it ran mono) */
        l2.ph = q >= 1.0f ? q - 1.0f : q;
        l1.block(clampf(kk[0], 0.05f, 10.0f), n, fs);
        l2.block(clampf(kk[0], 0.05f, 10.0f), n, fs);
        float base = 0.008f * fs, range = 0.004f * fs * clampf(kk[1], 0.0f, 1.0f), mix = clampf(kk[2], 0.0f, 1.0f);
        for (int i = 0; i < n; i++) {
            r.push(0.5f * (x[i] + xr[i]));
            float s = l1.at(i), wet = hp.tick(0.5f * (r.read(base + range * s) + r.read(base - range * s)));
            float c = l2.at(i), wr = hp2.tick(0.5f * (r.read(base + range * c) + r.read(base - range * c)));
            y[i] = x[i] + wet * mix;
            yr[i] = xr[i] + wr * mix;
        }
        break;
    }
    case MOD_TREMOLO: {                                      /* both sides alike */
        l1.block(clampf(kk[0], 0.2f, 20.0f), n, fs);
        float dep = clampf(kk[1], 0.0f, 1.0f), a = 12.0f * clampf(kk[2], 0.0f, 1.0f);
        for (int i = 0; i < n; i++) {
            float s = l1.at(i), q = s * (1.0f + a) / (1.0f + a * (s < 0 ? -s : s)), g = 1.0f - dep * (0.5f + 0.5f * q);
            y[i] = x[i] * g;
            yr[i] = xr[i] * g;
        }
        break;
    }
    case MOD_ROTARY: {                                       /* the right mic: the horn and drum's far side */
        bool fast = kk[0] > 0.5f;
        float blk = (float)n / fs;
        horn_hz += ((fast ? 6.7f : 0.8f) - horn_hz) * blk / (blk + 0.6f);
        drum_hz += ((fast ? 5.8f : 0.67f) - drum_hz) * blk / (blk + 2.5f);
        l1.block(horn_hz, n, fs); l2.block(horn_hz, n, fs); l3.block(drum_hz, n, fs);
        float dep = clampf(kk[1], 0.0f, 1.0f), mix = clampf(kk[2], 0.0f, 1.0f), c = onepole(800.0f, fs);
        float hd = 0.0012f * fs, hr = 0.0006f * fs * dep;
        for (int i = 0; i < n; i++) {
            float m = 0.5f * (x[i] + xr[i]);
            xo += c * (m - xo);
            float lo = xo, hi = m - xo;
            r.push(hi);
            float s = l1.at(i), co = l2.at(i), d = l3.at(i);
            float horn = r.read(hd + hr * s) * (1.0f - 0.45f * dep * (0.5f + 0.5f * co));
            float drum = lo * (1.0f - 0.3f * dep * (0.5f + 0.5f * d));
            float horn_r = r.read(hd - hr * s) * (1.0f - 0.45f * dep * (0.5f - 0.5f * co));
            float drum_r = lo * (1.0f - 0.3f * dep * (0.5f - 0.5f * d));
            y[i] = x[i] * (1.0f - mix) + (horn + drum) * mix;
            yr[i] = xr[i] * (1.0f - mix) + (horn_r + drum_r) * mix;
        }
        break;
    }
    default:
        run(x, n);
        for (int i = 0; i < n; i++) yr[i] = y[i];
    }
}

/* ====================================== Delay ====================================== */
enum { DLY_DIGITAL, DLY_ANALOG, DLY_TAPE, DLY_MOD, DLY_REVERSE, DLY_TYPES };
constexpr int DLY_K = 4;
constexpr float DLY_MAX_MS = 2000.0f;

template <int ONLY = -1> struct DelayT {
    static constexpr uint32_t LEN = 1u << 18;                /* 5.46 s (SDRAM): 2 s, reverse's 2 x 2 s, modulation */
    Ring r;
    float fs = 48000.0f, amt = 0.0f, send = 0.0f, mix = 0.0f, fb = 0.0f, d = -1.0f, kk[DLY_K] = {0};
    int type = -1;
    Lfo l1, l2;
    float lp = 0, hpz = 0, hpx = 0, ph = 0;
    uint32_t quiet = 0;                                     /* v59h: samples off with the repeats below -100 dB */

    void init(float *mem, float f) { fs = f; r.init(mem, LEN); type = -1; amt = 0; send = mix = fb = 0; d = -1; quiet = 0; }
    __attribute__((cold)) void reset(int t, const float *kn)
    {
        type = t;
        for (int i = 0; i < DLY_K; i++) kk[i] = kn[i];
        l1 = Lfo(); l2 = Lfo(); lp = hpz = hpx = 0; ph = 0;
    }
    /* on: feed it (off: the repeats ring out); ms: delay time; kn: feedback, mix, then the type's own; xr: the right
     * side (stereo: fed from both sides' mix, the repeats to both), nullptr: mono */
    void process(float *x, int n, bool on, int t, float ms, const float *kn, float k, float *xr = nullptr)
    {
        if (t < 0 || t >= DLY_TYPES) t = DLY_DIGITAL;
        if (type < 0) reset(t, kn);
        if (t == type) for (int i = 0; i < DLY_K; i++) kk[i] += (kn[i] - kk[i]) * k;   /* (fading out: frozen) */
        const float *kv = t == type ? kn : kk;
        float target = t == type ? 1.0f : 0.0f, step = (float)n / (0.010f * fs);
        float a0 = amt, a1 = amt < target ? (amt + step > target ? target : amt + step) : (amt - step < target ? target : amt - step);
        float s0 = send, s1 = send + ((on ? 1.0f : 0.0f) - send) * k;
        if (s1 < 1e-6f) s1 = 0.0f;
        /* v59h: off, and the repeats have been silent for longer than anything in the line can still come back
         * (reverse reads up to 2 x the time back; modulation a little more): nothing to run (was ~0.7 % a block) */
        bool still = s0 == 0.0f && s1 == 0.0f && t == type && amt == 1.0f && d >= 0.0f;
        if (still && quiet > (uint32_t)(2.0f * d) + 2048u) { send = 0.0f; return; }
        const int ty = ONLY >= 0 ? ONLY : type;
        float fmax = ty == DLY_ANALOG || ty == DLY_TAPE ? 1.05f : 0.95f;   /* saturating loops may self-oscillate */
        float f0 = fb, f1 = fb + (clampf(kv[0], 0.0f, fmax) - fb) * k;   /* (glided here: not kk, twice) */
        float m0 = mix, m1 = mix + (clampf(kv[1], 0.0f, 1.0f) - mix) * k;
        float td = clampf(ms, 20.0f, DLY_MAX_MS) * 0.001f * fs;
        if (d < 0) d = td;
        const float kt = 1.0f / ((ty == DLY_TAPE ? 0.6f : 0.25f) * fs);   /* time glides (tape: slower, pitchy) */
        float inv = 1.0f / (float)n;
        float c_lp = 1.0f, c_hp = onepole(70.0f, fs), wow = 0, flt = 0, gdrive = 1.0f;
        if (ty == DLY_ANALOG) { c_lp = onepole(700.0f * osm::exp2(3.1f * clampf(kk[2], 0.0f, 1.0f)), fs); l1.block(0.4f, n, fs); }
        if (ty == DLY_TAPE) {
            float age = clampf(kk[3], 0.0f, 1.0f), w = clampf(kk[2], 0.0f, 1.0f);
            c_lp = onepole(7000.0f - 5000.0f * age, fs); gdrive = 1.0f + 2.0f * age;
            l1.block(0.55f, n, fs); l2.block(6.3f, n, fs);
            wow = 0.0022f * fs * w; flt = 0.00015f * fs * w;
        }
        if (ty == DLY_MOD) l1.block(clampf(kk[2], 0.05f, 5.0f), n, fs);
        float mdep = ty == DLY_MOD ? 0.003f * fs * clampf(kk[3], 0.0f, 1.0f) : 0.0f;
        auto body = [&](auto st) {                           /* (twice: mono exactly as before, and stereo) */
            constexpr bool ST = decltype(st)::value;
            for (int i = 0; i < n; i++) {
                float f = (float)(i + 1) * inv, g = f0 + (f1 - f0) * f;
                float in = (ST ? 0.5f * (x[i] + xr[i]) : x[i]) * (s0 + (s1 - s0) * f);
                d += (td - d) * kt;
                float wet, wr = 0.0f;
                switch (ty) {
                case DLY_ANALOG: {
                    float e = r.read(d + 0.0004f * fs * (1.0f + l1.at(i)) + 1.0f);
                    lp += c_lp * (e - lp);
                    float hpo = lp - hpz; hpz += c_hp * hpo;        /* (a gentle high-pass keeps the loop clean) */
                    r.push(sat(in + g * hpo));
                    wet = lp;
                    break;
                }
                case DLY_TAPE: {
                    float e = r.read(d + wow * (1.0f + l1.at(i)) + flt * (1.0f + l2.at(i)) + 1.0f);
                    lp += c_lp * (e - lp);
                    float hpo = lp - hpz; hpz += c_hp * hpo;
                    r.push(sat((in + g * hpo) * gdrive) / gdrive);
                    wet = lp;
                    break;
                }
                case DLY_MOD: {
                    float e = r.read(d + mdep * (1.0f + l1.at(i)) + 1.0f);
                    if (ST) wr = r.read(d + mdep * (1.0f - l1.at(i)) + 1.0f);   /* (the right: the opposite swing) */
                    r.push(in + g * e);
                    wet = e;
                    break;
                }
                case DLY_REVERSE: {                              /* two heads reading backwards, crossfaded */
                    ph += 1.0f / (d > 64.0f ? d : 64.0f);
                    if (ph >= 1.0f) ph -= 1.0f;
                    float p2 = ph + 0.5f >= 1.0f ? ph - 0.5f : ph + 0.5f;
                    float w1 = 1.0f - (2.0f * ph - 1.0f < 0 ? 1.0f - 2.0f * ph : 2.0f * ph - 1.0f), w2 = 1.0f - w1;
                    float e = r.read(2.0f + 2.0f * d * ph) * w1 + r.read(2.0f + 2.0f * d * p2) * w2;
                    r.push(in + g * e);
                    wet = e;
                    break;
                }
                default: {
                    float e = r.read(d);
                    r.push(in + g * e);
                    wet = e;
                }
                }
                x[i] += wet * (m0 + (m1 - m0) * f) * (a0 + (a1 - a0) * f);
                float aw = wet < 0.0f ? -wet : wet;
                if (ST) {
                    if (ty != DLY_MOD) wr = wet;
                    xr[i] += wr * (m0 + (m1 - m0) * f) * (a0 + (a1 - a0) * f);
                    float ar = wr < 0.0f ? -wr : wr;
                    aw = ar > aw ? ar : aw;
                }
                quiet = still && aw < 1e-5f ? quiet + 1u : 0u;
            }
        };
        if (xr) body(Flag<true>());
        else body(Flag<false>());
        if (a0 != 1.0f || a1 != 1.0f) {                     /* switching: what went into the line dips too, so the */
            for (int i = 0; i < n; i++) {                    /* change of writer comes back as a soft dip, not a step */
                float g = a0 + (a1 - a0) * (float)(i + 1) * inv;
                r.b[(r.w - (uint32_t)n + (uint32_t)i) & r.mask] *= g;
            }
        }
        send = s1; fb = f1; mix = m1; amt = a1;
        if (amt == 0.0f && t != type) reset(t, kn);
    }
};
using Delay = DelayT<>;

/* ====================================== Reverb ====================================== */
enum { REV_ROOM, REV_HALL, REV_PLATE, REV_SPRING, REV_SHIMMER, REV_TYPES };
constexpr int REV_K = 4;
constexpr float S48 = 48000.0f / 29761.0f;                    /* Dattorro's lengths are for 29.761 kHz */
inline int sc(int n) { return (int)((float)n * S48 + 0.5f); }

struct Room {                                               /* the v13 Freeverb, wet only */
    static constexpr int NC = 8, NA = 4, SPREAD = 23;      /* (the right: Freeverb's stereo spread) */
    DL c[NC], a[NA], a2[NA];
    float store[NC] = {0}, fb = 0.84f, damp = 0.2f;
    osfx::HighPass hp;
    void init(float *&m, float fs)
    {
        static const int cl[NC] = {1215, 1293, 1390, 1476, 1548, 1623, 1695, 1760}, al[NA] = {605, 480, 371, 245};
        for (int i = 0; i < NC; i++) { c[i].init(m, cl[i]); store[i] = 0; }
        for (int i = 0; i < NA; i++) a[i].init(m, al[i]);
        for (int i = 0; i < NA; i++) a2[i].init(m, al[i] + SPREAD);
        fb = 0.84f; damp = 0.2f; hp.init(150.0f, fs);
    }
    /* decay, tone; ST: the right side too (outr): the combs summed with alternating signs, through its own all-passes */
    template <bool ST = false> void run(const float *in, float *out, int n, const float *k, float kc, float *outr = nullptr)
    {
        fb += (0.70f + 0.28f * clampf(k[0], 0.0f, 1.0f) - fb) * kc;
        damp += ((1.0f - clampf(k[1], 0.0f, 1.0f)) * 0.45f - damp) * kc;
        float d1 = 1.0f - damp;
        for (int i = 0; i < n; i++) {
            float x = hp.tick(in[i]) * 0.015f, acc = 0, accr = 0;
            for (int j = 0; j < NC; j++) {
                float o = c[j].out();
                store[j] = o * d1 + store[j] * damp;
                c[j].in(x + store[j] * fb);
                acc += o;
                if (ST) accr += j & 1 ? -o : o;
            }
            for (int j = 0; j < NA; j++) {
                float bo = a[j].out();
                a[j].in(acc + bo * 0.5f);
                acc = bo - acc;
            }
            out[i] = acc * 3.0f;
            if (ST) {
                for (int j = 0; j < NA; j++) {
                    float bo = a2[j].out();
                    a2[j].in(accr + bo * 0.5f);
                    accr = bo - accr;
                }
                outr[i] = accr * 3.0f;
            }
        }
    }
};

struct Hall {                                               /* 8-line FDN: diffusers, Hadamard feedback, damping */
    static constexpr int N = 8, MODX = 24;
    DL pre, df[4], l[N];
    float lpz[N] = {0}, g[N] = {0}, rt = -1, c_damp = 0.3f, fs = 48000.0f;
    Lfo m1, m2;
    int len[N] = {0};
    void init(float *&m, float f)
    {
        static const int L[N] = {1601, 1867, 2053, 2251, 2399, 2617, 2789, 3011}, D[4] = {229, 173, 613, 449};
        fs = f;
        pre.init(m, 4800);
        for (int i = 0; i < 4; i++) df[i].init(m, D[i]);
        for (int i = 0; i < N; i++) { l[i].init(m, L[i] + MODX); len[i] = L[i]; lpz[i] = 0; }
        rt = -1; m1 = Lfo(); m2 = Lfo(); m2.ph = 0.37f;
    }
    /* decay, pre-delay ms, tone; ST: the right side too (outr: the lines in another orthogonal mix) */
    template <bool ST = false> void run(const float *in, float *out, int n, const float *k, float kc, float *outr = nullptr)
    {
        float t60 = 0.8f * osm::pow10(clampf(k[0], 0.0f, 1.0f));               /* 0.8 .. 8 s */
        if (rt < 0) rt = t60;
        rt += (t60 - rt) * kc;
        for (int i = 0; i < N; i++) g[i] = osm::exp2(-3.0f * 3.321928f * (float)len[i] / (rt * fs));   /* 10^(-3 L / (T fs)) */
        float cd = onepole(1500.0f * osm::exp2(3.0f * clampf(k[2], 0.0f, 1.0f)), fs);
        c_damp += (cd - c_damp) * kc;
        int pd = (int)(clampf(k[1], 0.0f, 99.0f) * 0.001f * fs) + 1;
        m1.block(0.6f, n, fs); m2.block(0.83f, n, fs);
        for (int i = 0; i < n; i++) {
            pre.in(in[i]);
            float x = pre.tap(pd) * 0.35f;
            x = ap(df[0], x, 0.7f); x = ap(df[1], x, 0.7f); x = ap(df[2], x, 0.6f); x = ap(df[3], x, 0.6f);
            float o[N];
            for (int j = 0; j < N; j++) {
                float r = j == 0 ? l[j].tapf((float)len[j] + 8.0f * m1.at(i)) : j == 5 ? l[j].tapf((float)len[j] + 8.0f * m2.at(i))
                                 : l[j].tap(len[j]);
                lpz[j] += c_damp * (r - lpz[j]);
                o[j] = lpz[j] * g[j];
            }
            /* Hadamard 8 (three butterfly stages), / sqrt(8) */
            for (int s = 1; s < N; s <<= 1)
                for (int j = 0; j < N; j += 2 * s)
                    for (int q = j; q < j + s; q++) { float a = o[q], b = o[q + s]; o[q] = a + b; o[q + s] = a - b; }
            for (int j = 0; j < N; j++) l[j].in(x + o[j] * 0.35355339f);
            out[i] = (lpz[0] - lpz[1] + lpz[2] - lpz[3] + lpz[4] - lpz[5] + lpz[6] - lpz[7]) * 0.45f;
            if (ST) outr[i] = (lpz[0] + lpz[1] - lpz[2] - lpz[3] + lpz[4] + lpz[5] - lpz[6] - lpz[7]) * 0.45f;
        }
    }
};

struct Plate {                                              /* Dattorro's plate; with shim > 0, Shimmer */
    DL pre, d1, d2, d3, d4, a1, a2, m1, m2, t1, t2, t3, t4;
    Ring ps;                                                /* shimmer: the octave-up shifter's ring */
    float bw = 0, dl = 0, dr = 0, lend = 0, rend = 0, ppos = 0, shz = 0, fs = 48000.0f;
    float dec = 0.5f, damp = 0.3f;
    Lfo mo;
    bool shimmer = false;
    void init(float *&m, float f, bool shim)
    {
        fs = f; shimmer = shim;
        pre.init(m, 4800);
        d1.init(m, sc(142)); d2.init(m, sc(107)); d3.init(m, sc(379)); d4.init(m, sc(277));
        m1.init(m, sc(672) + 64); t1.init(m, sc(4453)); a1.init(m, sc(1800)); t2.init(m, sc(3720));
        m2.init(m, sc(908) + 64); t3.init(m, sc(4217)); a2.init(m, sc(2656)); t4.init(m, sc(3163));
        if (shim) { ps.b = m; ps.mask = 4095; ps.w = 0; m += 4096; }   /* (zero already) */
        bw = dl = dr = lend = rend = ppos = shz = 0; dec = 0.5f; damp = 0.3f; mo = Lfo();
    }
    /* the modulated tank allpass: length L + excursion, read at L + e */
    static float mod_ap(DL &d, float x, float g, float len)
    {
        float z = d.tapf(len), v = x - g * z;
        d.in(v);
        return z + g * v;
    }
    /* plate: decay, pre, tone; shimmer: decay, amount, tone. ST: the right side too (outr: Dattorro's two outputs'
     * difference, where the left is their sum) */
    template <bool ST = false> void run(const float *in, float *out, int n, const float *k, float kc, float *outr = nullptr)
    {
        float tdec = shimmer ? 0.3f + 0.55f * clampf(k[0], 0.0f, 1.0f) : 0.3f + 0.67f * clampf(k[0], 0.0f, 1.0f);
        float tone = clampf(k[2], 0.0f, 1.0f), shim = shimmer ? 0.55f * clampf(k[1], 0.0f, 1.0f) : 0.0f;
        dec += (tdec - dec) * kc;
        damp += ((1.0f - tone) * 0.7f + 0.0005f - damp) * kc;
        int pd = shimmer ? 1 : (int)(clampf(k[1], 0.0f, 99.0f) * 0.001f * fs) + 1;
        mo.block(1.0f, n, fs);
        const float e = 16.0f * S48;
        float L1 = (float)sc(672) + 30.0f, L2 = (float)sc(908) + 30.0f, sh_c = onepole(300.0f, fs);
        const float W = 2048.0f;
        for (int i = 0; i < n; i++) {
            pre.in(in[i]);
            float x = pre.tap(pd) * 0.5f;
            bw += 0.9995f * (x - bw);
            x = ap(d1, bw, 0.75f); x = ap(d2, x, 0.75f); x = ap(d3, x, 0.625f); x = ap(d4, x, 0.625f);
            if (shimmer) {                                   /* octave up (two heads, crossfaded) of the tank */
                ps.push(0.5f * (lend + rend));
                ppos += 1.0f / W; if (ppos >= 1.0f) ppos -= 1.0f;
                float p2 = ppos + 0.5f >= 1.0f ? ppos - 0.5f : ppos + 0.5f;
                float w1 = 1.0f - (2.0f * ppos - 1.0f < 0 ? 1.0f - 2.0f * ppos : 2.0f * ppos - 1.0f);
                float up = ps.read(2.0f + W * (1.0f - ppos)) * w1 + ps.read(2.0f + W * (1.0f - p2)) * (1.0f - w1);
                float hpo = up - shz; shz += sh_c * hpo;      /* no low octave mud */
                x += shim * hpo;
            }
            float s = mo.at(i);
            float l = mod_ap(m1, x + dec * rend, -0.7f, L1 + e * s);
            float tl = t1.out(); t1.in(l);
            dl += (1.0f - damp) * (tl - dl);                 /* damping: dl = (1 - d) tl + d dl */
            float l2 = ap(a1, dl * dec, 0.5f);
            float new_l = t2.out(); t2.in(l2);
            float r = mod_ap(m2, x + dec * lend, -0.7f, L2 - e * s);
            float tr = t3.out(); t3.in(r);
            dr += (1.0f - damp) * (tr - dr);
            float r2 = ap(a2, dr * dec, 0.5f);
            float new_r = t4.out(); t4.in(r2);
            lend = sat(new_l); rend = sat(new_r);            /* (bounded, even with shimmer) */
            float yl = t3.tap(sc(266)) + t3.tap(sc(2974)) - a2.tap(sc(1913)) + t4.tap(sc(1996)) - t1.tap(sc(1990))
                     - a1.tap(sc(187)) - t2.tap(sc(1066));
            float yr = t1.tap(sc(353)) + t1.tap(sc(3627)) - a1.tap(sc(1228)) + t2.tap(sc(2673)) - t3.tap(sc(2111))
                     - a2.tap(sc(335)) - t4.tap(sc(121));
            out[i] = (yl + yr) * 0.3f;
            if (ST) outr[i] = (yl - yr) * 0.3f;
        }
    }
};

struct Spring {                                             /* chirp allpasses into two damped loops */
    static constexpr int NS = 10, K = 4;
    float xs[NS][K] = {{0}}, ys[NS][K] = {{0}};
    int ci = 0;
    DL l1, l2;
    float lp1 = 0, lp2 = 0, hpz = 0, fs = 48000.0f;
    Lfo drip;
    void init(float *&m, float f)
    {
        fs = f; ci = 0; lp1 = lp2 = hpz = 0;
        for (auto &r : xs) for (float &v : r) v = 0;
        for (auto &r : ys) for (float &v : r) v = 0;
        l1.init(m, 2017 + 16); l2.init(m, 1531);
        drip = Lfo();
    }
    /* decay, tone; ST: the right side too (outr: the two loops the other way round, one inverted) */
    template <bool ST = false> void run(const float *in, float *out, int n, const float *k, float kc, float *outr = nullptr)
    {
        (void)kc;
        float g = 0.55f + 0.4f * clampf(k[0], 0.0f, 1.0f), c = onepole(1800.0f * osm::exp2(2.0f * clampf(k[1], 0.0f, 1.0f)), fs);
        float ch = onepole(120.0f, fs);
        drip.block(0.35f, n, fs);
        for (int i = 0; i < n; i++) {
            float x = in[i];
            float hpo = x - hpz; hpz += ch * hpo; x = hpo;
            int j = ci;                                      /* slot j holds the values from K samples ago */
            for (int s = 0; s < NS; s++) {                   /* y = a x + x[n-K] - a y[n-K]: stretched allpass, a 0.6 */
                float yv = 0.6f * x + xs[s][j] - 0.6f * ys[s][j];
                xs[s][j] = x; ys[s][j] = yv;
                x = yv;
            }
            ci = j + 1 >= K ? 0 : j + 1;
            float o1 = l1.tapf(2017.0f + 6.0f * drip.at(i)), o2 = l2.out();
            lp1 += c * (o1 - lp1); lp2 += c * (o2 - lp2);
            l1.in(x + g * lp2);
            l2.in(x * 0.7f + g * lp1);
            out[i] = (lp1 + 0.6f * lp2) * 0.45f + x * 0.15f;
            if (ST) outr[i] = (lp2 - 0.6f * lp1) * 0.45f + x * 0.15f;
        }
    }
};

/* arena (floats) each type needs, at most */
constexpr int ARENA = 46000;                                /* Shimmer, the largest: ~45.5k (harness/fx_check checks) */

template <int ONLY = -1> struct RevT {
    float *arena = nullptr;
    float fs = 48000.0f, amt = 0.0f, send = 0.0f, mix = 0.0f, kk[REV_K] = {0};
    int type = -1, idle = 0, clr = -1;                     /* clr >= 0: clearing the arena before starting type */
    Room room; Hall hall; Plate plate; Spring spring;
    float in[64], wet[64], wetr[64];
    /* (at start-up, outside the audio interrupt: the whole arena at once) */
    void init(float *m, float f, int n = ARENA) { arena = m; fs = f; type = -1; amt = 0; send = mix = 0; idle = 0; clr = -1; for (int i = 0; i < n; i++) m[i] = 0.0f; }
    int used = 0;                                           /* arena floats the current type uses */
    /* a type change: clear the arena a slice per block (4096 floats: ~2 % of a block), then start */
    int clr_end = 0;
    void change(int t) { type = t; clr = 0; clr_end = used; }   /* (only what the old type used) */
    bool clearing()
    {
        if (clr < 0) return false;
        int e = clr + 4096 > clr_end ? clr_end : clr + 4096;
        for (int i = clr; i < e; i++) arena[i] = 0.0f;
        clr = e >= clr_end ? -1 : e;
        if (clr < 0) reset(type, kk);
        return true;
    }
    __attribute__((cold)) void reset(int t, const float *kn)                     /* start type t on a zero arena */
    {
        type = t; idle = 0;
        for (int i = 0; i < REV_K; i++) kk[i] = kn[i];
        float *m = arena;
        switch (ONLY >= 0 ? ONLY : t) {
        case REV_HALL: hall.init(m, fs); break;
        case REV_PLATE: plate.init(m, fs, false); break;
        case REV_SPRING: spring.init(m, fs); break;
        case REV_SHIMMER: plate.init(m, fs, true); break;
        default: room.init(m, fs);
        }
        used = (int)(m - arena);
    }
    /* on: feed it (off: the tail rings out); kn: the type's knobs, the last one its mix; xr: the right side (stereo:
     * fed from both sides' mix, each side its own output), nullptr: mono */
    void process(float *x, int n, bool on, int t, const float *kn, float k, float *xr = nullptr)
    {
        if (t < 0 || t >= REV_TYPES) t = REV_ROOM;
        if (type < 0) reset(t, kn);                         /* (the arena is zero from init) */
        if (clearing()) { send = mix = amt = 0.0f; return; }
        if (t == type) for (int i = 0; i < REV_K; i++) kk[i] += (kn[i] - kk[i]) * k;   /* (fading out: frozen) */
        const float *kv = t == type ? kn : kk;
        const int ty = ONLY >= 0 ? ONLY : type;
        int nk = ty == REV_ROOM || ty == REV_SPRING ? 2 : 3;   /* the mix knob's index */
        float target = t == type ? 1.0f : 0.0f, step = (float)n / (0.010f * fs);
        float a0 = amt, a1 = amt < target ? (amt + step > target ? target : amt + step) : (amt - step < target ? target : amt - step);
        float s0 = send, s1 = send + ((on ? 1.0f : 0.0f) - send) * k;
        if (s1 < 1e-6f) s1 = 0.0f;
        float m0 = mix, m1 = mix + (clampf(kv[nk], 0.0f, 1.0f) - mix) * k;
        send = s1; mix = m1; amt = a1;
        if (amt == 0.0f && t != type) { for (int i = 0; i < REV_K; i++) kk[i] = kn[i]; change(t); return; }
        if (s0 == 0.0f && s1 == 0.0f && idle > 1500) return;   /* off and the tail is gone (~1 s): skip */
        if (n > 64) n = 64;
        float inv = 1.0f / (float)n;
        if (xr) { stereo(x, xr, n, ty, kv, k, m0, m1, a0, a1, s0, s1); return; }
        for (int i = 0; i < n; i++) in[i] = x[i] * (s0 + (s1 - s0) * (float)(i + 1) * inv);
        switch (ty) {
        case REV_HALL: hall.run(in, wet, n, kk, k); break;
        case REV_PLATE: case REV_SHIMMER: plate.run(in, wet, n, kk, k); break;
        case REV_SPRING: spring.run(in, wet, n, kk, k); break;
        default: room.run(in, wet, n, kv, k);                /* (it glides its own controls) */
        }
        float peak = 0;
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv;
            x[i] += wet[i] * (m0 + (m1 - m0) * f) * (a0 + (a1 - a0) * f);
            float a = wet[i] < 0 ? -wet[i] : wet[i];
            peak = a > peak ? a : peak;
        }
        idle = s0 == 0.0f && s1 == 0.0f && peak < 1e-6f ? idle + 1 : 0;
    }
    /* process's stereo half (its glides worked out) */
    void stereo(float *x, float *xr, int n, int ty, const float *kv, float k, float m0, float m1, float a0, float a1,
                float s0, float s1)
    {
        float inv = 1.0f / (float)n;
        for (int i = 0; i < n; i++) in[i] = 0.5f * (x[i] + xr[i]) * (s0 + (s1 - s0) * (float)(i + 1) * inv);
        switch (ty) {
        case REV_HALL: hall.run<true>(in, wet, n, kk, k, wetr); break;
        case REV_PLATE: case REV_SHIMMER: plate.run<true>(in, wet, n, kk, k, wetr); break;
        case REV_SPRING: spring.run<true>(in, wet, n, kk, k, wetr); break;
        default: room.run<true>(in, wet, n, kv, k, wetr);
        }
        float peak = 0;
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv;
            x[i] += wet[i] * (m0 + (m1 - m0) * f) * (a0 + (a1 - a0) * f);   /* (as the mono loop: its roundings) */
            xr[i] += wetr[i] * (m0 + (m1 - m0) * f) * (a0 + (a1 - a0) * f);
            float a = wet[i] < 0 ? -wet[i] : wet[i];          /* (the left's, as mono: the right's tail ends with it,
                                                                    below -120 dB) */
            peak = a > peak ? a : peak;
        }
        idle = s0 == 0.0f && s1 == 0.0f && peak < 1e-6f ? idle + 1 : 0;
    }
};
using Rev = RevT<>;

}  // namespace fxt
