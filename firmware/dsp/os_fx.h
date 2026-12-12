/* EQ, Mod (chorus) and Reverb for os_dsp.cpp. Written for this project (no library code):
 *   EQ      the bands of eq_design.h (Parametric, 6-band, 10-band) through one CMSIS biquad cascade; also the
 *           global EQ. Off = everything glides to flat, where each section is the identity.
 *   Chorus  two voices, sine LFOs 180 degrees apart, 8 ms +- 4 ms (x depth), linear interpolation;
 *           the wet signal is high-passed at 120 Hz so the low end stays solid.
 *   Reverb  mono Freeverb topology (Jezar's public-domain design: 8 damped combs into 4 all-passes,
 *           tunings scaled to 48 kHz), input high-passed at 150 Hz. Off stops feeding it: the tail rings out.
 * All parameters are smoothed per block; nothing here allocates. */
#pragma once
#include "os_math.h"
#include "arm_math.h"
#include "eq_design.h"

namespace osfx {

constexpr float TWO_PI_ = 2.0f * 3.14159265358979f;

/* one-pole high-pass */
struct HighPass {
    float a = 0, x1 = 0, y1 = 0;
    void init(float fc, float fs) { float rc = 1.0f / (TWO_PI_ * fc); a = rc / (rc + 1.0f / fs); x1 = y1 = 0; }
    inline float tick(float x) { float y = a * (y1 + x - x1); x1 = x; y1 = y; return y; }
};

/* ---- EQ (the EQ block and the global EQ) ---------------------------------------------------------
 * Bands from eq_design.h. Peaks and shelves run as one CMSIS cascade; the low cut before it and the high cut after it
 * run on their own. Glides per block (the control-rate k), each step at most 0.1 dB of gain, 2 % of a Q, an octave
 * step that keeps a peak's flanks within about 0.1 dB, and 1/50 octave for a cut: no audible steps between blocks
 * (harness/eq_check: worst -42 dB re the signal over 60 drastic random changes).
 * A cut switches on by crossfading in at the edge of its range (10 Hz / 0.4995 fs) over 10 ms, then glides to its
 * frequency; off is the reverse. (Simply dropping it would jump: even at 10 Hz a high-pass shifts a 220 Hz tone by 4
 * degrees.) A type change first takes every band to flat (0 dB, cuts faded out), swaps the layout while it is the
 * identity, then glides to the new settings. The level is ramped per sample. Flat: the cascade is skipped. */
struct Eq {
    struct S { uint8_t kind; float lh, db, q, mix; };      /* lh: log2 Hz; mix: a cut's crossfade (0 = out) */
    struct Cut { arm_biquad_cascade_df2T_instance_f32 bq; float coef[5], state[2]; };
    arm_biquad_cascade_df2T_instance_f32 bq;
    float coef[5 * EQ_SECT], state[2 * EQ_SECT];
    Cut cut_f[2];
    S cur[EQ_SECT], made[EQ_SECT];
    int8_t slot[EQ_SECT];                                  /* cascade section, or cut_f index for a cut */
    int n = 0, np = 0, type = -1;
    float fs = 48000.0f, lvl = 1.0f;
    bool rest = false;                                     /* off and fully flat: nothing to do (v59h) */

