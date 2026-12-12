/* Hall, on the SDK: the firmware's Hall (Reverb type 1, dsp/fx_types.h), rewritten. A pre-delay, four all-pass
 * diffusers, then an 8-line feedback delay network (Hadamard mixing, damped, two lines wobbling slowly), decaying
 * in 0.8 .. 8 s. Stereo: the right side another orthogonal mix of the lines (a mono block: the left alone). */
#pragma once
#include "../os/osfx.h"

struct Hall : os::Effect<Hall> {
    static constexpr os::Info info = os::Info{"Hall", os::Kind::Reverb}.id("sdk.hall").author("Open Stomp").ring_out()
                                         .stereo();
    os::Knob decay{"Decay", 0.0f, 1.0f, 0.5f};
    os::Knob predelay{"Pre-delay", 0.0f, 99.0f, 20.0f, os::Unit::ms};
    os::Knob tone{"Tone", 0.0f, 1.0f, 0.5f};
    os::Knob mix{"Mix", 0.0f, 1.0f, 0.3f, os::Unit::Percent};

    static constexpr int LINES[8] = {1601, 1867, 2053, 2251, 2399, 2617, 2789, 3011}, DIFF[4] = {229, 173, 613, 449};
    os::DelayLine pre, diff[4];
    os::Fdn<8, 0b00100001> fdn;                                /* lines 0 and 5 wobble */
    os::Lfo wob1, wob2;
    os::Smooth t60, damp{0.3f};                                /* (glided again: long tails change gently) */
    int pd = 1;

    void init(os::Host &h)
    {
        pre.init(h, 4800);
        for (int i = 0; i < 4; i++) diff[i].init(h, DIFF[i]);
        fdn.init(h, LINES, 24);
        wob2.ph = 0.37f;
    }
    void block()
    {
        t60.to(0.8f * os::pow10(decay));                       /* 0.8 .. 8 s */
        t60.glide(glide_k());
        fdn.decay(t60, fs());
        os::LowPass1 lp;
        lp.set_fast(1500.0f * os::exp2(3.0f * tone), fs());
        damp.to(lp.a);
        damp.glide(glide_k());
        fdn.damp = damp;
        pd = (int)(predelay * 0.001f * fs()) + 1;
        wob1.block(0.6f, n(), fs());
        wob2.block(0.83f, n(), fs());
    }
    float sample(float in)
    {
        float level = ramp(mix);
        tick(in);
        const float *z = fdn.z;
        return (z[0] - z[1] + z[2] - z[3] + z[4] - z[5] + z[6] - z[7]) * 0.45f * level;
    }
    void sample(float &l, float &r)                            /* stereo: in from both, each side its own mix */
    {
        float level = ramp(mix);
        tick(0.5f * (l + r));
        const float *z = fdn.z;
        l = (z[0] - z[1] + z[2] - z[3] + z[4] - z[5] + z[6] - z[7]) * 0.45f * level;
        r = (z[0] + z[1] - z[2] - z[3] + z[4] + z[5] - z[6] - z[7]) * 0.45f * level;
    }
    void tick(float in)
    {
        pre.in(in);
        float x = pre.tap(pd) * 0.35f;
        x = os::allpass(diff[0], x, 0.7f); x = os::allpass(diff[1], x, 0.7f);
        x = os::allpass(diff[2], x, 0.6f); x = os::allpass(diff[3], x, 0.6f);
        float mod[8];
        mod[0] = 8.0f * wob1.next();
        mod[5] = 8.0f * wob2.next();
        fdn.tick(x, mod);
    }
};
OS_EFFECT(Hall)
