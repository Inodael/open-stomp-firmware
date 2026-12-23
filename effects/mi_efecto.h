/* Virtual Capo, period-synchronous version: shifts the pitch by whole semitones. The input's period is estimated
 * (autocorrelation, coarse on a decimated copy, then fine at full rate). Each splice then jumps by a whole number
 * of periods, so the two copies being faded are in phase, and a short correlation search picks the best point.
 *
 *   Semitones  -12 to +12 (0 = no shift)
 *   Window     how far back the read point may wander: 512, 1024 or 2048 samples. Longer means fewer splices
 *              but more delay
 *
 * Mono. */
#pragma once
#include "os/osfx.h"

struct VirtualCapo : os::Effect<VirtualCapo> {
    static constexpr os::Info info = os::Info{"Virtual Capo", os::Kind::Mod}.id("mickypensotti.capo").author("MickyPensotti").version(3);

    /* index 0 is -12, index 12 is 0, index 24 is +12 */
    static constexpr const char *SEMI_LABELS[25] = {
        "-12", "-11", "-10", "-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1", "0",
        "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9", "+10", "+11", "+12"};
    static constexpr const char *WINDOW_LABELS[3] = {"512", "1024", "2048"};
    static constexpr float WINDOWS[3] = {512.0f, 1024.0f, 2048.0f};

    os::Knob semitones{"Semitones", SEMI_LABELS, 25, 12};
    os::Knob window{"Window", WINDOW_LABELS, 3, 1};

    static constexpr float DMIN = 512.0f;   /* shortest read lag; room for the period offsets below */
    static constexpr int K = 8;             /* refinement: ± samples around each splice's target */
    static constexpr int L = 96;            /* refinement correlation length */
    static constexpr int F = 96;            /* crossfade length */
    static constexpr int DEC = 8;           /* the decimation for the coarse period search */
    static constexpr int DW = 48;           /* coarse window (decimated samples) */
    static constexpr int DTAU_MIN = 5;      /* coarse lags: 5..82 decimated = 40..656 samples (1.2 kHz .. 73 Hz) */
    static constexpr int DTAU_MAX = 82;
    static constexpr int NW = 256;          /* fine window (samples) */

    os::Ring line;                 /* the input, full rate */
    os::Ring dec;                  /* the input decimated by DEC */
    float dacc = 0.0f;
    int dcount = 0;

    /* the period estimator, run a few steps at a time */
    int est = 0;                   /* 0 = waiting, 1 = coarse, 2 = fine */
    int est_wait = 0;              /* samples until the next estimate (idle) */
    int cand = 0;                  /* the lag being tried */
    int fine_end = 0, fine_tick = 0;
    float best_s = 0.0f;
    int best_tau = 0;
    float period = 0.0f;           /* the input's period in samples, 0 = not yet known */

    /* the splice state */
    float rate = 0.0f;             /* lag change per sample: 1 - ratio */
    float W = 1024.0f;
    float da = 0.0f, db = 0.0f;
    int fade = 0;

    float lo() const { return DMIN; }
    float hi() const { return DMIN + W; }

    void init(os::Host &h) { line.init(h, 4096); dec.init(h, 256); }
    void reset()
    {
        line.clear(); dec.clear();
        dacc = 0.0f; dcount = 0;
        est = 0; est_wait = 0; period = 0.0f;
        fade = 0; da = db = DMIN + 0.5f * W;
    }

    void knobs_changed()
    {
        float ratio = os::exp2(((float)semitones.index() - 12.0f) / 12.0f);
        rate = 1.0f - ratio;
        W = WINDOWS[window.index()];
        if (da < lo() || da > hi()) da = lo() + 0.5f * W;
    }

    /* normalised correlation of the last n samples of r with those n samples, tau back; sign kept */
    static float corr(const os::Ring &r, int n, int tau)
    {
        float cc = 0.0f, ee = 0.0f, xx = 0.0f;
        for (int i = 1; i <= n; i++) {
            float x = r.at((uint32_t)i), y = r.at((uint32_t)(i + tau));
            cc += x * y;
            ee += y * y;
            xx += x * x;
        }
        return (cc < 0.0f ? -cc * cc : cc * cc) / (xx * ee + 1e-9f);
    }

    /* one step of the period estimate: coarse on the decimated input, then fine at full rate */
    void step_estimator(bool new_dec)
    {
        if (est == 0) {
            if (--est_wait <= 0) { est = 1; cand = DTAU_MIN; best_s = -3.0e38f; best_tau = 0; }
            return;
        }
        if (est == 1) {
            if (!new_dec) return;
            float s = corr(dec, DW, cand);
            if (best_tau == 0 || s > best_s + 0.05f * (best_s < 0.0f ? -best_s : best_s)) {   /* prefer the shorter lag */
                best_s = s; best_tau = cand;
            }
            if (++cand > DTAU_MAX) {
                est = 2;
                cand = DEC * best_tau - DEC; fine_end = DEC * best_tau + DEC;
                best_s = -3.0e38f; best_tau = 0; fine_tick = 0;
            }
            return;
        }
        if (++fine_tick < DEC) return;                   /* the fine search: one lag every DEC samples */
        fine_tick = 0;
        float s = corr(line, NW, cand);
        if (best_tau == 0 || s > best_s + 0.05f * (best_s < 0.0f ? -best_s : best_s)) {
            best_s = s; best_tau = cand;
        }
        if (++cand > fine_end) {
            period = (float)best_tau;
            est = 0; est_wait = 1024;
        }
    }

    /* how well the waveform before read lag c matches the one before read lag a */
    float match(int a, int c) const
    {
        float cc = 0.0f, ee = 0.0f;
        for (int i = 1; i <= L; i++) {
            float x = line.at((uint32_t)(a + i)), y = line.at((uint32_t)(c + i));
            cc += x * y;
            ee += y * y;
        }
        return (cc < 0.0f ? -cc * cc : cc * cc) / (ee + 1e-6f);
    }

    /* the read point has reached an end: the new point is a whole number of periods away from the old one */
    void begin_fade()
    {
        float P = period > 0.0f ? period : W;
        float n = (float)(int)(W / P + 0.5f);
        if (n < 1.0f) n = 1.0f;
        float J = n * P;
        float t = rate < 0.0f ? lo() + J : hi() - J;
        int a = (int)(da + 0.5f), center = (int)(t + 0.5f);
        int best = center;
        float best_m = -3.0e38f;
        for (int k = -K; k <= K; k++) {
            int c = center + k;
            if (c < 2) continue;
            float s = match(a, c);
            if (s > best_m) { best_m = s; best = c; }
        }
        db = (float)best;
        fade = 1;
    }

    float sample(float x)
    {
        line.push(x);
        dacc += x;
        bool new_dec = false;
        if (++dcount == DEC) {
            dec.push(dacc * (1.0f / (float)DEC));
            dacc = 0.0f; dcount = 0; new_dec = true;
        }
        step_estimator(new_dec);

        bool jump = fade == 0 && (rate < 0.0f ? da <= lo() : (rate > 0.0f && da >= hi()));
        if (jump) begin_fade();
        float ya = line.read(da), y = ya;
        if (fade) y = ya + (line.read(db) - ya) * ((float)fade / (float)F);
        da += rate;
        if (fade) {
            db += rate;
            if (++fade >= F) { da = db; fade = 0; }
        }
        return y;
    }
};
OS_EFFECT(VirtualCapo)
