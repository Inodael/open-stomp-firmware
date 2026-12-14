/* The chorus and reverb the chain had until v34 (then in dsp/os_fx.h), kept as the reference harness/fx_check compares
 * fx_types.h's Chorus and Room types with: they must still sound the same.
 *   Chorus  two voices, sine LFOs 180 degrees apart, 8 ms +- 4 ms (x depth), linear interpolation;
 *           the wet signal is high-passed at 120 Hz so the low end stays solid.
 *   Reverb  mono Freeverb topology (Jezar's public-domain design: 8 damped combs into 4 all-passes,
 *           tunings scaled to 48 kHz), input high-passed at 150 Hz. Off stops feeding it: the tail rings out. */
#pragma once
#include "os_fx.h"

namespace osfx {

/* ---- Chorus -------------------------------------------------------------------------------- */
struct Chorus {
    static constexpr int LEN = 1024;                       /* 21 ms: 8 ms + 4 ms + margin */
    float buf[LEN];
    int w = 0;
    float phase = 0, fs = 48000.0f, mix = 0;
    HighPass hp;
    void init(float f)
    {
        fs = f; w = 0; phase = 0; mix = 0;
        for (int i = 0; i < LEN; i++) buf[i] = 0;
        hp.init(120.0f, f);
    }
    inline float tap(float d) const
    {
        float r = (float)w - d;
        if (r < 0) r += (float)LEN;
        int i = (int)r;
        float fr = r - (float)i;
        int j = i + 1 >= LEN ? 0 : i + 1;
        return buf[i] + (buf[j] - buf[i]) * fr;
    }
    void process(float *x, int n, float rate_hz, float depth, float mix_t, float k)
    {
        float m0 = mix, m1 = mix + (mix_t - mix) * k;
        mix = m1;
        float base = 0.008f * fs, range = 0.004f * fs * depth, inc = rate_hz / fs, inv = 1.0f / (float)n;
        bool quiet = m0 < 1e-5f && m1 < 1e-5f;
        for (int i = 0; i < n; i++) {
            float in = x[i];
            buf[w] = in;
            if (!quiet) {
                float s1 = osm::sin(TWO_PI_ * phase), d1 = base + range * s1, d2 = base - range * s1;
                float wet = hp.tick(0.5f * (tap(d1) + tap(d2)));
                x[i] = in + wet * (m0 + (m1 - m0) * (float)(i + 1) * inv);
            }
            phase += inc;
            if (phase >= 1.0f) phase -= 1.0f;
            if (++w >= LEN) w = 0;
        }
    }
};

/* ---- Reverb -------------------------------------------------------------------------------- */
struct Reverb {
    static constexpr int NC = 8, NA = 4;
    static constexpr int comb_len[NC] = {1215, 1293, 1390, 1476, 1548, 1623, 1695, 1760};   /* Freeverb x 48/44.1 */
    static constexpr int ap_len[NA] = {605, 480, 371, 245};
    static constexpr int TOTAL = 1215 + 1293 + 1390 + 1476 + 1548 + 1623 + 1695 + 1760 + 605 + 480 + 371 + 245;
    float *mem = nullptr;                                  /* TOTAL floats (OCRAM) */
    float *cb[NC], *ab[NA];
    int ci[NC], ai[NA];
    float store[NC];
    float send = 0, mix = 0, fb = 0.84f, damp = 0.2f;
    int idle = 0;                                          /* blocks with no input and a silent tail */
    HighPass hp;
    void init(float *m, float f)
    {
        mem = m;
        float *p = m;
        for (int i = 0; i < NC; i++) { cb[i] = p; p += comb_len[i]; ci[i] = 0; store[i] = 0; }
        for (int i = 0; i < NA; i++) { ab[i] = p; p += ap_len[i]; ai[i] = 0; }
        for (int i = 0; i < TOTAL; i++) m[i] = 0;
        send = mix = 0;
        fb = 0.84f; damp = 0.2f;
        idle = 0;
        hp.init(150.0f, f);
    }
    /* decay, tone, mix 0..1; send_t 1 = on (0 lets the tail ring out) */
    void process(float *x, int n, float decay, float tone, float mix_t, float send_t, float k)
    {
        float s0 = send, s1 = send + (send_t - send) * k, m0 = mix, m1 = mix + (mix_t - mix) * k;
        send = s1; mix = m1;
        fb += (0.70f + 0.28f * decay - fb) * k;            /* Freeverb room size */
        damp += ((1.0f - tone) * 0.45f - damp) * k;
        if (m0 < 1e-5f && m1 < 1e-5f) return;
        if (s0 == 0.0f && s1 < 1e-6f && idle > 1500) { send = 0; return; }   /* off, tail gone (~1 s): skip */
        if (s1 < 1e-6f) s1 = 0.0f;
        send = s1;
        const float inv = 1.0f / (float)n, d1 = 1.0f - damp;
        float peak = 0;
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv;
            float in = hp.tick(x[i]) * 0.015f * (s0 + (s1 - s0) * f), acc = 0;
            for (int c = 0; c < NC; c++) {
                float *b = cb[c];
                float o = b[ci[c]];
                store[c] = o * d1 + store[c] * damp;
                b[ci[c]] = in + store[c] * fb;
                if (++ci[c] >= comb_len[c]) ci[c] = 0;
                acc += o;
            }
            for (int a = 0; a < NA; a++) {
                float *b = ab[a];
                float bo = b[ai[a]];
                b[ai[a]] = acc + bo * 0.5f;
                acc = bo - acc;
                if (++ai[a] >= ap_len[a]) ai[a] = 0;
            }
            x[i] += acc * 3.0f * (m0 + (m1 - m0) * f);
            float a = acc < 0 ? -acc : acc;
            peak = a > peak ? a : peak;
        }
        idle = (s0 == 0.0f && s1 == 0.0f && peak < 1e-6f) ? idle + 1 : 0;
    }
};

}  // namespace osfx
