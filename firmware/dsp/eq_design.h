/* EQ design, shared by the DSP (os_fx.h: the EQ block and the global EQ), the app (the response curve the UI draws)
 * and the desktop preview, so the curve on the screen is exactly what the audio gets once settled:
 *   - each EQ type's bands from its knob values (eqd_layout)
 *   - RBJ "Audio EQ Cookbook" biquad coefficients per band (eqd_coef; public-domain formulas)
 *   - the response in dB (eqd_response)
 * Plain C (static inline: compiles as C and C++), single precision, no libm (its own exp2 / sin / log2, the same
 * polynomials as os_math.h), every literal a float (no double-precision code: Unicorn's M7 model lacks it).
 *
 * Types and their knobs (k[], natural units, in the UI's order):
 *   EQT_PARAM  Parametric: 0 low cut Hz (<= 20: off), 1 bass dB, 2 bass Hz (low shelf), 3 low mid dB, 4 Hz, 5 Q,
 *              6 mid dB, 7 Hz, 8 Q, 9 high mid dB, 10 Hz, 11 Q, 12 treble dB, 13 treble Hz (high shelf),
 *              14 high cut Hz (>= 20000: off), 15 level dB. The v28 EQ (bass 100 Hz shelf, mid peak Q 0.9,
 *              treble 3 kHz shelf) is this type with the low / high mid at 0 dB and the cuts off.
 *   EQT_G6     6-band graphic (stock's bands): 0..5 dB at 100, 220, 500, 1.2k, 2.5k, 6.4k Hz; 6 level dB
 *   EQT_G10    10-band graphic: 0..9 dB at 31, 62, 125, 250, 500, 1k, 2k, 4k, 8k, 16k Hz; 10 level dB */
#pragma once
#include <stdint.h>
#include <string.h>

#define EQ_K      16              /* knob values per EQ (the largest type, Parametric) */
#define EQ_SECT   10              /* biquad sections (the largest type, 10-band) */
#define EQ_TYPES  3
enum { EQT_PARAM, EQT_G6, EQT_G10 };
enum { EQB_PEAK, EQB_LSHELF, EQB_HSHELF, EQB_LCUT, EQB_HCUT };
#define EQ_LCUT_OFF 20.0f         /* a low cut at or below this is off */
#define EQ_HCUT_OFF 20000.0f      /* a high cut at or above this is off */

struct eq_band { uint8_t kind, off; float hz, db, q; };

static inline float eqd_exp2(float x)
{
    if (x < -126.0f) return 0.0f;
    if (x > 126.0f) x = 126.0f;
    int32_t i = (int32_t)x;
    if ((float)i > x) i--;
    float f = x - (float)i;
    float p = 1.0f + f * (0.693147182f + f * (0.240226507f + f * (0.0555041087f +
              f * (0.00961812911f + f * (0.00133335581f + f * 0.000154035304f)))));
    uint32_t bits;
    memcpy(&bits, &p, 4);
    bits += (uint32_t)i << 23;
    memcpy(&p, &bits, 4);
    return p;
}
static inline float eqd_sin(float x)
{
    const float pi = 3.14159265358979f, two_pi = 6.28318531f, half_pi = 1.57079633f;
    int32_t k = (int32_t)(x / two_pi);
    x -= (float)k * two_pi;
    if (x > pi) x -= two_pi;
    if (x < -pi) x += two_pi;
    if (x > half_pi) x = pi - x;
    if (x < -half_pi) x = -pi - x;
    float x2 = x * x;
    return x * (1.0f + x2 * (-0.166666667f + x2 * (0.00833333333f + x2 * (-0.000198412698f +
           x2 * (2.75573192e-6f + x2 * -2.50521084e-8f)))));
}
static inline float eqd_log2(float x)
{
    if (!(x > 0.0f)) return -126.0f;
    uint32_t bits;
    memcpy(&bits, &x, 4);
    int32_t e = (int32_t)((bits >> 23) & 0xFFu) - 127;
    bits = (bits & 0x007FFFFFu) | 0x3F800000u;
    float m;
    memcpy(&m, &bits, 4);
    float t = (m - 1.0f) / (m + 1.0f), t2 = t * t;
    return (float)e + 2.88539008f * t * (1.0f + t2 * (0.333333333f + t2 * (0.2f + t2 * 0.142857143f)));
}
static inline float eqd_clamp(float v, float lo, float hi) { return !(v >= lo) ? lo : v > hi ? hi : v; }   /* NaN: lo */

