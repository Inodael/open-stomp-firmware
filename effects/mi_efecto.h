#pragma once
#include "os/osfx.h"
#include "os/math.h"
#include "os/mod.h"

struct DropShift : os::Effect<DropShift> {
    static constexpr os::Info info = os::Info{"Drop Shift", os::Kind::Mod}
        .id("local.drop-shift")
        .author("Local")
        .version(2);

    // Rango -12 a +12; sin taper extraño.
    os::Knob semitones{"Semi", -12.0f, 12.0f, 0.0f, os::Unit::None};
    os::Knob low_mode{"Low", 0.0f, 1.0f, 0.0f, os::Unit::Percent};

    static constexpr int BUF_SIZE = 2048;
    static constexpr int BUF_MASK = BUF_SIZE - 1;

    float buf[BUF_SIZE]{};
    int write_idx = 0;

    os::Smooth semi_smooth;
    float phase = 0.0f;
    float ratio = 1.0f;
    float window_samples = 1024.0f;
    int active_semi = 0;

    // Filtro paso-bajo simple de 1 polo para quitar aspereza del desplazamiento
    float lp_state = 0.0f;

    static inline float clampf(float v, float lo, float hi) {
        return (v < lo) ? lo : (v > hi) ? hi : v;
    }

    inline float read_lin(float delay_samples) const {
        float d = clampf(delay_samples, 2.0f, static_cast<float>(BUF_SIZE - 4));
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
        active_semi = 0;
        ratio = 1.0f;
        lp_state = 0.0f;
        semi_smooth.reset();
    }

    void knobs_changed() {
        float low = clampf(static_cast<float>(low_mode), 0.0f, 1.0f);
        window_samples = 640.0f + low * 896.0f;
    }

    void block() {
        // Cuantiza a semitonos enteros en cada bloque para evitar "tramos" raros
        float raw = clampf(static_cast<float>(semitones), -12.0f, 12.0f);
        int target_semi = (raw >= 0.0f) ? static_cast<int>(raw + 0.5f) : static_cast<int>(raw - 0.5f);
        target_semi = (target_semi < -12) ? -12 : (target_semi > 12) ? 12 : target_semi;

        semi_smooth.to(static_cast<float>(target_semi));

        if (target_semi != active_semi) {
            active_semi = target_semi;
            ratio = (active_semi == 0) ? 1.0f : os::exp2(static_cast<float>(active_semi) / 12.0f);
        }
    }

    float sample(float x) {
        buf[write_idx] = x;

        if (active_semi == 0) {
            write_idx = (write_idx + 1) & BUF_MASK;
            return x;
        }

        float win = clampf(window_samples, 64.0f, static_cast<float>(BUF_SIZE - 64));
        float inc = (1.0f - ratio) / win;

        phase += inc;
        while (phase >= 1.0f) phase -= 1.0f;
        while (phase < 0.0f)  phase += 1.0f;

        float p1 = phase;
        float p2 = phase + 0.5f;
        if (p2 >= 1.0f) p2 -= 1.0f;

        float d1 = 8.0f + p1 * win;
        float d2 = 8.0f + p2 * win;

        float y1 = read_lin(d1);
        float y2 = read_lin(d2);

        // Ventana de coseno raised-cosine aproximada (más limpia que lineal)
        float w1 = 0.5f * (1.0f - os::cos(6.2831853f * p1));
        float w2 = 0.5f * (1.0f - os::cos(6.2831853f * p2));
        float wsum = w1 + w2;
        if (wsum > 1e-5f) {
            w1 /= wsum;
            w2 /= wsum;
        }

        float wet = y1 * w1 + y2 * w2;

        // Suavizado ligero de agudos para reducir el "zumbido" por encima
        const float alpha = 0.35f;
        lp_state += alpha * (wet - lp_state);

        write_idx = (write_idx + 1) & BUF_MASK;
        return lp_state;
    }
};

OS_EFFECT(DropShift)
