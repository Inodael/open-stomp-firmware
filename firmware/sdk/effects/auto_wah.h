/* Auto Wah: DaisySP's envelope-following wah (daisysp::Autowah) as an Open Stomp effect: an example of using
 * DaisySP in an effect (os/daisy.h). */
#pragma once
#include "../os/osfx.h"
#include "../os/daisy.h"

struct AutoWah : os::Effect<AutoWah> {
    static constexpr os::Info info = os::Info{"Auto Wah", os::Kind::Drive}.id("sdk.auto-wah").author("Open Stomp");
    os::Knob wah_amount{"Wah", 0.0f, 1.0f, 0.6f};
    os::Knob mix{"Mix", 0.0f, 1.0f, 1.0f, os::Unit::Percent};
    os::Knob level{"Level", 0.0f, 1.0f, 0.5f};

    daisysp::Autowah wah;

    void init(os::Host &) { wah.Init(fs()); }
    void knobs_changed()
    {
        wah.SetWah(wah_amount);
        wah.SetDryWet(mix * 100.0f);
        wah.SetLevel(level);
    }
    float sample(float x) { return wah.Process(x); }
};
OS_EFFECT(AutoWah)
