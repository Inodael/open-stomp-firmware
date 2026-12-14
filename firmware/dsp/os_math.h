/* Single-precision math for control-rate DSP code (no libm, no double precision): keeps the
 * firmware free of libc and runnable in the Unicorn emulator. Accuracy checked by
 * harness/mathtest.cpp against libm.
 * The core functions are plain C (osm_exp2, osm_sin, osm_log2: eq_design.h, which the app's C code includes, uses
 * them too, so the EQ curve on the screen and the EQ in the audio share one implementation); C++ code uses osm::. */
#pragma once
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
#define OSM_INLINE inline                          /* (C++: as osm:: always was, which GCC inlines by the same rules) */
#else
#define OSM_INLINE static inline
#endif

/* 2^x for |x| < 126: integer part into the exponent, fraction by a degree-6 polynomial. */
OSM_INLINE float osm_exp2(float x)
{
    if (x < -126.0f) return 0.0f;
    if (x > 126.0f) x = 126.0f;
    int32_t i = (int32_t)x;
    if ((float)i > x) i--;                         /* floor */
    float f = x - (float)i;                        /* 0 <= f < 1 */
    float p = 1.0f + f * (0.693147182f + f * (0.240226507f + f * (0.0555041087f +
              f * (0.00961812911f + f * (0.00133335581f + f * 0.000154035304f)))));
    uint32_t bits;
    memcpy(&bits, &p, 4);
    bits += (uint32_t)i << 23;
    float r;
    memcpy(&r, &bits, 4);
    return r;
}

/* sin for any x, via reduction to [-pi/2, pi/2] and a degree-11 odd polynomial. */
OSM_INLINE float osm_sin(float x)
{
    const float pi = 3.14159265358979f, two_pi = 6.28318531f, half_pi = 1.57079633f;
    int32_t k = (int32_t)(x / two_pi);
    x -= (float)k * two_pi;                        /* (-2pi, 2pi) */
    if (x > pi) x -= two_pi;
    if (x < -pi) x += two_pi;                      /* [-pi, pi] */
    if (x > half_pi) x = pi - x;
    if (x < -half_pi) x = -pi - x;                 /* [-pi/2, pi/2] */
    float x2 = x * x;
    return x * (1.0f + x2 * (-0.166666667f + x2 * (0.00833333333f + x2 * (-0.000198412698f +
           x2 * (2.75573192e-6f + x2 * -2.50521084e-8f)))));
}

/* log2(x) for x > 0 (0 or less: -126): exponent from the bits, mantissa m in [1, 2) by the atanh series in
 * t = (m - 1) / (m + 1), |t| <= 1/3, four terms. */
OSM_INLINE float osm_log2(float x)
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

#ifdef __cplusplus
namespace osm {

constexpr float PI = 3.14159265358979f;

inline float exp2(float x) { return osm_exp2(x); }
inline float pow10(float x) { return exp2(x * 3.32192809f); }
inline float sin(float x) { return osm_sin(x); }
inline float cos(float x) { return sin(x + 1.57079633f); }
inline float log2(float x) { return osm_log2(x); }
inline float db(float x) { return 6.02059991f * log2(x); }            /* 20 log10(x) */

} // namespace osm
#endif
