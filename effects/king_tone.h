/* King Tone: un canal del Analog Man King of Tone, a partir del esquema (los dos canales son iguales).
 * Voltios: 1.0 = 1 V. Cargalo en dos bloques para tener los dos. */
#pragma once
#include "os/osfx.h"

namespace kot {

/* filtro analogico (n0 + n1 s + n2 s2) / (d0 + d1 s + d2 s2), transformada bilineal */
inline void analog(os::Biquad &q, float n0, float n1, float n2, float d0, float d1, float d2, float fs)
{
    float k = 2.0f * fs, kk = k * k;
    float a0 = d0 + d1 * k + d2 * kk;
    q.b0 = (n0 + n1 * k + n2 * kk) / a0;
    q.b1 = (2.0f * n0 - 2.0f * n2 * kk) / a0;
    q.b2 = (n0 - n1 * k + n2 * kk) / a0;
    q.a1 = -(2.0f * d0 - 2.0f * d2 * kk) / a0;            /* (os::Biquad los guarda cambiados de signo) */
    q.a2 = -(d0 - d1 * k + d2 * kk) / a0;
}

}

static const char *const KT_MODE[] = {"Boost", "OD", "Dist"};
static const char *const KT_VOLTS[] = {"9V", "18V"};

struct KingTone : os::Effect<KingTone> {
    static constexpr os::Info info = os::Info{"King Tone", os::Kind::Drive}.id("me.king-tone").author("Inodael");

    os::Knob drive{"Drive", 0.0f, 1.0f, 0.5f};
    os::Knob tone{"Tone", 0.0f, 1.0f, 0.5f};
    os::Knob volume{"Volume", 0.0f, 1.0f, 0.5f};
    os::Knob presence{"Presence", 0.0f, 1.0f, 0.5f};   /* trimmer interior PRES (50k) */
    os::Knob mode{"Mode", KT_MODE, 3, 1};              /* los DIP: ninguno / D1-D4 / D5-D6 */
    os::Knob volts{"Supply", KT_VOLTS, 2, 0};

    static constexpr float R7 = 220000.0f, R8 = 6800.0f, RT = R7 + R8, UMAX = 16.0f;

    os::HighPass1 input, c5, dc;
    os::Biquad leg, tone_f;
    os::LowPass1 c2;
    os::Oversample4 up;
    os::Curve<1024> soft;                              /* realimentacion: 220k || (6k8 + 2+2 diodos) */
    os::DiodeClipper hard;                             /* 1k (R9) + D5/D6 */
    os::Smooth rf, gain2, out;

    void init(os::Host &)
    {
        input.set(16.0f, fs());                        /* C1 10n, R2 1M */
        dc.set(8.0f, fs());
        up.init();
        /* soft: 1S1588 en el original, como un 1N914; dos en serie en cada sentido */
        os::Diode d{os::diode::Si.is, os::diode::Si.n * 2.0f}, off{1.0e-20f, 2.0f};
        float last = 0.0f;
        soft.set(0.0f, UMAX, [&](float u) {
            last = os::diode_pair_solve(u, RT, d, off, last);
            return last + R8 * (u - last) / RT;
        });
        /* hard: MA856 en el original, aproximado como un diodo de umbral algo mas alto */
        hard.set(1000.0f, os::Diode{6.0e-11f, 1.75f});

        /* rama a masa: [R5 27k || (R4 33k + C3 10n)] en serie con C4 10n */
        const float r4 = 33000.0f, r5 = 27000.0f, c3 = 10.0e-9f, c4 = 10.0e-9f;
        kot::analog(leg, 0.0f, c4, c4 * c3 * (r4 + r5),
               1.0f, c3 * (r4 + r5) + c4 * r5, c4 * c3 * r5 * r4, fs());
    }
    void reset()
    {
        input.reset(); c5.reset(); dc.reset(); leg.reset(); tone_f.reset(); c2.reset();
        up.reset(); rf.reset(); gain2.reset(); out.reset();
    }
    void knobs_changed()
    {
        float g = drive;                               /* Gain 100k lineal: sube las dos etapas */
        float r1 = 10000.0f + g * 100000.0f;           /* R3 + pot */
        float ri = 10000.0f + (1.0f - g) * 100000.0f;  /* R6 + pot */
        rf.to(r1);
        gain2.to(R7 / ri);
        c2.set(os::clamp(os::rc_hz(r1, 100.0e-12f), 20.0f, 0.45f * fs()), fs());
        c5.set(os::rc_hz(ri, 100.0e-9f), fs());

        /* tono: pot 25k + C6 10n, R10 6k8, presencia (C7 10n + pot 50k), volumen de 100k como carga */
        float ra = (1.0f - tone) * 25000.0f + (mode.index() == 2 ? 1.0f : 1000.0f), rb = tone * 25000.0f + 1.0f;
        float rp = presence * 50000.0f + 1.0f;
        const float r10 = 6800.0f, gl = 1.0f / 100000.0f, c6 = 10.0e-9f, c7 = 10.0e-9f;
        float tb = c6 * rb, tab = c6 * (ra + rb), tp = c7 * rp;
        float n1 = gl * tp + c7, a = 1.0f + r10 * gl, a1 = tp + r10 * n1;
        kot::analog(tone_f, 1.0f, tp + tb, tp * tb,
               a + ra * gl, a * tab + a1 + ra * (n1 + gl * tb), a1 * tab + ra * n1 * tb, fs());
        out.to(2.5f * os::taper_audio(volume));
    }
    void block() { rf.glide(glide_k()); gain2.glide(glide_k()); out.glide(glide_k()); }

    void run(const float *x, float *y, int n)
    {
        float w[os::MAX_BLOCK];
        const float rail = volts.index() ? 7.8f : 3.4f;            /* salida maxima aproximada del JRC4580 */
        const int m = mode.index();
        for (int i = 0; i < n; i++) {
            float v = input.tick(x[i]);
            float v1 = os::clamp(v + c2.tick(rf.at(frac(i)) * leg.tick(v)), -rail, rail);
            w[i] = c5.tick(v1) * gain2.at(frac(i));                /* corriente de entrada x R7 */
        }
        const os::Curve<1024> &c = soft;
        const os::DiodeClipper &h = hard;
        up.run(w, n, [&](float u) {
            float a = u < 0.0f ? -u : u, v = a;
            if (m == 1) { v = c(a); if (a > UMAX) v += (a - UMAX) * (R8 / RT); }
            if (v > rail) v = rail;
            if (u < 0.0f) v = -v;
            return m == 2 ? h.tick(v) : v;
        });
        for (int i = 0; i < n; i++) y[i] = tone_f.tick(dc.tick(w[i])) * out.at(frac(i));
    }
};
OS_EFFECT(KingTone)