/* the bands of type t from its knobs; returns how many (>= 1), *level_db = its output level */
static inline int eqd_layout(int t, const float *k, struct eq_band *b, float *level_db)
{
    static const float g6[6] = {100.0f, 220.0f, 500.0f, 1200.0f, 2500.0f, 6400.0f};
    static const float g10[10] = {31.25f, 62.5f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f};
    if (t == EQT_G6 || t == EQT_G10) {
        int m = t == EQT_G6 ? 6 : 10;
        for (int i = 0; i < m; i++) {
            b[i].kind = EQB_PEAK; b[i].off = 0;
            b[i].hz = t == EQT_G6 ? g6[i] : g10[i];
            b[i].db = eqd_clamp(k[i], -12.0f, 12.0f);
            b[i].q = t == EQT_G6 ? 1.2f : 1.41f;             /* about where neighbours' half-gain points meet */
        }
        *level_db = eqd_clamp(k[m], -12.0f, 12.0f);
        return m;
    }
    static const uint8_t kind[7] = {EQB_LCUT, EQB_LSHELF, EQB_PEAK, EQB_PEAK, EQB_PEAK, EQB_HSHELF, EQB_HCUT};
    static const int8_t hz_k[7] = {0, 2, 4, 7, 10, 13, 14}, db_k[7] = {-1, 1, 3, 6, 9, 12, -1}, q_k[7] = {-1, -1, 5, 8, 11, -1, -1};
    for (int i = 0; i < 7; i++) {
        b[i].kind = kind[i];
        b[i].hz = eqd_clamp(k[hz_k[i]], 10.0f, 24000.0f);
        b[i].db = db_k[i] >= 0 ? eqd_clamp(k[db_k[i]], -24.0f, 24.0f) : 0.0f;
        b[i].q = q_k[i] >= 0 ? eqd_clamp(k[q_k[i]], 0.2f, 12.0f) : 0.70710678f;
        b[i].off = i == 0 ? !(k[0] > EQ_LCUT_OFF) : i == 6 ? !(k[14] < EQ_HCUT_OFF) : 0;
    }
    *level_db = eqd_clamp(k[15], -24.0f, 24.0f);
    return 7;
}

/* a band's normalised coefficients for CMSIS df2T: b0, b1, b2, -a1, -a2 (a0 = 1). Off, or 0 dB for a peak or
 * shelf: exactly the identity. */
__attribute__((cold)) static inline void eqd_coef(const struct eq_band *b, float fs, float *c)
{
    int cut = b->kind == EQB_LCUT || b->kind == EQB_HCUT;
    if (b->off || (!cut && b->db == 0.0f)) { c[0] = 1.0f; c[1] = c[2] = c[3] = c[4] = 0.0f; return; }
    float f = eqd_clamp(b->hz, 10.0f, b->kind == EQB_HCUT ? 0.4995f * fs : 0.45f * fs), w = 6.28318531f * f / fs;   /* (a high cut
                                                           * switches on from 0.4995 fs, where it is nearly the identity) */
    float sw = eqd_sin(w), cw = eqd_sin(w + 1.57079633f);
    float A = eqd_exp2(b->db * 0.0830482024f);              /* 10^(dB/40) */
    float b0, b1, b2, a0, a1, a2;
    if (b->kind == EQB_PEAK) {
        float al = sw / (2.0f * b->q);
        b0 = 1.0f + al * A; b1 = -2.0f * cw; b2 = 1.0f - al * A;
        a0 = 1.0f + al / A; a1 = -2.0f * cw; a2 = 1.0f - al / A;
    } else if (!cut) {                                     /* shelves, slope 1 */
        float s = 2.0f * eqd_exp2(b->db * 0.0415241012f) * sw * 0.70710678f;   /* 2 sqrt(A) alpha */
        float ap = A + 1.0f, am = A - 1.0f;
        if (b->kind == EQB_LSHELF) {
            b0 = A * (ap - am * cw + s); b1 = 2.0f * A * (am - ap * cw); b2 = A * (ap - am * cw - s);
            a0 = ap + am * cw + s; a1 = -2.0f * (am + ap * cw); a2 = ap + am * cw - s;
        } else {
            b0 = A * (ap + am * cw + s); b1 = -2.0f * A * (am + ap * cw); b2 = A * (ap + am * cw - s);
            a0 = ap - am * cw + s; a1 = 2.0f * (am - ap * cw); a2 = ap - am * cw - s;
        }
    } else {                                               /* 12 dB/octave Butterworth cuts */
        float al = sw * 0.70710678f;
        float h = b->kind == EQB_LCUT ? 0.5f * (1.0f + cw) : 0.5f * (1.0f - cw);
        b0 = h; b1 = b->kind == EQB_LCUT ? -2.0f * h : 2.0f * h; b2 = h;
        a0 = 1.0f + al; a1 = -2.0f * cw; a2 = 1.0f - al;
    }
    float r = 1.0f / a0;
    c[0] = b0 * r; c[1] = b1 * r; c[2] = b2 * r; c[3] = -a1 * r; c[4] = -a2 * r;
}

