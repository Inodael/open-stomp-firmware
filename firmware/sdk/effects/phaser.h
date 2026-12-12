/* Phaser, on the SDK: the firmware's Phaser (Mod type 3, dsp/fx_types.h), rewritten. Six all-pass stages swept by a
 * sine from 150 Hz up to 4.5 octaves (Depth), with feedback; Mix blends up to half and half (the deepest notches). */
#pragma once
#include "../os/osfx.h"

struct Phaser : os::Effect<Phaser> {
    static constexpr os::Info info = os::Info{"Phaser", os::Kind::Mod}.id("sdk.phaser").author("Open Stomp");
    os::Knob rate{"Rate", 0.05f, 5.0f, 0.5f, os::Unit::Hz, os::Taper::Log};
    os::Knob depth{"Depth", 0.0f, 1.0f, 0.8f, os::Unit::Percent};
    os::Knob feedback{"Feedback", 0.0f, 0.9f, 0.4f, os::Unit::Percent};
    os::Knob mix{"Mix", 0.0f, 1.0f, 1.0f, os::Unit::Percent};

    os::Lfo lfo;
    os::Allpass1 stage[6];
    float c0 = 0, dc = 0, fb = 0, wet = 0, last = 0;

    static float sweep(float ph) { return 0.5f + 0.5f * os::sin(os::two_pi * ph); }   /* 0..1 */
    void block()
    {
        float oct = 4.5f * depth, s0 = sweep(lfo.ph);
        lfo.advance(rate, n(), fs());
        c0 = os::Allpass1::coef(150.0f * os::exp2(oct * s0), fs());
        dc = os::Allpass1::coef(150.0f * os::exp2(oct * sweep(lfo.ph)), fs()) - c0;   /* glides across the block */
        fb = feedback;
        wet = 0.5f * mix;
    }
    float sample(float x)
    {
        float a = c0 + dc * frac(), v = x + fb * last;
        for (os::Allpass1 &s : stage) v = s.tick(v, a);
        last = v;
        return x * (1.0f - wet) + v * wet;
    }
};
OS_EFFECT(Phaser)
