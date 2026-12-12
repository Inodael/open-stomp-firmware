/* Detune, on the SDK: the firmware's Detune (Mod type 8, dsp/fx_types.h), rewritten. Two voices, one a few cents
 * up and one down, from pitch shifters on one line: the doubled, slightly out-of-tune sound of two players. */
#pragma once
#include "../os/osfx.h"

struct Detune : os::Effect<Detune> {
    static constexpr os::Info info = os::Info{"Detune", os::Kind::Mod}.id("sdk.detune").author("Open Stomp");
    os::Knob cents{"Detune", 0.0f, 30.0f, 10.0f, os::Unit::Cents};
    os::Knob mix{"Mix", 0.0f, 1.0f, 0.5f, os::Unit::Percent};

    os::Ring line;
    os::Shifter up, down;
    float g = 1.0f;

    void init(os::Host &h) { line.init(h, 2048); }
    void block()
    {
        float c = cents / 1200.0f;
        up.set(os::exp2(c));
        down.set(os::exp2(-c));
        g = 1.0f / (1.0f + 0.5f * mix);                        /* (the same loudness at any mix) */
    }
    float sample(float x)
    {
        line.push(x);
        return (x + mix * 0.5f * (up.tick(line) + down.tick(line))) * g;
    }
};
OS_EFFECT(Detune)