/* |H|^2 of one band at W = tan(w/2) / tan(w0/2): every RBJ design is the bilinear transform of an analog prototype,
 * pre-warped so w0 lands in place, so the digital response is the prototype's at W exactly. (Evaluating the
 * coefficients instead loses up to 1 dB in float for narrow peaks at low frequencies: they nearly cancel.) */
static inline float eqd_mag2(const struct eq_band *b, float A, float W)
{
    float W2 = W * W, d = (1.0f - W) * (1.0f + W);         /* 1 - W^2 without cancellation */
    switch (b->kind) {
    case EQB_PEAK: { float u = A * W / b->q, v = W / (A * b->q); return (d * d + u * u) / (d * d + v * v); }
    case EQB_LSHELF: { float p = A - W2, q = 1.0f - A * W2, r = 2.0f * A * W2; return A * A * (p * p + r) / (q * q + r); }
    case EQB_HSHELF: { float p = A - W2, q = 1.0f - A * W2, r = 2.0f * A * W2; return A * A * (q * q + r) / (p * p + r); }
    case EQB_LCUT: { float W4 = W2 * W2; return W4 / (1.0f + W4); }       /* Butterworth: (1 - W^2)^2 + 2 W^2 = 1 + W^4 */
    default: return 1.0f / (1.0f + W2 * W2);
    }
}
static inline float eqd_tan(float x) { return eqd_sin(x) / eqd_sin(x + 1.57079633f); }

/* the settled response of type t with knobs k (level included), in dB, at n frequencies */
static inline void eqd_response(int t, const float *k, float fs, const float *hz, int n, float *db)
{
    struct eq_band b[EQ_SECT];
    float A[EQ_SECT], t0[EQ_SECT], lvl;
    int m = eqd_layout(t, k, b, &lvl);
    for (int i = 0; i < m; i++) {                          /* the same clamps as eqd_coef */
        float f = eqd_clamp(b[i].hz, 10.0f, b[i].kind == EQB_HCUT ? 0.4995f * fs : 0.45f * fs);
        t0[i] = eqd_tan(3.14159265f * f / fs);
        A[i] = eqd_exp2(b[i].db * 0.0830482024f);
    }
    for (int j = 0; j < n; j++) {
        float tw = eqd_tan(3.14159265f * eqd_clamp(hz[j], 1.0f, 0.49f * fs) / fs), g = 1.0f;
        for (int i = 0; i < m; i++) {
            int cut = b[i].kind == EQB_LCUT || b[i].kind == EQB_HCUT;
            if (b[i].off || (!cut && b[i].db == 0.0f)) continue;
            g *= eqd_mag2(&b[i], A[i], tw / t0[i]);
        }
        db[j] = 3.01029996f * eqd_log2(g) + lvl;            /* 10 log10 */
    }
}