    static bool is_cut(uint8_t k) { return k == EQB_LCUT || k == EQB_HCUT; }
    float edge(uint8_t k) const { return k == EQB_LCUT ? 3.32192809f : osm::log2(0.4995f * fs); }
    static bool same(const S &a, const S &b) { return a.lh == b.lh && a.db == b.db && a.q == b.q; }
    void make(int i)
    {
        eq_band b = {cur[i].kind, 0, osm::exp2(cur[i].lh), cur[i].db, cur[i].q};
        eqd_coef(&b, fs, is_cut(cur[i].kind) ? cut_f[slot[i]].coef : coef + 5 * slot[i]);
        made[i] = cur[i];
    }
    __attribute__((cold)) void adopt(int t, const eq_band *tb, int tn)          /* a new layout, flat */
    {
        type = t; n = tn; np = 0;
        int nc = 0;
        for (int i = 0; i < n; i++) {
            S &c = cur[i];
            c.kind = tb[i].kind;
            c.lh = is_cut(c.kind) ? edge(c.kind) : osm::log2(eqd_clamp(tb[i].hz, 10.0f, 0.45f * fs));
            c.db = 0.0f; c.q = tb[i].q; c.mix = 0.0f;
            slot[i] = (int8_t)(is_cut(c.kind) && nc < 2 ? nc++ : np++);
            make(i);
        }
        for (int i = 0; i < 2 * EQ_SECT; i++) state[i] = 0.0f;
        arm_biquad_cascade_df2T_init_f32(&bq, (uint8_t)(np ? np : 1), coef, state);
        for (int j = 0; j < 2; j++) {
            cut_f[j].state[0] = cut_f[j].state[1] = 0.0f;
            arm_biquad_cascade_df2T_init_f32(&cut_f[j].bq, 1, cut_f[j].coef, cut_f[j].state);
        }
    }
    void init(float f) { fs = f; n = 0; np = 0; type = -1; lvl = 1.0f; }
    /* one block's glide: a share k of the way, at most lim */
    static float step(float c, float t, float k, float tol, float lim)
    {
        float d = (t - c) * k;
        c += d > lim ? lim : d < -lim ? -lim : d;
        float r = t - c;
        return r < tol && r > -tol ? t : c;                /* arrived: land exactly on the setting */
    }
    void run_cut(int i, float *x, int len, float m0, float m1)
    {
        Cut &f = cut_f[slot[i]];
        if (m0 == 0.0f && m1 == 0.0f) { f.state[0] = f.state[1] = 0.0f; return; }   /* out: start clean later */
        float y[64];
        if (len > 64) len = 64;
        arm_biquad_cascade_df2T_f32(&f.bq, x, y, (uint32_t)len);
        if (m0 == 1.0f && m1 == 1.0f) { for (int j = 0; j < len; j++) x[j] = y[j]; return; }
        float d = (m1 - m0) / (float)len;
        for (int j = 0; j < len; j++) x[j] += (y[j] - x[j]) * (m0 + d * (float)(j + 1));
    }
    /* on: 0 = flat; t: the type (eq_design.h); kn: its knobs; k: glide per block */
    void process(float *x, int len, bool on, int t, const float *kn, float k)
    {
        if (rest) {                                        /* v59h: off and flat, staying so: skip (was ~0.5 % a block) */
            if (!on && t == type) return;
            rest = false;
            for (Cut &c : cut_f) c.state[0] = c.state[1] = 0.0f;   /* (the cuts start clean) */
        }
        eq_band tb[EQ_SECT];
        float tl_db, m0[EQ_SECT];
        int tn = eqd_layout(t, kn, tb, &tl_db);
        if (type < 0) adopt(t, tb, tn);
        bool flat_t = !on || t != type;                    /* heading for flat (off, or a type change) */
        bool flat_p = true, flat_c = true;
        float dm = (float)len / (0.010f * fs);             /* a cut's crossfade: 10 ms */
        for (int i = 0; i < n; i++) {
            S &c = cur[i];
            m0[i] = c.mix;
            if (is_cut(c.kind)) {
                float e = edge(c.kind);
                if (!flat_t && !tb[i].off) {
                    if (c.mix < 1.0f) { c.lh = e; c.mix = c.mix + dm > 1.0f ? 1.0f : c.mix + dm; }
                    else c.lh = step(c.lh, osm::log2(eqd_clamp(tb[i].hz, 10.0f, 0.4995f * fs)), k, 0.002f, 0.02f);
                } else if (c.lh != e) c.lh = step(c.lh, e, k, 0.002f, 0.02f);
                else c.mix = c.mix - dm < 0.0f ? 0.0f : c.mix - dm;
                flat_c = flat_c && c.mix == 0.0f && m0[i] == 0.0f;
            } else {
                c.db = step(c.db, flat_t ? 0.0f : tb[i].db, k, 0.02f, 0.1f);
                if (!flat_t) {
                    /* moving a peak by d octaves changes its flanks by about 1.4 Q |dB| d dB: keep that near 0.1 dB */
                    float g = c.db < 0.0f ? -c.db : c.db, lim = 0.1f / (1.4f * c.q * g + 1e-3f);
                    lim = lim < 0.003f ? 0.003f : lim > 0.0417f ? 0.0417f : lim;
                    c.lh = step(c.lh, osm::log2(eqd_clamp(tb[i].hz, 10.0f, 0.45f * fs)), k, 0.002f, lim);
                    c.q = step(c.q, tb[i].q, k, 0.002f, 0.02f * c.q);
                }
                flat_p = flat_p && c.db == 0.0f;
            }
            if (!same(c, made[i])) make(i);
        }
        for (int i = 0; i < n; i++) if (cur[i].kind == EQB_LCUT) run_cut(i, x, len, m0[i], cur[i].mix);
        if (!flat_p) arm_biquad_cascade_df2T_f32(&bq, x, x, (uint32_t)len);
        else for (int i = 0; i < 2 * EQ_SECT; i++) state[i] = 0.0f;   /* all identity: skip, start clean later */
        for (int i = 0; i < n; i++) if (cur[i].kind == EQB_HCUT) run_cut(i, x, len, m0[i], cur[i].mix);
        if (t != type && flat_p && flat_c) adopt(t, tb, tn);   /* flat now: swap the layout */
        float l0 = lvl, l1 = step(lvl, on ? osm::pow10(tl_db * 0.05f) : 1.0f, k, 0.0005f, 1e9f);   /* (ramped per sample) */
        lvl = l1;
        if (l0 != 1.0f || l1 != 1.0f) {
            float d = (l1 - l0) / (float)len;
            for (int i = 0; i < len; i++) x[i] *= l0 + d * (float)(i + 1);
        }
        rest = !on && t == type && flat_p && flat_c && l0 == 1.0f && l1 == 1.0f;
    }
};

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
