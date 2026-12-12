/* Open Stomp effect SDK: filters. Every filter: set(...) for its coefficients (cheap enough per block, not per
 * sample unless noted), tick(x) per sample, reset() to silence. fs is the sample rate (Effect::fs()).
 *
 *   LowPass1    one-pole low-pass; hp(x) gives the high part of the same split (x minus the low part)
 *   HighPass1   one-pole high-pass, the RC form
 *   Biquad      two-pole sections (Audio EQ Cookbook shapes): low/high/band-pass, notch, peak, shelves, all-pass
 *   Svf         state-variable filter (TPT): low, band and high at once, smooth to sweep per sample
 *   Allpass1    first-order all-pass (phasers, vibes)
 *   DcBlock     ~10 Hz high-pass after asymmetric clipping */
#pragma once
#include "math.h"

namespace os {

struct LowPass1 {
    float a = 1.0f, y = 0.0f;
    void set(float fc, float fs) { a = 1.0f - exp2(-two_pi * fc / fs * 1.44269504f); if (a > 1.0f) a = 1.0f; }   /* exact pole */
    void set_fast(float fc, float fs) { float w = two_pi * fc / fs; a = w / (1.0f + w); }   /* no exp: fine below ~fs/10 */
    void reset() { y = 0.0f; }
    float tick(float x) { y += a * (x - y); return y; }
    float hp(float x) { float h = x - y; y += a * h; return h; }
};

struct HighPass1 {
    float a = 0.0f, x1 = 0.0f, y1 = 0.0f;
    void set(float fc, float fs) { float rc = 1.0f / (two_pi * fc); a = rc / (rc + 1.0f / fs); }
    void reset() { x1 = y1 = 0.0f; }
    float tick(float x) { float y = a * (y1 + x - x1); x1 = x; y1 = y; return y; }
};

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;                 /* y = b0 x + d1; a1, a2 already negated */
    float d1 = 0, d2 = 0;
    void reset() { d1 = d2 = 0.0f; }
    float tick(float x)
    {
        float y = b0 * x + d1;
        d1 = b1 * x + d2 + a1 * y;
        d2 = b2 * x + a2 * y;
        return y;
    }
    void run(float *x, int n) { for (int i = 0; i < n; i++) x[i] = tick(x[i]); }

    void lowpass(float f, float q, float fs) { pass(f, q, fs, 0); }
    void highpass(float f, float q, float fs) { pass(f, q, fs, 1); }
    void bandpass(float f, float q, float fs) { pass(f, q, fs, 2); }   /* 0 dB at f */
    void notch(float f, float q, float fs) { pass(f, q, fs, 3); }
    void allpass(float f, float q, float fs) { pass(f, q, fs, 4); }
    void peak(float f, float q, float db, float fs)
    {
        float A = pow10(db * 0.025f), w = w0(f, fs), al = sin(w) / (2.0f * q), c = cos(w);
        norm(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void low_shelf(float f, float db, float fs) { shelf(f, db, fs, false); }    /* slope 1 (Q 0.707) */
    void high_shelf(float f, float db, float fs) { shelf(f, db, fs, true); }
    void flat() { b0 = 1; b1 = b2 = a1 = a2 = 0; }

private:
    static float w0(float f, float fs) { return two_pi * clamp(f, 1.0f, 0.49f * fs) / fs; }
    void norm(float B0, float B1, float B2, float A0, float A1, float A2)
    {
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = -A1 / A0; a2 = -A2 / A0;
    }
    void pass(float f, float q, float fs, int kind)
    {
        float w = w0(f, fs), c = cos(w), al = sin(w) * (0.5f / q);
        switch (kind) {
        case 0: norm((1 - c) * 0.5f, 1 - c, (1 - c) * 0.5f, 1 + al, -2 * c, 1 - al); break;
        case 1: norm((1 + c) * 0.5f, -(1 + c), (1 + c) * 0.5f, 1 + al, -2 * c, 1 - al); break;
        case 2: norm(al, 0, -al, 1 + al, -2 * c, 1 - al); break;
        case 3: norm(1, -2 * c, 1, 1 + al, -2 * c, 1 - al); break;
        default: norm(1 - al, -2 * c, 1 + al, 1 + al, -2 * c, 1 - al); break;
        }
    }
    void shelf(float f, float db, float fs, bool high)
    {
        float A = pow10(db * 0.025f), w = w0(f, fs), c = cos(w), s = 2.0f * sqrt(A) * sin(w) * 0.70710678f;
        if (!high)
            norm(A * ((A + 1) - (A - 1) * c + s), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - s),
                 (A + 1) + (A - 1) * c + s, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - s);
        else
            norm(A * ((A + 1) + (A - 1) * c + s), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - s),
                 (A + 1) - (A - 1) * c + s, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - s);
    }
};

/* Zavalishin's topology-preserving state-variable filter. set() costs a tan: per block, or per sample for an
 * envelope filter that sweeps fast. res 0..1 (1/Q from 2 down to 0.1). */
struct Svf {
    float g = 0, k = 2, a1 = 1, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
    float low = 0, band = 0, high = 0;                             /* after tick() */
    void set(float fc, float res, float fs)
    {
        g = tan(pi * clamp(fc, 10.0f, 0.45f * fs) / fs);
        k = 2.0f - 1.9f * clamp(res, 0.0f, 1.0f);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void reset() { ic1 = ic2 = 0.0f; }
    void tick(float x)
    {
        float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        low = v2; band = v1; high = x - k * v1 - v2;
    }
};

struct Allpass1 {
    float a = 0, z = 0;
    void set(float fc, float fs) { a = coef(fc, fs); }
    static float coef(float fc, float fs) { float t = tan(pi * clamp(fc, 20.0f, 0.45f * fs) / fs); return (t - 1.0f) / (t + 1.0f); }
    void reset() { z = 0.0f; }
    float tick(float x) { float y = a * x + z; z = x - a * y; return y; }
    float tick(float x, float coef_now) { float y = coef_now * x + z; z = x - coef_now * y; return y; }
};

struct DcBlock {
    float a = 0.99869f, x1 = 0, y1 = 0;                            /* ~10 Hz at 48 kHz */
    void set(float fc, float fs) { a = 1.0f - two_pi * fc / fs; }
    void reset() { x1 = y1 = 0.0f; }
    float tick(float x) { float y = x - x1 + a * y1; x1 = x; y1 = y; return y; }
};

} // namespace os
