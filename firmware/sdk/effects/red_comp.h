/* Red Comp, on the SDK: the firmware's Red Comp (OD/FX type 1, dsp/od_fx.h), rewritten. A fast, firm compressor
 * (8:1, 4 dB knee, 3 ms attack, 250 ms release), a little dark like the pedal it's named after. Sensitivity lowers
 * the threshold and adds make-up gain to match. */
#pragma once
#include "../os/osfx.h"

struct RedComp : os::Effect<RedComp> {
    static constexpr os::Info info = os::Info{"Red Comp", os::Kind::Drive}.id("sdk.red-comp").author("Open Stomp");
    os::Knob output{"Output", 0.0f, 1.0f, 0.5f};
    os::Knob sensitivity{"Sensitivity", 0.0f, 1.0f, 0.5f};

    os::Compressor comp;
    os::LowPass1 dark;
    os::Smooth out;
    float peak_rel = 0.0f;
    bool primed = false;

    void init(os::Host &)
    {
        dark.set(7000.0f, fs());
        peak_rel = os::exp2(-1.44269504f / (0.14f * fs()));
    }
    void knobs_changed()
    {
        float thr = os::lin(sensitivity, -8.0f, -42.0f), ratio = 8.0f;
        comp.set(thr, ratio, 4.0f, 3.0f, 250.0f, -thr * (1.0f - 1.0f / ratio) * 0.55f, fs());
        out.to(os::db_to_gain(os::lin(output, -18.0f, 12.0f)));
    }
    void block() { out.glide(glide_k()); }
    void run(const float *x, float *y, int n)
    {
        if (!primed) {                                         /* start at the playing level, not at silence */
            float p = 0.0f;
            for (int i = 0; i < n; i++) { float a = os::abs(x[i]); p = a > p ? a : p * peak_rel; }
            comp.prime(p);
            primed = true;
        }
        for (int i = 0; i < n; i++) y[i] = dark.tick(x[i] * comp.gain(x[i])) * out.at(frac(i));
    }
};
OS_EFFECT(RedComp)
