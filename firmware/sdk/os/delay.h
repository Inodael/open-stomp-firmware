/* Open Stomp effect SDK: delay lines. Their memory comes from Host::alloc (SDRAM on the pedal), in init().
 *
 *   Ring        a power-of-two ring: push the newest sample, read d samples back (fractional: linear; cubic())
 *   DelayLine   a fixed length (any), with taps: comb filters, all-pass diffusers, reverb tanks
 *   Comb        a feedback comb with a damped loop (Freeverb's)
 *   allpass()   a Schroeder all-pass on a DelayLine */
#pragma once
#include "core.h"
#include "math.h"

namespace os {

struct Ring {
    float *b = nullptr;
    uint32_t mask = 0, w = 0;
    /* n: at least the longest delay + 2 samples; rounded up to a power of two */
    bool init(Host &h, uint32_t n)
    {
        uint32_t p = 1;
        while (p < n) p <<= 1;
        b = h.alloc(p);
        mask = b ? p - 1 : 0;
        w = 0;
        return b != nullptr;
    }
    void clear() { for (uint32_t i = 0; i <= mask; i++) b[i] = 0.0f; }
    void push(float x) { b[w] = x; w = (w + 1) & mask; }
    float at(uint32_t d) const { return b[(w - d) & mask]; }       /* d >= 1: pushed d samples ago */
    float read(float d) const                                     /* d >= 1, linear */
    {
        uint32_t i = (uint32_t)d;
        float f = d - (float)i, a = b[(w - i) & mask], c = b[(w - i - 1) & mask];
        return a + (c - a) * f;
    }
    float cubic(float d) const                                    /* d >= 2, Catmull-Rom: brighter when it moves */
    {
        uint32_t i = (uint32_t)d;
        float f = d - (float)i;
        float y0 = b[(w - i + 1) & mask], y1 = b[(w - i) & mask], y2 = b[(w - i - 1) & mask], y3 = b[(w - i - 2) & mask];
        float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
};

struct DelayLine {
    float *b = nullptr;
    int n = 1, i = 0;
    bool init(Host &h, int len) { b = h.alloc((uint32_t)len); n = len; i = 0; return b != nullptr; }
    void clear() { for (int j = 0; j < n; j++) b[j] = 0.0f; }
    float out() const { return b[i]; }                            /* written n samples ago */
    void in(float x) { b[i] = x; if (++i >= n) i = 0; }
    float tap(int k) const { int j = i - k; if (j < 0) j += n; return b[j]; }   /* written k samples ago, 1..n */
    float tapf(float k) const { int ki = (int)k; float f = k - (float)ki; return tap(ki) + (tap(ki + 1) - tap(ki)) * f; }
};

inline float allpass(DelayLine &d, float x, float g)
{
    float z = d.out(), v = x + g * z;
    d.in(v);
    return z - g * v;
}

struct Comb {
    DelayLine d;
    float filt = 0.0f;
    bool init(Host &h, int len) { return d.init(h, len); }
    void clear() { d.clear(); filt = 0.0f; }
    float tick(float x, float feedback, float damp)
    {
        float y = d.out();
        filt = y * (1.0f - damp) + filt * damp;
        d.in(x + filt * feedback);
        return y;
    }
};

} // namespace os
