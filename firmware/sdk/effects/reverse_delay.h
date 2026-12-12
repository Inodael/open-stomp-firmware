/* Reverse Delay, on the SDK: the firmware's Reverse delay (Delay type 4, dsp/fx_types.h), rewritten. Two heads
 * read the line backwards, each over twice the delay time, crossfaded so the turnarounds are never heard. */
#pragma once
#include "../os/osfx.h"

struct ReverseDelay : os::Effect<ReverseDelay> {
    static constexpr os::Info info = os::Info{"Reverse Delay", os::Kind::Delay}.id("sdk.reverse-delay")
                                         .author("Open Stomp").ring_out();
    os::Knob time{"Time", 20.0f, 2000.0f, 400.0f, os::Unit::ms, os::Taper::Log, os::Glide::None};
    os::Knob feedback{"Feedback", 0.0f, 0.95f, 0.3f, os::Unit::Percent};
    os::Knob mix{"Mix", 0.0f, 1.0f, 0.5f, os::Unit::Percent};

    os::Ring line;
    os::Heads heads;
    float d = -1.0f, target = 0.0f, glide = 0.0f;

    void init(os::Host &h)
    {
        line.init(h, 1u << 18);                                /* 2 x 2 s back, and more */
        glide = 1.0f / (0.25f * fs());
    }
    void block()
    {
        target = time * 0.001f * fs();
        if (d < 0.0f) d = target;
    }
    float sample(float in)
    {
        float fb = ramp(feedback), level = ramp(mix);
        d += (target - d) * glide;
        heads.advance(1.0f / (d > 64.0f ? d : 64.0f));
        float w1 = os::Heads::window(heads.p), w2 = 1.0f - w1;
        float e = line.read(2.0f + 2.0f * d * heads.p) * w1 + line.read(2.0f + 2.0f * d * heads.second()) * w2;
        line.push(in + fb * e);
        return e * level;
    }
};
OS_EFFECT(ReverseDelay)
