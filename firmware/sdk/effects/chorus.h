/* Chorus, on the SDK: the firmware's Chorus (Mod type 0, dsp/fx_types.h), rewritten. Two voices from one line,
 * read 8 ms +- 4 ms x depth by a sine LFO in opposite directions; the wet signal is high-passed at 120 Hz so the
 * low end stays solid. */
#pragma once
#include "../os/osfx.h"

struct Chorus : os::Effect<Chorus> {
    static constexpr os::Info info = os::Info{"Chorus", os::Kind::Mod}.warm(25);   /* (its line fills: 25 ms) */
    os::Knob rate{"Rate", 0.1f, 5.0f, 0.8f, os::Unit::Hz, os::Taper::Log};
    os::Knob depth{"Depth", 0.0f, 1.0f, 0.5f, os::Unit::Percent};
    os::Knob mix{"Mix", 0.0f, 1.0f, 0.5f, os::Unit::Percent};

    os::Ring line;
    os::Lfo lfo;
    os::HighPass1 low_cut;
    float base = 0, range = 0;

    void init(os::Host &h)
    {
        line.init(h, 2048);                                    /* 42 ms */
        low_cut.set(120.0f, fs());
    }
    void block()
    {
        lfo.block(rate, n(), fs());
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
};
OS_EFFECT(Chorus)
