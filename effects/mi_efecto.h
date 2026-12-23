#pragma once
#include "os/osfx.h"
#include "os/math.h"
#include "os/pitch.h"
#include "os/mod.h"

struct DropShift : os::Effect<DropShift> {
    static constexpr os::Info info = os::Info{"Drop Shift", os::Kind::Mod}
        .id("local.drop-shift")
        .author("Local")
        .version(1)
        .ring_out();

    // Sin Mix: siempre 100 % wet.
    // Semitonos de -12 a +12 (pasos de 1).
    os::Knob semitones{"Semi", -12.0f, 12.0f, 0.0f, os::Unit::None, os::Taper::Lin};
    // 0 = Guitarra (respuesta más rápida), 1 = Bajo (ventana más larga para graves).
    os::Knob low_mode{"Low", 0.0f, 1.0f, 0.0f, os::Unit::Percent, os::Taper::Lin};

    os::Shifter shifter;
    os::Smooth semi_smooth;
    int last_semi = 0;
    float ratio = 1.0f;

    void init(os::Host &h) {
        shifter.init(h, fs());
        semi_smooth.set_tc(0.015f, fs()); // ~15 ms para evitar clics al girar
        last_semi = 0;
        ratio = 1.0f;
        shifter.set_ratio(ratio);
    }

    void reset() {
        shifter.reset();
        semi_smooth.reset(static_cast<float>(semitones));
    }

    void knobs_changed() {
        int semi = static_cast<int>(os::math::round(static_cast<float>(semitones)));
        if (semi < -12) semi = -12;
        if (semi > 12)  semi = 12;

        if (semi != last_semi) {
            last_semi = semi;
            // ratio = 2^(semi / 12) usando os::math::exp2
            ratio = os::math::exp2(static_cast<float>(semi) / 12.0f);
        }

        // Si el SDK expone ajuste de ventana/tamaño en Shifter, conéctalo aquí;
        // si no, low_mode queda reservado para no romper la compilación.
        (void)low_mode;
    }

    void block() {
        float s = semi_smooth.next(static_cast<float>(semitones));
        float r = os::math::exp2(s / 12.0f);
        shifter.set_ratio(r);
    }

    float sample(float x) {
        // Siempre procesado (sin bypass interno en 0); el host gestiona On/Off.
        return shifter.process(x);
    }
};

OS_EFFECT(DropShift)
