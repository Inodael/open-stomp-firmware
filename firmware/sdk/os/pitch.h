/* Open Stomp effect SDK: two read heads crossfading through a delay line, half a turn apart, each faded in and out
 * by a triangle window so the jumps are never heard. The building block of pitch shifting (Shifter) and of reverse
 * delays (read the line backwards with Heads directly).
 *
 *   os::Shifter up;  up.set(os::exp2(1 / 12.0f));  ...  line.push(x); y = up.tick(line);   // a semitone up */
#pragma once
#include "delay.h"

namespace os {

struct Heads {
    float p = 0.0f;                                                /* the first head's place in its turn, 0..1 */
    void advance(float inc) { p += inc; if (p >= 1.0f) p -= 1.0f; }
    float second() const { return p + 0.5f >= 1.0f ? p - 0.5f : p + 0.5f; }
    static float window(float q) { float t = 2.0f * q - 1.0f; return 1.0f - (t < 0.0f ? -t : t); }   /* 0 at the ends */
};

/* pitch by ratio over a window of w samples (1024: 21 ms; longer is steadier but smears attacks). The line must
 * hold w + 4 samples.
 * Good for detuning and small intervals. The pitch wavers by up to fs (ratio - 1) / w Hz, depending on the input:
 * while the heads crossfade their phases slide past each other. That is 0.3 Hz at Detune's 10 cents but 47 Hz at
 * an octave up, so an octave effect needs heads aligned by correlation at each splice (not in the library yet). */
struct Shifter {
    Heads h;
    float w = 1024.0f, inc = 0.0f;
    bool up = true;
    void set(float ratio, float window = 1024.0f)
    {
        w = window;
        if (ratio != 1.0f) up = ratio > 1.0f;                     /* (at exactly 1 the heads stand still: keep the side) */
        inc = (up ? ratio - 1.0f : 1.0f - ratio) / w;
    }
    float tick(const Ring &r)
    {
        h.advance(inc);
        float p = h.p, q = h.second();
        float dp = up ? 2.0f + w * (1.0f - p) : 2.0f + w * p, dq = up ? 2.0f + w * (1.0f - q) : 2.0f + w * q;
        return r.read(dp) * Heads::window(p) + r.read(dq) * Heads::window(q);
    }
};

} // namespace os
