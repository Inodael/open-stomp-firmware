/* Rodent: a distortion scripted from the classic LM308 op-amp distortion circuit, part by part, as an example of
 * writing an effect from a schematic with the SDK. Volts throughout (1.0 = 1 V).
 *
 *   gain stage   a non-inverting op-amp: gain 1 + Rdist / Z, where Z is two RC legs to ground (47 R + 2.2 uF and
 *                560 R + 4.7 uF): each leg passes current above its corner, so the gain rises with frequency.
 *                100 pF across Rdist, and the op-amp's gain-bandwidth (about 1 MHz) shared out by the gain, close
 *                the top end: at full distortion the bandwidth is under 500 Hz, the circuit's famous roll-off.
 *   the op-amp   slews at 0.3 V/us (the LM308's slow edges are much of the sound) and swings about +-4 V on 9 V
 *   clipping     1 k into two silicon diodes to ground (solved exactly: os::DiodeClipper)
 *   filter       a passive low-pass: 1.5 k + the Filter pot (100 k) into 3.3 nF: 32 kHz down to 475 Hz
 *   volume       an audio-taper pot
 *
 * The non-linear parts run at 4x. Not a measured model: a starting point to compare with a real pedal
 * (tools/osfx.py compare ... --fit). */
#pragma once
#include "../os/osfx.h"

struct Rodent : os::Effect<Rodent> {
    static constexpr os::Info info = os::Info{"Rodent", os::Kind::Drive}.id("sdk.rodent").author("Open Stomp");
    os::Knob distortion{"Distortion", 0.0f, 1.0f, 0.5f};
    os::Knob filter{"Filter", 0.0f, 1.0f, 0.4f};
    os::Knob volume{"Volume", 0.0f, 1.0f, 0.5f};

    os::LowPass1 leg1, leg2, feedback_cap, bandwidth, tone;    /* (legs: their high parts are the currents) */
    os::Oversample4 up;
    os::Slew slew;
    os::DiodeClipper diodes;
    os::DcBlock dc;
    os::Smooth rdist, out;

    void init(os::Host &)
    {
        leg1.set(os::rc_hz(47.0f, 2.2e-6f), fs());             /* 1.5 kHz */
        leg2.set(os::rc_hz(560.0f, 4.7e-6f), fs());            /* 60 Hz */
        up.init();
        slew.set(0.3f, 4.0f * fs());
        diodes.set(1000.0f, os::diode::Si);
    }
    void reset()                                               /* (switched on again: all but the diode table) */
    {
        leg1.reset(); leg2.reset(); feedback_cap.reset(); bandwidth.reset(); tone.reset(); dc.reset();
        up.reset(); slew.reset(); rdist.reset(); out.reset();
    }
    void knobs_changed()
    {
        float r = 100.0f + 100e3f * os::taper_audio(distortion);   /* the pot, and a little left at zero */
        rdist.to(r);
        feedback_cap.set(os::clamp(os::rc_hz(r, 100e-12f), 20.0f, 0.45f * fs()), fs());
        bandwidth.set(os::clamp(1.0e6f / (1.0f + r / 47.0f), 20.0f, 0.45f * fs()), fs());
        tone.set(os::clamp(os::rc_hz(1500.0f + 100e3f * os::taper_audio(filter), 3.3e-9f), 20.0f, 0.45f * fs()), fs());
        out.to(1.5f * os::taper_audio(volume));
    }
    void block() { rdist.glide(glide_k()); out.glide(glide_k()); }
    void run(const float *x, float *y, int n)
    {
        float w[os::MAX_BLOCK];
        for (int i = 0; i < n; i++) {
            float v = x[i];
            float current = leg1.hp(v) * (1.0f / 47.0f) + leg2.hp(v) * (1.0f / 560.0f);   /* amps per volt */
            float boost = feedback_cap.tick(rdist.at(frac(i)) * current);
            w[i] = bandwidth.tick(v + boost);
        }
        os::Slew &s = slew;
        const os::DiodeClipper &d = diodes;
        up.run(w, n, [&s, &d](float v) { return d.tick(4.0f * os::sat(s.tick(v) * 0.25f)); });
        for (int i = 0; i < n; i++) y[i] = tone.tick(dc.tick(w[i])) * out.at(frac(i));
    }
};
OS_EFFECT(Rodent)
