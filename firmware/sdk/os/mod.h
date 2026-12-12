/* Open Stomp effect SDK: things that move.
 *
 *   Lfo        evaluated at the block's edges and joined by a straight line inside it (cheap, no steps):
 *              block(hz, n(), fs()) at the block's start, then next() once per sample
 *   Envelope   the playing level: a peak follower with attack and release
 *   Smooth     a value glided once per block toward a target, ramped across the samples (gains, mixes) */
#pragma once
#include "math.h"

namespace os {

enum class Wave : uint8_t { Sine, Triangle, Square, Saw };

struct Lfo {
    float ph = 0.0f;                     /* 0..1; set it for a phase offset (0.25: a quarter turn) */
    float a = 0.0f, d = 0.0f;
    int i = 0;
    Wave wave = Wave::Sine;
    static float shape(Wave w, float p)
    {
        switch (w) {
        case Wave::Triangle: return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
        case Wave::Square: return p < 0.5f ? 1.0f : -1.0f;               /* (the block-long ramp softens its edges) */
        case Wave::Saw: return 2.0f * p - 1.0f;
        default: return sin(two_pi * p);
        }
    }
    void advance(float hz, int n, float fs) { ph += hz * (float)n / fs; if (ph >= 1.0f) ph -= (float)(int)ph; }   /* (only the phase) */
    void block(float hz, int n, float fs)
    {
        float s0 = shape(wave, ph);
        advance(hz, n, fs);
        a = s0;
        d = (shape(wave, ph) - s0) / (float)n;
        i = 0;
    }
    float next() { return a + d * (float)(++i); }                  /* -1..1 */
    float now() const { return a + d * (float)i; }
};

struct Envelope {
    float env = 0.0f, ka = 1.0f, kr = 0.0f;
    void set(float attack_ms, float release_ms, float fs)
    {
        ka = 1.0f - exp2(-1.44269504f / (attack_ms * 0.001f * fs));
        kr = 1.0f - exp2(-1.44269504f / (release_ms * 0.001f * fs));
    }
    float tick(float x) { float v = abs(x); env += (v - env) * (v > env ? ka : kr); return env; }
};

struct Smooth {
    float cur = 0.0f, prev = 0.0f, target = 0.0f;
    bool started = false;
    Smooth() = default;
    explicit Smooth(float start) : cur(start), prev(start), target(start), started(true) {}   /* glides from start */
    void to(float t) { target = t; if (!started) { cur = prev = t; started = true; } }
    void glide(float k) { prev = cur; cur += (target - cur) * k; }  /* once per block: glide(glide_k()) */
    void reset() { started = false; }                              /* the next to() jumps there, as when new */
    float at(float f) const { return prev + (cur - prev) * f; }    /* f = frac(i) */
    operator float() const { return cur; }
};

} // namespace os
