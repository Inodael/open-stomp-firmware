/* Duel A: canal A del King Tone Duellist (tipo Tube Screamer), a partir del trazado v1.0 de Aion FX,
 * con los interruptores laterales de la V2 (Warmth y clipping simetrico). Voltios: 1.0 = 1 V. */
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

static const char *const DA_EQ[] = {"Fat", "Stock", "Glass"};
static const char *const DA_CLIP[] = {"Asym", "Sym"};
static const char *const DA_WARM[] = {"Off", "On"};

struct DuelA : os::Effect<DuelA> {
    static constexpr os::Info info = os::Info{"Duel A", os::Kind::Drive}.id("me.duel-a").author("Inodael");

    os::Knob drive{"Drive", 0.0f, 1.0f, 0.5f};
    os::Knob tone{"Tone", 0.0f, 1.0f, 0.5f};
    os::Knob volume{"Volume", 0.0f, 1.0f, 0.5f};
    os::Knob eq{"EQ", DA_EQ, 3, 1};
    os::Knob clip{"Clip", DA_CLIP, 2, 0};
    os::Knob warmth{"Warmth", DA_WARM, 2, 0};

    static constexpr float R0 = 47000.0f;              /* resistencia con la que se calculan las tablas */

    os::HighPass1 input;
    os::LowPass1 leg, fat;                             /* ramas a masa del operacional (parte alta = corriente) */
    os::Biquad tone_f;
    os::Oversample4 up;
    os::Curve<1024> d1, d2;                            /* 1 y 2 diodos en serie */
    os::Smooth rf, out;
    float vf = 0.0f, g_leg = 1.0f / 4700.0f, g_fat = 0.0f, s1 = 0.0f, s2 = 0.0f;
    int last_eq = -1;

    static void table(os::Curve<1024> &c, float diodes)
    {
        os::Diode d{duel::IS, duel::NF * diodes}, off{1.0e-20f, 2.0f};
        float last = 0.0f;
        c.set(-1.0f, 31.0f, [&](float u) { return last = os::diode_pair_solve(u, R0, d, off, last); });
    }
    void init(os::Host &)
    {
        input.set(7.2f, fs());                         /* C1 22n, R1 1M */
        up.init();
        table(d1, 1.0f);
        table(d2, 2.0f);
    }
    void reset()
    {
        input.reset(); leg.reset(); fat.reset(); tone_f.reset(); up.reset(); rf.reset(); out.reset();
        vf = 0.0f;
        last_eq = -1;
    }
    void knobs_changed()
    {
        float fs4 = 4.0f * fs();
        int e = eq.index();
        if (e != last_eq) {
            last_eq = e;
            float r = e == 2 ? 1939.0f : 4700.0f;      /* Glass: R3 4k7 en paralelo con R4 3k3 */
            g_leg = 1.0f / r;
            g_fat = e == 0 ? 1.0f / 20000.0f : 0.0f;   /* Fat: anade R5 20k + C4 100n */
            leg.set(os::rc_hz(r, 47.0e-9f), fs4);
            fat.set(os::rc_hz(20000.0f, 100.0e-9f), fs4);
        }
        float r = 47000.0f + 1.0e6f * os::taper_audio(drive);      /* R2 + Drive 1MA */
        rf.to(r);

        /* tono tipo TS: R6 1k, C6 220n (+ C7 con Warmth), R8 10k, pot 20k con R7 220R + C9 220n, R9 1k */
        float t = tone, rl = t * 20000.0f + 1.0f, rr = (1.0f - t) * 20000.0f + 1.0f;
        float g = 1.0f / rl + 1.0f / rr, c = 220.0e-9f, r7 = 220.0f;
        float cn = warmth.index() ? 440.0e-9f : 220.0e-9f, a0 = 1.0f / 1000.0f + 1.0f / 10000.0f;
        float k = c * (1.0f + g * r7);
        duel::analog(tone_f, g / 1000.0f, (k + c * 1000.0f / rr) / 1000.0f, 0.0f,
                     a0 * g, a0 * k + cn * g + c / rl, cn * k, fs());
        out.to(1.9f * os::taper_audio(volume));
    }
    void block() { rf.glide(glide_k()); out.glide(glide_k()); }

    void run(const float *x, float *y, int n)
    {
        float w[os::MAX_BLOCK];
        for (int i = 0; i < n; i++) w[i] = input.tick(x[i]);

        float r = rf.at(1.0f), gc = 47.0e-12f * 4.0f * fs();       /* C2 47pF (Euler hacia atras) */
        float req = 1.0f / (1.0f / r + gc);
        float ln = os::log2(req / R0) * 0.69314718f;
        float nvt = duel::NF * os::Diode::VT;
        s1 = nvt * ln;                                 /* la misma tabla sirve para cualquier resistencia */
        s2 = 2.0f * nvt * ln;
        const bool sym = clip.index() == 1;
        float v = vf;
        up.run(w, n, [&](float in) {
            float i = leg.hp(in) * g_leg + fat.hp(in) * g_fat;
            float u = (i + gc * v) * req;
            if (u >= 0.0f) v = d1(u + s1) - s1;
            else if (sym) v = s1 - d1(s1 - u);
            else v = s2 - d2(s2 - u);
            return in + v;
        });
        vf = v;
        for (int i = 0; i < n; i++) y[i] = tone_f.tick(w[i]) * out.at(frac(i));
    }
};
OS_EFFECT(DuelA)
