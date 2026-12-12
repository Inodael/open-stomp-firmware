/* Red Drive, on the SDK: the firmware's Red Drive (OD/FX type 6, dsp/od_fx.h), rewritten. A mid-hump overdrive:
 * the lows are thinned before the gain, an op-amp's bandwidth rounds the top, then a soft symmetric clip at 4x
 * oversampling, a tone low-pass sweeping 700 Hz .. 6.9 kHz and the level, compensated so the level knob at noon
 * matches bypass at any drive. */
#pragma once
#include "../os/osfx.h"

struct RedDrive : os::Effect<RedDrive> {
    static constexpr os::Info info = os::Info{"Red Drive", os::Kind::Drive}.id("sdk.red-drive").author("Open Stomp");
    os::Knob drive{"Drive", 0.0f, 1.0f, 0.5f};
    os::Knob tone{"Tone", 0.0f, 1.0f, 0.5f};
    os::Knob level{"Level", 0.0f, 1.0f, 0.5f};

    /* dB to add at drive 0, 1/4, 1/2, 3/4, 1 (measured: tools/od_check.py --calibrate) */
    static constexpr float LOUDNESS[5] = {2.38f, -4.95f, -10.62f, -14.53f, -16.93f};

    os::LowPass1 thin, opamp;
    os::Oversample4 up;
    os::DcBlock dc;
    os::Biquad tone_lp;
    os::Smooth gain, out;

    void init(os::Host &)
    {
        thin.set(700.0f, fs());
        opamp.set(6000.0f, fs());
        up.init();
    }
    void knobs_changed()
    {
        gain.to(os::db_to_gain(os::lin(drive, 8.0f, 42.0f)));
        tone_lp.lowpass(700.0f * os::exp2(tone * 3.3f), 0.70710678f, fs());
        out.to(os::db_to_gain(os::lin(level, -15.0f, 15.0f) + os::table(LOUDNESS, drive)));
    }
    void block() { gain.glide(glide_k()); out.glide(glide_k()); }
    void run(const float *x, float *y, int n)
    {
        float w[os::MAX_BLOCK];
        for (int i = 0; i < n; i++) {
            float v = x[i] - 0.75f * thin.tick(x[i]);          /* keeps a quarter of the lows */
            w[i] = opamp.tick(v * gain.at(frac(i)));
        }
        up.run(w, n, [](float s) { return os::knee_clip(s, 0.1f); });
        for (int i = 0; i < n; i++) y[i] = tone_lp.tick(dc.tick(w[i])) * out.at(frac(i));
    }
};
OS_EFFECT(RedDrive)
