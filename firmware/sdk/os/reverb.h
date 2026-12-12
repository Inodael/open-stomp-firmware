/* Open Stomp effect SDK: reverb parts. (Combs and Schroeder all-passes for diffusion: delay.h.)
 *
 *   hadamard<N>(v)     mixes N values (a power of two) so each feeds every other equally: the heart of a feedback
 *                      delay network. Unnormalised: scale by 1 / sqrt(N) (Fdn does).
 *   decay_gain()       the gain per pass of a line of len samples for a decay time (-60 dB) of t60 seconds
 *   Fdn<N, MOD>        N lines feeding back through a Hadamard mix, each damped (one shared low-pass) and scaled for
 *                      the decay time. Lines whose bit is set in MOD are read with a fractional, moving offset (a
 *                      slow wobble keeps a long tail from ringing metallic). tick(in, mod) per sample; z[j] are
 *                      the damped line outputs, for the effect to mix down. */
#pragma once
#include "delay.h"

namespace os {

template <int N> inline void hadamard(float *o)
{
    static_assert(N > 1 && (N & (N - 1)) == 0, "a power of two");
    for (int s = 1; s < N; s <<= 1)
        for (int j = 0; j < N; j += 2 * s)
            for (int q = j; q < j + s; q++) { float a = o[q], b = o[q + s]; o[q] = a + b; o[q + s] = a - b; }
}

inline float decay_gain(int len, float t60, float fs) { return exp2(-3.0f * 3.321928f * (float)len / (t60 * fs)); }

template <int N, uint32_t MOD = 0>
struct Fdn {
    static constexpr float NORM = N == 2 ? 0.70710678f : N == 4 ? 0.5f : N == 8 ? 0.35355339f : N == 16 ? 0.25f : 0.17677670f;
    DelayLine line[N];
    int len[N] = {};
    float g[N] = {}, z[N] = {};
    float damp = 1.0f;                                             /* the low-pass coefficient (1: no damping) */
    /* lens: each line's length in samples; extra: room for the wobble (MOD lines read up to len + extra) */
    bool init(Host &h, const int *lens, int extra = 0)
    {
        bool ok = true;
        for (int j = 0; j < N; j++) { len[j] = lens[j]; ok = line[j].init(h, lens[j] + extra) && ok; }
        return ok;
    }
    void decay(float t60, float fs) { for (int j = 0; j < N; j++) g[j] = decay_gain(len[j], t60, fs); }
    /* mod[j]: line j's offset in samples (only lines in MOD; nullptr when MOD is 0) */
    void tick(float in, const float *mod = nullptr)
    {
        float o[N];
        for (int j = 0; j < N; j++) {
            float r = (MOD >> j & 1u) ? line[j].tapf((float)len[j] + mod[j]) : line[j].tap(len[j]);
            z[j] += damp * (r - z[j]);
            o[j] = z[j] * g[j];
        }
        hadamard<N>(o);
        for (int j = 0; j < N; j++) line[j].in(in + o[j] * NORM);
    }
};

} // namespace os
