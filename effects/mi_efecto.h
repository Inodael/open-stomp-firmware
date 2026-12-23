#pragma once
#include "os/osfx.h"
#include "os/math.h"
#include "os/delay.h"
#include "os/mod.h"

struct DropShift : os::Effect<DropShift> {
    static constexpr os::Info info = os::Info{"Drop Shift", os::Kind::Mod}
        .id("local.drop-shift")
        .author("Local")
        .version(1)
        .ring_out();

    // Sin os::Taper::Lin: se omite el taper (usa el por defecto del SDK)
    os::Knob semitones{"Semi", -12.0f, 12.0f, 0.0f, os::Unit::None};
    os::Knob low_mode{"Low", 0.0f, 1.0f, 0.0f, os::Unit::Percent};

    os::Ring ring;
    os::Smooth semi_smooth;

    float phase = 0.0f;
    float ratio = 1.0f;
    float window_samples = 1024.0f;
    int last_semi = 0;

    void init(os::Host &h) {
        // 4096 muestras en potencia de 2 (suficiente para ventana de desplazamiento)
        ring.init(h, 4096);
        phase = 0.0f;
        ratio = 1.0f;
        last_semi = 0;
        semi_smooth.reset();
    }

    void reset() {
        phase = 0.0f;
        semi_smooth.reset();
    }

    void knobs_changed() {
        float raw = static_cast<float>(semitones);
        int semi = (raw >= 0.0f) ? static_cast<int>(raw + 0.5f) : static_cast<int>(raw - 0.5f);
        if (semi < -12) semi = -12;
        if (semi > 12)  semi = 12;

        if (semi != last_semi) {
            last_semi = semi;
            ratio = os::exp2(static_cast<float>(semi) / 12.0f);
        }

        float low = static_cast<float>(low_mode);
        if (low < 0.0f) low = 0.0f;
        if (low > 1.0f) low = 1.0f;
        window_samples = 768.0f + low * 768.0f;
    }

    void block() {
        // Si tu versión de os::Smooth usa otro nombre distinto de to(),
        // revisa os/mod.h (en tu log ya vimos reset() y to()).
        float s = semi_smooth.to(static_cast<float>(semitones));
        ratio = os::exp2(s / 12.0f);
    }

    float sample(float x) {
        ring.write(x);

        float win = window_samples;
        if (win < 64.0f) win = 64.0f;

        float inc = (1.0f - ratio) / win;
        phase += inc;
        while (phase >= 1.0f) phase -= 1.0f;
        while (phase < 0.0f)  phase += 1.0f;

        float p1 = phase;
        float p2 = phase + 0.5f;
        if (p2 >= 1.0f) p2 -= 1.0f;

        float d1 = 16.0f + p1 * win;
        float d2 = 16.0f + p2 * win;

        float y1 = ring.read_lin(d1);
        float y2 = ring.read_lin(d2);

        float w1 = (p1 < 0.5f) ? (p1 * 2.0f) : ((1.0f - p1) * 2.0f);
        float w2 = 1.0f - w1;

        return y1 * w1 + y2 * w2;
    }
};

OS_EFFECT(DropShift)
