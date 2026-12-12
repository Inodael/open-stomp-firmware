/* Chorus, on the SDK: the firmware's Chorus (Mod type 0, dsp/fx_types.h), rewritten. Two voices from one line,
 * read 8 ms +- 4 ms x depth by a sine LFO in opposite directions; the wet signal is high-passed at 120 Hz so the
 * low end stays solid. Stereo: the right side's voices ride a second LFO a quarter turn on; a mono block (sample(x))
 * is the left side alone. */
#pragma once
#include "../os/osfx.h"

struct Chorus : os::Effect<Chorus> {
    static constexpr os::Info info = os::Info{"Chorus", os::Kind::Mod}.id("sdk.chorus").author("Open Stomp")
                                         .warm(25).stereo();     /* (its line fills: 25 ms) */
    os::Knob rate{"Rate", 0.1f, 5.0f, 0.8f, os::Unit::Hz, os::Taper::Log};
    os::Knob depth{"Depth", 0.0f, 1.0f, 0.5f, os::Unit::Percent};
    os::Knob mix{"Mix", 0.0f, 1.0f, 0.5f, os::Unit::Percent};

    os::Ring line;
    os::Lfo lfo, lfo_r;
    os::HighPass1 low_cut, low_cut_r;
    float base = 0, range = 0, ph0 = 0;
    bool right_due = false;                                    /* (the right LFO: worked out by the first stereo sample) */

    void init(os::Host &h)
    {
        line.init(h, 2048);                                    /* 42 ms */
        low_cut.set(120.0f, fs());
        low_cut_r.set(120.0f, fs());
    }
    void block()
    {
        ph0 = lfo.ph;
        lfo.block(rate, n(), fs());
        right_due = true;
        base = 0.008f * fs();
        range = 0.004f * fs() * depth;
    }
    float sample(float x)
    {
        line.push(x);
        float s = lfo.next();
        float wet = low_cut.tick(0.5f * (line.read(base + range * s) + line.read(base - range * s)));
        return x + wet * mix;
    }
    void sample(float &l, float &r)                            /* stereo */
    {
        if (right_due) {                                       /* a quarter turn on from the left, however long it
                                                                  ran mono (a mono block skips this) */
            float q = ph0 + 0.25f;
            lfo_r.ph = q >= 1.0f ? q - 1.0f : q;
            lfo_r.block(rate, n(), fs());
            right_due = false;
        }
        line.push(0.5f * (l + r));
        float s = lfo.next(), c = lfo_r.next();
        float wl = low_cut.tick(0.5f * (line.read(base + range * s) + line.read(base - range * s)));
        float wr = low_cut_r.tick(0.5f * (line.read(base + range * c) + line.read(base - range * c)));
        l += wl * mix;
        r += wr * mix;
    }
};
OS_EFFECT(Chorus)
