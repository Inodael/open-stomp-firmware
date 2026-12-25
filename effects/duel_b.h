/* Duel B: canal B del King Tone Duellist (tipo Bluesbreaker), a partir del trazado v1.0 de Aion FX,
 * con los interruptores laterales de la V2 (Distortion y clipping simetrico). Voltios: 1.0 = 1 V. */
#pragma once
#include "os/osfx.h"

namespace duel {

/* BA282 aproximado (unos 0,8 V a pocos mA). No es un modelo medido. */
constexpr float IS = 6.0e-11f, NF = 1.75f;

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

static const char *const DB_EQ[] = {"Fat", "Stock", "Glass"};
static const char *const DB_CLIP[] = {"Asym", "Sym"};
static const char *const DB_MODE[] = {"OD", "Dist"};
static const char *const DB_VOLTS[] = {"9V", "18V"};

struct DuelB : os::Effect<DuelB> {
    static constexpr os::Info info = os::Info{"Duel B", os::Kind::Drive}.id("me.duel-b").author("Inodael");

    os::Knob drive{"Drive", 0.0f, 1.0f, 0.5f};
    os::Knob tone{"Tone", 0.0f, 1.0f, 0.5f};
    os::Knob volume{"Volume", 0.0f, 1.0f, 0.5f};
    os::Knob eq{"EQ", DB_EQ, 3, 1};
    os::Knob clip{"Clip", DB_CLIP, 2, 0};
    os::Knob mode{"Mode", DB_MODE, 2, 0};
    os::Knob volts{"Supply", DB_VOLTS, 2, 0};

    static constexpr float R18 = 220000.0f, R19 = 5600.0f, RT = R18 + R19, UMAX = 16.0f;

    os::HighPass1 input, c18, dc;
    os::Biquad leg, tone_f;
    os::LowPass1 glass, c13;
    os::Oversample4 up;
    os::Curve<1024> d2, d3;                            /* caida en R19 + 2 o 3 diodos, segun la corriente */
    os::DiodeClipper hard;
    os::Smooth rf, gain2, out;

    static void table(os::Curve<1024> &c, float diodes)
    {
        os::Diode d{duel::IS, duel::NF * diodes}, off{1.0e-20f, 2.0f};
        float last = 0.0f;
        c.set(0.0f, UMAX, [&](float u) {
            last = os::diode_pair_solve(u, RT, d, off, last);
            return last + R19 * (u - last) / RT;       /* tension total de la realimentacion */
        });
    }
    void init(os::Host &)
    {
        input.set(16.0f, fs());                        /* C12 10n, R12 1M */
        dc.set(8.0f, fs());
        up.init();
        table(d2, 2.0f);
        table(d3, 3.0f);
        hard.set(1000.0f, os::diode::Si);              /* D10 / D11 1N914 tras R20 1k */
    }
    void reset()
    {
        input.reset(); c18.reset(); dc.reset(); leg.reset(); tone_f.reset(); glass.reset(); c13.reset();
        up.reset(); rf.reset(); gain2.reset(); out.reset();
    }
    void knobs_changed()
    {
        int e = eq.index();
        /* rama a masa: [R15 28k7 || (R14 30k1 + C14 10n)] en serie con C15 10n (+ C16 15n en Fat) */
        const float r14 = 30100.0f, r15 = 28700.0f, c14 = 10.0e-9f, c15 = e == 0 ? 25.0e-9f : 10.0e-9f;
        duel::analog(leg, 0.0f, c15, c15 * c14 * (r14 + r15),
                     1.0f, c14 * (r14 + r15) + c15 * r15, c15 * c14 * r15 * r14, fs());
        glass.set(os::rc_hz(4700.0f, 4.7e-9f), fs());

        /* Drive 150k antilogaritmico: sube la ganancia de las dos etapas a la vez */
        float a = 1.0f - os::taper_audio(1.0f - drive);
        float r1 = 133000.0f + a * 150000.0f;
        float ri = 10000.0f + (1.0f - a) * 150000.0f;
        rf.to(r1);
        gain2.to(R18 / ri);
        c13.set(os::clamp(os::rc_hz(r1, 100.0e-12f), 20.0f, 0.45f * fs()), fs());
        c18.set(os::rc_hz(ri, 100.0e-9f), fs());

        /* tono: pot 25k + C20 10n, R21 9k53 + C21 10n, con el volumen de 100k como carga */
        float ra = (1.0f - tone) * 25000.0f + (mode.index() ? 1.0f : 1000.0f), rb = tone * 25000.0f + 1.0f;
        const float r21 = 9530.0f, rl = 100000.0f, c20 = 10.0e-9f, c21 = 10.0e-9f;
        float al = 1.0f + r21 / rl, gl = 1.0f / rl, tb = c20 * rb, tab = c20 * (ra + rb), t1 = c21 * r21;
        duel::analog(tone_f, 1.0f, tb, 0.0f,
                     al + ra * gl, al * tab + t1 + ra * (gl * tb + c21), t1 * tab + ra * c21 * tb, fs());
        out.to(0.93f * os::taper_audio(volume));
    }
    void block() { rf.glide(glide_k()); gain2.glide(glide_k()); out.glide(glide_k()); }

    void run(const float *x, float *y, int n)
    {
        float w[os::MAX_BLOCK];
        const float rail = volts.index() ? 7.8f : 3.4f;            /* salida maxima aproximada del RC4558 */
        const bool glass_on = eq.index() == 2, sym = clip.index() == 1, dist = mode.index() == 1;
        for (int i = 0; i < n; i++) {
            float v = input.tick(x[i]);
            float cur = leg.tick(v), g = glass.hp(v) * (1.0f / 4700.0f);
            if (glass_on) cur += g;
            float v1 = os::clamp(v + c13.tick(rf.at(frac(i)) * cur), -rail, rail);
            w[i] = c18.tick(v1) * gain2.at(frac(i));               /* corriente de entrada x R18 */
        }
        const os::Curve<1024> &neg = d2, &pos = sym ? d2 : d3;
        const float slope = R19 / RT;
        up.run(w, n, [&](float u) {
            float a = u < 0.0f ? -u : u;
            const os::Curve<1024> &c = u < 0.0f ? neg : pos;
            float v = c(a);
            if (a > UMAX) v += (a - UMAX) * slope;
            if (v > rail) v = rail;
            if (u < 0.0f) v = -v;
            return dist ? hard.tick(v) : v;
        });
        for (int i = 0; i < n; i++) y[i] = tone_f.tick(dc.tick(w[i])) * out.at(frac(i));
    }
};
OS_EFFECT(DuelB)
