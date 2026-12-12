/* Analog Delay, on the SDK: the firmware's Analog delay (Delay type 1, dsp/fx_types.h), rewritten. Each repeat
 * comes back darker (Tone sets how dark) and a little wobbly, and saturates on its way back into the line, so
 * high feedback swells and smears instead of running away. */
#pragma once
#include "../os/osfx.h"

struct AnalogDelay : os::Effect<AnalogDelay> {
    static constexpr os::Info info = os::Info{"Analog Delay", os::Kind::Delay}.id("sdk.analog-delay")
                                         .author("Open Stomp").ring_out();
    os::Knob time{"Time", 20.0f, 2000.0f, 400.0f, os::Unit::ms, os::Taper::Log, os::Glide::None};
    os::Knob feedback{"Feedback", 0.0f, 1.05f, 0.4f, os::Unit::Percent};
    os::Knob mix{"Mix", 0.0f, 1.0f, 0.4f, os::Unit::Percent};
    os::Knob tone{"Tone", 0.0f, 1.0f, 0.5f, os::Unit::Percent};

    os::Ring line;
    os::Lfo wobble;
    os::LowPass1 dark, loop_cut;
    float d = -1.0f, target = 0.0f, glide = 0.0f;              /* the delay in samples, gliding to the Time knob */
    float wobble_depth = 0.0f;                                 /* 0.4 ms */

    void init(os::Host &h)
    {
        line.init(h, 1u << 18);                                /* 5.4 s */
        loop_cut.set_fast(70.0f, fs());
        glide = 1.0f / (0.25f * fs());
        wobble_depth = 0.0004f * fs();
    }
    void block()
    {
        target = time * 0.001f * fs();
        if (d < 0.0f) d = target;
        dark.set_fast(700.0f * os::exp2(3.1f * tone), fs());
        wobble.block(0.4f, n(), fs());
    }
    float sample(float in)
    {
        float fb = ramp(feedback), level = ramp(mix);
        d += (target - d) * glide;                             /* (turning Time bends the pitch, like a BBD) */
        float wet = dark.tick(line.read(d + wobble_depth * (1.0f + wobble.next()) + 1.0f));
        line.push(os::sat(in + fb * loop_cut.hp(wet)));
        return wet * level;
    }
};
OS_EFFECT(AnalogDelay)
