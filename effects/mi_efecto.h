#pragma once
#include "os/osfx.h"
#include "os/math.h"
#include "os/mod.h"

struct DropShift : os::Effect<DropShift> {
    static constexpr os::Info info = os::Info{"Drop Shift", os::Kind::Mod}
        .id("local.drop-shift")
        .author("Local")
        .version(1)
        .ring_out();

    // Sin Mix: siempre 100 % wet.
    os::Knob semitones{"Semi", -12.0f, 12.0f, 0.0f, os::Unit::None};
    os::Knob low_mode{"Low", 0.0f, 1.0f, 0.0f, os::Unit::Percent};

    static constexpr int BUF_SIZE = 4096;
    static constexpr int BUF_MASK = BUF_SIZE - 1;

    float buf[BUF_SIZE]{};
    int write_idx = 0;

    os::Smooth semi_smooth;
    float phase = 0.0f;
    float ratio = 1.0f;
    float window_samples = 1024.0f;
    int last_semi = 0;

    static inline float clampf(float v, float lo, float hi) {
        return (v < lo) ? lo : (v > hi) ? hi : v;
    }

    inline float read_lin(float delay_samples) const {
        float d = clampf(delay_samples, 1.0f, static_cast<float>(BUF_SIZE - 4));
        float pos = static_cast<float>(write_idx) - d;
        while (pos < 0.0f) pos += static_cast<float>(BUF_SIZE);

        int i0 = static_cast<int>(pos) & BUF_MASK;
        int i1 = (i0 + 1) & BUF_MASK;
        float frac = pos - static_cast<float>(static_cast<int>(pos));
        return buf[i0] + frac * (buf[i1] - buf[i0]);
    }

    void init(os::Host &) {
        reset();
    }

    void reset() {
        for (int i = 0; i < BUF_SIZE; ++i) buf[i] = 0.0f;
        write_idx = 0;
        phase = 0.0f;
        ratio = 1.0f;
        last_semi = 0;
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

        float low = clampf(static_cast<float>(low_mode), 0.0f, 1.0f);
        window_samples = 768.0f + low * 768.0f;
    }

    void block() {
        // os::Smooth::to() devuelve void en tu SDK: se invoca sin asignar su retorno.
        semi_smooth.to(static_cast<float>(semitones));
    }

    float sample(float x) {
        buf[write_idx] = x;

        float win = clampf(window_samples, 64.0f, static_cast<float>(BUF_SIZE - 64));
        float inc = (1.0f - ratio) / win;

        phase += inc;
        while (phase >= 1.0f) phase -= 1.0f;
        while (phase < 0.0f)  phase += 1.0f;

        float p1 = phase;
        float p2 = phase + 0.5f;
        if (p2 >= 1.0f) p2 -= 1.0f;

        float d1 = 16.0f + p1 * win;
        float d2 = 16.0f + p2 * win;

        float y1 = read_lin(d1);
        float y2 = read_lin(d2);

        float w1 = (p1 < 0.5f) ? (p1 * 2.0f) : ((1.0f - p1) * 2.0f);
        float w2 = 1.0f - w1;

        write_idx = (write_idx + 1) & BUF_MASK;
        return y1 * w1 + y2 * w2;
    }
};

OS_EFFECT(DropShift)
