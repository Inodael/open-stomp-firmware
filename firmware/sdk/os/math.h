/* Open Stomp effect SDK: maths without libm (the firmware's own os_math.h: exp2, log2, sin, cos, pow10, db) and
 * small helpers. Accuracy of the core functions: harness/mathtest.cpp. */
#pragma once
#include "../../dsp/os_math.h"

namespace os {

constexpr float pi = 3.14159265358979f;
constexpr float two_pi = 6.28318531f;

using osm::exp2;
using osm::log2;
using osm::sin;
using osm::cos;
using osm::pow10;

inline float clamp(float v, float lo, float hi) { return !(v >= lo) ? lo : v > hi ? hi : v; }   /* (NaN -> lo) */
inline float lin(float k, float a, float b) { return a + (b - a) * k; }       /* k 0..1 -> a..b */
inline float exp_map(float k, float a, float b) { return a * exp2(k * log2(b / a)); }   /* k 0..1 -> a..b in ratios */
inline float db_to_gain(float db) { return pow10(db * 0.05f); }
inline float gain_to_db(float g) { return osm::db(g); }
inline float abs(float x) { return x < 0.0f ? -x : x; }
inline float sqrt(float x) { return __builtin_sqrtf(x); }                     /* (one instruction on the pedal) */
inline float tan(float x) { return sin(x) / cos(x); }
inline float frac(float x) { return x - (float)(int)x; }                      /* x >= 0 */

/* linear interpolation in a table of N points over 0..1 (a curve measured at a knob's 0, 1/4, ...) */
template <int N> inline float table(const float (&t)[N], float k)
{
    float x = clamp(k, 0.0f, 1.0f) * (float)(N - 1);
    int i = (int)x;
    if (i > N - 2) i = N - 2;
    return t[i] + (t[i + 1] - t[i]) * (x - (float)i);
}

/* pot tapers: a 0..1 knob as a real pot's resistance share. Audio (log) taper: 10 % at the middle (an "A" pot);
 * reverse audio: 90 % at the middle */
inline float taper_audio(float k) { k = clamp(k, 0.0f, 1.0f); return (exp2(6.64385619f * k) - 1.0f) * (1.0f / 99.0f); }
inline float taper_reverse(float k) { return 1.0f - taper_audio(1.0f - k); }

/* (an RC low-pass or high-pass corner, as on a schematic: ohms, farads) */
inline float rc_hz(float r, float c) { return 1.0f / (two_pi * r * c); }

/* ---- shapers --------------------------------------------------------------------------------------------------
 * sat         rational tanh-like curve, |y| < 1, slope 1 at 0 (cheap: 2 multiplies and a divide)
 * soft_clip   x - x^3/3 up to |x| = 1, then flat at 2/3 (a cubic soft clipper)
 * hard_clip   flat at +-1
 * knee_clip   straight to the knee t, then a soft bend toward 1 (t = 0: soft throughout; t -> 1: hard)
 * asym_clip   knee_clip with its own knee for each polarity and a lower ceiling for negative swings */
inline float sat(float x)
{
    x = x > 3.0f ? 3.0f : x < -3.0f ? -3.0f : x;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
inline float soft_clip(float x)
{
    if (x >= 1.0f) return 0.666666667f;
    if (x <= -1.0f) return -0.666666667f;
    return x - x * x * x * 0.333333333f;
}
inline float hard_clip(float x) { return x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x; }
inline float knee(float a, float t)                                           /* a >= 0 */
{
    if (a <= t) return a;
    float u = (a - t) / (1.0f - t);
    return t + (1.0f - t) * u / (1.0f + u);
}
inline float knee_clip(float x, float t) { return x >= 0.0f ? knee(x, t) : -knee(-x, t); }
inline float asym_clip(float x, float t_pos, float t_neg, float ceil_neg)
{
    return x >= 0.0f ? knee(x, t_pos) : -ceil_neg * knee(-x / ceil_neg, t_neg);
}

/* tempo: a note value's length in ms at bpm (Effect::bpm(): the tap or MIDI clock tempo) */
enum class Note : uint8_t { Whole, Half, DottedQuarter, Quarter, QuarterTriplet, DottedEighth, Eighth, EighthTriplet, Sixteenth };
inline float note_ms(float bpm, Note n)
{
    static const float beats[9] = {4.0f, 2.0f, 1.5f, 1.0f, 0.666666667f, 0.75f, 0.5f, 0.333333333f, 0.25f};
    return 60000.0f / (bpm > 1.0f ? bpm : 1.0f) * beats[(int)n];
}

/* white noise, -1..1 (a 32-bit LCG: cheap, fine for audio) */
struct Noise {
    uint32_t s = 22222u;
    float next() { s = s * 1664525u + 1013904223u; return (float)(int32_t)s * (1.0f / 2147483648.0f); }
};

} // namespace os
