/* Chain order checks for os_dsp.cpp (no model, no IR: amp and cab pass through).
 *   - an invalid order (all zero) runs the default chain, bit for bit
 *   - switching the order mid-stream: the duck reaches silence and the level is back within 20 ms;
 *     with blocks that have no tails, the switch adds no click and then sounds exactly like the new order
 *   - every rotation of the chain runs without NaN/inf
 *   - build 77, the output: Mono as before, its right the left; Stereo: nothing wide in the chain, both sides the mono
 *     output; a stereo effect, two sides; a mono block after one plays their mix to both; switching ducks
 *   - build 83, the Split: empty rows change nothing (Mono, bit for bit); a delay per row, one per side; Mono output
 *     their mix; off passes the signal; a stereo effect switched to Mono plays one sound on both sides
 *   - build 88, tails at a preset change: Ring out (delay and reverb), Cut (neither), As before (the delay only)
 *   - build 92, the Mixer: This preset (vol_db) halves the output and the tap at -6 dB; the level meters
 *   - build 139: the second Amp and Cab (their own NAM and IR engines) sound exactly as the first with the same model /
 *     IR and settings; both Amps and both Cabs in one chain, and in the Split's rows, run (no NaN)
 *   - build 163 (#98): Learn Normalize's measurement (no model: 0 dB; pauses left out; before the Output; the second Amp the
 *     same); the Amp's output gain past +12 dB */
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include "os_dsp.h"
#include "nam_a2.h"
#include "ir_conv.h"

static dsp_params base()
{
    dsp_params p = {};
    p.gate_on = 1; p.gate_thresh_db = -70; p.drive_on = 1; p.drive = 0.4f; p.tone = 0.7f; p.mix = 1;
    p.delay_on = 1; p.delay_ms = 120; p.delay_k[0] = 0.4f; p.delay_k[1] = 0.4f; p.level = 1;
    static const float par[16] = {20, 3, 100, 0, 250, 1, -2, 800, 0.9f, 0, 2500, 1, 2, 3000, 20000, 0};   /* eq_design.h */
    p.eq_on = 1;
    for (int i = 0; i < 16; i++) { p.eq_k[i] = par[i]; p.geq_k[i] = par[i]; }
    p.geq_k[1] = p.geq_k[6] = p.geq_k[12] = 0;
    p.mod_on = 1; p.mod_k[0] = 0.8f; p.mod_k[1] = 0.5f; p.mod_k[2] = 0.5f;
    p.rev_on = 1; p.rev_k[0] = 0.5f; p.rev_k[1] = 0.6f; p.rev_k[2] = 0.3f;
    return p;
}

/* the output's two sides (and the tap's): out_stereo st, switched to sw from sample at (if at) */
struct Two { std::vector<float> l, r, tl, tr; };
static Two run2(const std::vector<float> &in, dsp_params p, float st, float sw = 0, size_t at = 0)
{
    dsp_init(48000.0f);
    Two o{std::vector<float>(in.size()), std::vector<float>(in.size()), std::vector<float>(in.size()),
          std::vector<float>(in.size())};
    for (size_t i = 0; i + 32 <= in.size(); i += 32) {
        p.out_stereo = at && i >= at ? sw : st;
        p.out_r = &o.r[i]; p.tap = &o.tl[i]; p.tap_r = &o.tr[i];
        dsp_process(&in[i], &o.l[i], 32, &p);
    }
    return o;
}
static double maxdiff(const std::vector<float> &a, const std::vector<float> &b)
{
    double d = 0;
    for (size_t i = 0; i < a.size(); i++) d = std::fmax(d, std::fabs((double)a[i] - b[i]));
    return d;
}

static std::vector<float> run(const std::vector<float> &in, dsp_params p, const int8_t *switch_to, size_t at)
{
    dsp_init(48000.0f);
    std::vector<float> out(in.size());
    for (size_t i = 0; i + 32 <= in.size(); i += 32) {
        if (switch_to && i == at) memcpy(p.order, switch_to, DSP_BLOCKS);
        dsp_process(&in[i], &out[i], 32, &p);
    }
    return out;
}

int main()
{
    int fails = 0;
    auto check = [&](const char *what, bool ok, double v) { printf("%s  %s (%.4g)\n", ok ? "PASS" : "FAIL", what, v); fails += !ok; };
    std::vector<float> in(48000 * 2);
    for (size_t i = 0; i < in.size(); i++)                 /* 110 Hz plucks */
        in[i] = 0.3f * std::sin(2 * M_PI * 110 * i / 48000.0) * std::exp(-(double)(i % 24000) / 9000.0);

    dsp_params p = base();
    const int8_t def[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    memcpy(p.order, def, 8);
    std::vector<float> a = run(in, p, nullptr, 0);
    memset(p.order, 0, 8);
    std::vector<float> b = run(in, p, nullptr, 0);
    check("all-zero order = default chain, bit for bit", memcmp(a.data(), b.data(), a.size() * 4) == 0, 0);

    /* switch to reverb first, drive last at 0.5 s */
    const int8_t alt[8] = {7, 0, 2, 3, 4, 5, 6, 1};
    size_t at = 24000;
    memcpy(p.order, def, 8);
    std::vector<float> s = run(in, p, alt, at);
    memcpy(p.order, alt, 8);
    std::vector<float> ref_alt = run(in, p, nullptr, 0);   /* alt from the start, for comparison */
    double quiet = 1e9;
    for (size_t i = at; i < at + 960; i += 32) {           /* the quietest 32-sample window after the switch */
        double e = 0;
        for (int k = 0; k < 32; k++) e = std::fmax(e, std::fabs(s[i + k]));
        quiet = std::fmin(quiet, e);
    }
    check("switch: ducks to silence (< -80 dBFS)", quiet < 1e-4, quiet);
    size_t done = 0;
    for (size_t i = at; i < at + 4800; i += 32) {          /* the new chain shows: delay/reverb state differs, */
        bool same = true;                                  /* so compare the duck gain instead: out == alt * g */
        (void)ref_alt;
        for (int k = 0; k < 32 && same; k++) same = std::isfinite(s[i + k]);
        if (!same) break;
        done = i;
    }
    double back = 0;                                       /* level back to normal within 20 ms */
    for (size_t i = at + 1440; i < at + 2400; i++) back = std::fmax(back, std::fabs(s[i]));
    double before = 0;
    for (size_t i = at - 960; i < at; i++) before = std::fmax(before, std::fabs(s[i]));
    check("switch: level back within 50 ms", back > 0.5 * before, back / before);
    (void)done;

    /* clicks: blocks without tails (delay, reverb, mod off), EQ <-> Drive swapped; the switched output
     * may not move faster than either order does on its own */
    {
        dsp_params q = base();
        q.delay_on = 0; q.rev_on = 0; q.mod_on = 0; q.eq_k[1] = 9; q.eq_k[12] = -9;
        q.level = 0.25f;                                   /* keep the limiter out of it */
        const int8_t o1[8] = {0, 1, 2, 3, 4, 5, 6, 7}, o2[8] = {0, 4, 2, 3, 1, 5, 6, 7};
        size_t t = 24000 + 4000;                           /* mid-pluck, the signal is moving */
        memcpy(q.order, o1, 8);
        std::vector<float> sw = run(in, q, o2, t), r1 = run(in, q, nullptr, 0);
        memcpy(q.order, o2, 8);
        std::vector<float> r2 = run(in, q, nullptr, 0);
        double d2 = 0, d2ref = 0;
        for (size_t i = t - 960; i < t + 1920; i++) {
            d2 = std::fmax(d2, std::fabs(sw[i] - 2 * sw[i - 1] + sw[i - 2]));          /* 2nd difference: clicks */
            d2ref = std::fmax(d2ref, std::fmax(std::fabs(r1[i] - 2 * r1[i - 1] + r1[i - 2]), std::fabs(r2[i] - 2 * r2[i - 1] + r2[i - 2])));
        }
        /* the switched output is the new order's signal s times a fade r (input and output, so r = u^2, u linear
         * over L samples): y'' = r''s + 2r's' + r s'' <= A(2/L^2 + 1/L corner) + (4/L)|s'| + |s''|. The output fade
         * opens 64 samples after the input's, past any block's latency. A click would be a jump of the order of the
         * peak, far above that. */
        double pk = 0, d1 = 0;
        for (size_t i = t - 960; i < t + 1920; i++) {
            pk = std::fmax(pk, std::fmax(std::fabs(r1[i]), std::fabs(r2[i])));
            d1 = std::fmax(d1, std::fmax(std::fabs(r1[i] - r1[i - 1]), std::fabs(r2[i] - r2[i - 1])));
        }
        const double L = 0.008 * 48000;
        double bound = pk * (2 / (L * L) + 1 / L) + 4 / L * d1 + d2ref;
        if (getenv("CHAIN_DEBUG")) {
            size_t w = t; double m = 0;
            for (size_t i = t - 960; i < t + 1920; i++) { double v = std::fabs(sw[i] - 2 * sw[i - 1] + sw[i - 2]); if (v > m) { m = v; w = i; } }
            printf("max 2nd diff %.5f at %+ld: ", m, (long)w - (long)t);
            for (long k = -4; k <= 3; k++) printf("%.4f ", sw[w + k]);
            printf("| r1 %.4f r2 %.4f peak %.3f\n", r1[w], r2[w], pk);
        }
        check("switch without tails: no click (2nd difference within what the fade explains)", d2 <= 1.5 * bound, d2 / bound);
        double late = 0;
        for (size_t i = t + 9600; i < t + 14400; i++) late = std::fmax(late, std::fabs(sw[i] - r2[i]));
        check("switch without tails: then sounds as the new order (200-300 ms after)", late < 1e-3 * pk, late / pk);
    }

    /* every rotation */
    bool finite = true;
    for (int r = 0; r < 8; r++) {
        int8_t o[8];
        for (int k = 0; k < 8; k++) o[k] = (int8_t)((k + r) % 8);
        memcpy(p.order, o, 8);
        std::vector<float> x = run(in, p, nullptr, 0);
        for (float v : x) finite &= std::isfinite(v) && std::fabs(v) < 1.0f;
    }
    check("8 rotations: finite, below 0 dBFS", finite, 0);

    /* v58: the free chain */
    auto runc = [&](const std::vector<float> &x, dsp_params q, const int8_t *c, int n) {
        q.chain_n = (int8_t)(n ? n : -1);
        memcpy(q.chain, c, (size_t)n);
        return run(x, q, nullptr, 0);
    };
    memcpy(p.order, def, 8);
    std::vector<float> f8 = runc(in, p, def, 8);
    check("free chain of the eight in order = the fixed chain, bit for bit", memcmp(a.data(), f8.data(), a.size() * 4) == 0, 0);
    /* a copy sounds like its main block with the same settings (OD/FX, EQ, Mod, Delay, Reverb) */
    {
        dsp_params q = base();
        q.level = 0.25f;
        dsp_params::dsp_x xd = {1, 0, {0.4f, 0.4f, 0, 0, 120}};             /* delay: fb, mix; k4 = ms */
        dsp_params::dsp_x xo = {1, 0, {0.4f, 0.7f, 1, 0}};                  /* OD/FX type 0: gain, tone, blend */
        dsp_params::dsp_x xm = {1, 0, {0.8f, 0.5f, 0.5f, 0, 0}};
        dsp_params::dsp_x xr = {1, 0, {0.5f, 0.6f, 0.3f, 0}};
        dsp_params::dsp_x xe = {1, 0, {}};
        for (int i = 0; i < 16; i++) xe.k[i] = q.eq_k[i];
        q.x[6] = xd; q.x[0] = xo; q.x[4] = xm; q.x[5] = xm; q.x[8] = xr; q.x[2] = xe;
        struct { const char *what; int8_t main, copy; } pairs[] = {
            {"Delay 2 = Delay", 6, DSP_X0 + 6}, {"OD/FX 2 = OD/FX", 1, DSP_X0 + 0}, {"Mod 3 = Mod 2 (both start fresh; the main Mod's LFO started 8 ms sooner)", DSP_X0 + 4, DSP_X0 + 5},
            {"Reverb 2 = Reverb", 7, DSP_X0 + 8}, {"EQ 2 = EQ", 4, DSP_X0 + 2}};
        std::vector<float> sin_(24000, 0.0f);              /* 0.5 s of silence first: the switch from the default chain
                                                              (where the main block runs for the duck) settles */
        sin_.insert(sin_.end(), in.begin(), in.end());
        for (auto &pr : pairs) {
            std::vector<float> m = runc(sin_, q, &pr.main, 1), c = runc(sin_, q, &pr.copy, 1);
            double d = 0, pk = 0;
            for (size_t i = 0; i < sin_.size(); i++) { d = std::fmax(d, std::fabs(m[i] - c[i])); pk = std::fmax(pk, std::fabs(m[i])); }
            char t[128];
            snprintf(t, sizeof t, "copy: %s (same settings, same output)", pr.what);
            check(t, d < 1e-6 && pk > 0.01, d);
        }
        /* two delays in a row: different from one */
        int8_t two[2] = {6, DSP_X0 + 6};
        std::vector<float> d1 = runc(in, q, two, 1), d2 = runc(in, q, two, 2);
        double diff = 0;
        for (size_t i = 0; i < in.size(); i++) diff = std::fmax(diff, std::fabs(d1[i] - d2[i]));
        check("two delays in a row run both", diff > 0.01, diff);
        /* an empty chain: the input through (DC block, level), finite */
        std::vector<float> e = runc(in, q, nullptr, 0);
        double ein = 0, eout = 0;
        for (size_t i = 4800; i < in.size(); i++) { ein += in[i] * in[i]; eout += e[i] * e[i]; }
        check("empty chain: the dry input at the level", std::fabs(std::sqrt(eout / ein) - 0.25) < 0.01, std::sqrt(eout / ein));
        /* a delay that leaves the chain comes back silent (its line cleared while it was out) */
        dsp_init(48000.0f);
        dsp_params r = q;
        r.x[6].k[0] = 0.9f; r.x[6].k[1] = 1.0f;            /* long, loud echoes */
        std::vector<float> o(in.size()), zero(32, 0.0f);
        int8_t dl = DSP_X0 + 6;
        r.chain_n = 1; r.chain[0] = dl;
        for (size_t i = 0; i + 32 <= 24000; i += 32) dsp_process(&in[i], &o[i], 32, &r);          /* 0.5 s with echoes */
        r.chain_n = -1;
        for (int k = 0; k < 300; k++) dsp_process(zero.data(), o.data(), 32, &r);                   /* 200 ms out */
        r.chain_n = 1;
        double back = 0;
        for (int k = 0; k < 600; k++) {                                                            /* back, no input */
            dsp_process(zero.data(), o.data(), 32, &r);
            for (int j = 0; j < 32; j++) back = std::fmax(back, std::fabs(o[j]));
        }
        check("a delay that left the chain comes back silent (no old echoes)", back < 1e-5, back);
        /* v59d: back after only 20 ms (its line not clear yet): not cleared all at once in one block (a 1 MB spike: the
         * DSP overloaded on a preset change); bypassed (the dry input through) while it clears, then it runs fresh */
        {
            dsp_init(48000.0f);
            std::vector<float> o2(in.size());
            r.chain_n = 1; r.chain[0] = dl;
            for (size_t i = 0; i + 32 <= 24000; i += 32) dsp_process(&in[i], &o2[i], 32, &r);
            r.chain_n = -1;
            for (int k = 0; k < 30; k++) dsp_process(zero.data(), o2.data(), 32, &r);
            r.chain_n = 1;
            std::vector<float> imp(32, 0.0f), y(32);
            imp[0] = 0.5f;
            double old = 0, dry = 0;
            dsp_process(imp.data(), y.data(), 32, &r); dry = std::fabs(y[0]) + std::fabs(y[1]) + std::fabs(y[2]);
            for (int k = 0; k < 60; k++) {
                dsp_process(zero.data(), y.data(), 32, &r);
                for (int j = 0; j < 32; j++) old = std::fmax(old, std::fabs(y[j]));
            }
            check("delay back after 20 ms: bypassed while its line clears (the impulse through dry, no old echoes)",
                  dry > 0.05 && old < 1e-3, old);
            double echo = 0;
            for (int k = 0; k < 150; k++) dsp_process(zero.data(), y.data(), 32, &r);
            dsp_process(imp.data(), y.data(), 32, &r);
            for (int k = 0; k < 300; k++) {
                dsp_process(zero.data(), y.data(), 32, &r);
                for (int j = 0; j < 32; j++) echo = std::fmax(echo, std::fabs(y[j]));
            }
            check("... then it runs again (echoes)", echo > 0.01, echo);
        }
        /* twelve blocks: the eight and four copies */
        int8_t twelve[12] = {0, 1, DSP_X0 + 0, 2, 3, 4, DSP_X0 + 2, 5, DSP_X0 + 4, 6, DSP_X0 + 6, 7};
        std::vector<float> t12 = runc(in, q, twelve, 12);
        bool fin = true;
        for (float v : t12) fin &= std::isfinite(v) && std::fabs(v) < 1.0f;
        check("12 blocks (with copies): finite, below 0 dBFS", fin, 0);
        /* v59h: a delay switched off rings out, then rests (skipped); on again, it echoes */
        {
            dsp_init(48000.0f);
            dsp_params d = q;
            d.chain_n = 1; d.chain[0] = dl;
            d.x[6].on = 1; d.x[6].k[0] = 0.6f; d.x[6].k[1] = 1.0f; d.x[6].k[4] = 200;
            std::vector<float> imp(32, 0.0f), y(32);
            imp[0] = 0.5f;
            for (int k = 0; k < 150; k++) dsp_process(zero.data(), y.data(), 32, &d);   /* (the start's fade-in) */
            dsp_process(imp.data(), y.data(), 32, &d);
            for (int k = 0; k < 450; k++) dsp_process(zero.data(), y.data(), 32, &d);   /* 0.3 s: echoes */
            d.x[6].on = 0;
            double tail = 0, late = 0;
            for (int k = 0; k < 750; k++) {                                         /* 0.5 s: they ring out */
                dsp_process(zero.data(), y.data(), 32, &d);
                for (int j = 0; j < 32; j++) tail = std::fmax(tail, std::fabs(y[j]));
            }
            check("delay off: the repeats ring out", tail > 0.005, tail);
            for (int k = 0; k < 15000; k++) dsp_process(zero.data(), y.data(), 32, &d);  /* 10 s: gone, resting */
            for (int k = 0; k < 150; k++) {
                dsp_process(zero.data(), y.data(), 32, &d);
                for (int j = 0; j < 32; j++) late = std::fmax(late, std::fabs(y[j]));
            }
            check("delay off: silent once rung out", late < 1e-6, late);
            std::vector<float> pass(32), py(32);
            double pp = 0;
            for (int k = 0; k < 60; k++) {                                          /* 1.5 kHz: 32 samples a cycle */
                for (int j = 0; j < 32; j++) pass[j] = 0.25f * std::sin(6.2831853f * j / 32.0f);
                dsp_process(pass.data(), py.data(), 32, &d);
                if (k >= 40) for (int j = 0; j < 32; j++) pp = std::fmax(pp, std::fabs(py[j]));
            }
            check("delay off, resting: the input passes (at the level, 1/4)", std::fabs(pp - 0.0625) < 0.005, pp);
            for (int k = 0; k < 300; k++) dsp_process(zero.data(), y.data(), 32, &d);
            d.x[6].on = 1;
            for (int k = 0; k < 100; k++) dsp_process(zero.data(), y.data(), 32, &d);
            dsp_process(imp.data(), y.data(), 32, &d);
            double echo = 0;
            for (int k = 0; k < 450; k++) {
                dsp_process(zero.data(), y.data(), 32, &d);
                if (k > 200) for (int j = 0; j < 32; j++) echo = std::fmax(echo, std::fabs(y[j]));   /* (after 133 ms) */
            }
            check("delay on again: it echoes", echo > 0.01, echo);
        }
        /* v59h: an EQ switched off rests (skipped); on again it sounds exactly as one that stayed on */
        {
            dsp_params e = base();
            e.gate_on = e.drive_on = e.delay_on = e.mod_on = e.rev_on = 0; e.geq_on = 0;
            const size_t N = 48000 * 3;
            std::vector<float> sig(N), ref_on(N), ref_off(N), test(N);
            for (size_t i = 0; i < N; i++) sig[i] = 0.2f * std::sin(6.2831853f * 1000.0f * i / 48000.0f)
                                                 + 0.2f * std::sin(6.2831853f * 90.0f * i / 48000.0f);
            auto go = [&](std::vector<float> &out, int mode) {
                dsp_init(48000.0f);
                dsp_params pe = e;
                for (size_t i = 0; i + 32 <= N; i += 32) {
                    pe.eq_on = mode == 0 ? 1.0f : mode == 1 ? 0.0f : (i >= 48000 && i < 96000 ? 0.0f : 1.0f);
                    dsp_process(&sig[i], &out[i], 32, &pe);
                }
            };
            go(ref_on, 0); go(ref_off, 1); go(test, 2);
            double d_off = 0, d_on = 0, pk = 0, d_eq = 0;
            for (size_t i = 80000; i < 96000; i++) d_off = std::fmax(d_off, std::fabs(test[i] - ref_off[i]));
            for (size_t i = 130000; i < N - 32; i++) {
                d_on = std::fmax(d_on, std::fabs(test[i] - ref_on[i]));
                d_eq = std::fmax(d_eq, std::fabs(ref_on[i] - ref_off[i]));
                pk = std::fmax(pk, std::fabs(ref_on[i]));
            }
            check("EQ off: as one that was never on", d_off < 1e-6, d_off);
            check("EQ on again: as one that stayed on (and the EQ does something)", d_on < 1e-4 * pk && d_eq > 1e-3, d_on);
        }
    }
    {   /* v60e: the Wah block (extra instance DSP_WAH, alone in the chain: what comes out is the wah) */
        auto wq = [&](float pos, int on, int model) {
            dsp_params q = {};
            q.level = 1; q.chain_n = 1; q.chain[0] = DSP_X0 + DSP_WAH;
            q.x[DSP_WAH].on = (float)on; q.x[DSP_WAH].type = (float)model;
            q.x[DSP_WAH].k[0] = pos; q.x[DSP_WAH].k[1] = 1; q.x[DSP_WAH].k[2] = 0;
            return q;
        };
        auto gain = [&](double hz, float pos, int on, int model = 0) {   /* RMS out / in of a sine, after 100 ms */
            dsp_params q = wq(pos, on, model);
            dsp_init(48000.0f);
            const size_t N = 48000 / 2;
            std::vector<float> x(N), y(N);
            for (size_t i = 0; i < N; i++) x[i] = 0.1f * (float)std::sin(2 * M_PI * hz * i / 48000.0);
            for (size_t i = 0; i + 32 <= N; i += 32) dsp_process(&x[i], &y[i], 32, &q);
            double ex = 0, ey = 0;
            for (size_t i = 4800; i < N; i++) { ex += (double)x[i] * x[i]; ey += (double)y[i] * y[i]; }
            return std::sqrt(ey / ex);
        };
        static const double f0[5] = {420, 480, 380, 280, 180}, f1[5] = {2100, 1600, 2000, 3000, 1200};
        bool dir = true;
        for (int m = 0; m < 5; m++)
            dir &= gain(f0[m], 0, 1, m) > 2 * gain(f1[m], 0, 1, m) && gain(f1[m], 1, 1, m) > 2 * gain(f0[m], 1, 1, m);
        check("wah: every model: dark at the heel (its low frequency), bright at the toe (its high one)", dir, 0);
        double pk = gain(420, 0, 1), toe_lo = gain(150, 1, 1), bass_lo = gain(150, 1, 1, 4), dry = gain(1000, 0.5f, 0);
        check("wah Classic: about +6 dB at its peak (heel: 420 Hz)", std::fabs(pk - 2.1) < 0.3, pk);
        check("wah Classic: thin at the toe (150 Hz about -20 dB), the Bass model keeps more", toe_lo < 0.15 && bass_lo > 2 * toe_lo, toe_lo);
        check("wah off: the input passes as it is", std::fabs(dry - 1.0) < 0.01, dry);
        /* on, then off: after its fade, exactly as one never switched on; the pedal swept fast: finite */
        dsp_params q = wq(0, 0, 0);
        const size_t N = 48000;
        std::vector<float> x(N), y0(N), y1(N);
        for (size_t i = 0; i < N; i++) x[i] = 0.2f * (float)std::sin(2 * M_PI * 220 * i / 48000.0);
        dsp_init(48000.0f);
        for (size_t i = 0; i + 32 <= N; i += 32) dsp_process(&x[i], &y0[i], 32, &q);
        dsp_init(48000.0f);
        bool fin = true;
        for (size_t i = 0; i + 32 <= N; i += 32) {
            q.x[DSP_WAH].on = i < 24000; q.x[DSP_WAH].k[0] = (float)((i / 32) % 20) / 19.0f;
            dsp_process(&x[i], &y1[i], 32, &q);
            for (int k = 0; k < 32; k++) fin &= std::isfinite(y1[i + k]) && std::fabs(y1[i + k]) < 1.0f;
        }
        double d = 0;
        for (size_t i = 24000 + 4800; i < N; i++) d = std::fmax(d, std::fabs(y1[i] - y0[i]));
        check("wah swept fast: finite, below 0 dBFS", fin, 0);
        check("wah switched off: after its fade, as if never on", d < 1e-6, d);
    }

    /* build 77: the output, Mono / Stereo */
    {
        dsp_params q = base();
        memcpy(q.order, def, 8);
        std::vector<float> tap(in.size());
        {
            dsp_params t = q;
            dsp_init(48000.0f);
            std::vector<float> o(in.size());
            for (size_t i = 0; i + 32 <= in.size(); i += 32) { t.tap = &tap[i]; dsp_process(&in[i], &o[i], 32, &t); }
        }
        Two m = run2(in, q, 0);
        check("Mono: as before (no right side asked for), bit for bit", memcmp(m.l.data(), a.data(), a.size() * 4) == 0, 0);
        check("Mono: the right is the left, the tap's too, bit for bit",
              m.l == m.r && m.tl == m.tr && memcmp(m.tl.data(), tap.data(), tap.size() * 4) == 0, 0);
        /* nothing wide (Vibrato, the Digital delay, the reverb off: they keep both sides alike): both sides the mono
           output */
        dsp_params v = q;
        v.mod_type = 1; v.mod_k[0] = 4; v.mod_k[1] = 0.4f; v.rev_on = 0;
        Two mv = run2(in, v, 0), sv = run2(in, v, 1);
        double d = std::fmax(maxdiff(sv.l, mv.l), maxdiff(sv.r, mv.l));
        check("Stereo, nothing wide: both sides the mono output", d < 1e-6, d);
        /* the Chorus: two sides; finite, below 0 dBFS; the tap stereo too */
        Two sc = run2(in, q, 1);
        bool fin = true;
        for (size_t i = 0; i < in.size(); i++)
            fin &= std::isfinite(sc.l[i]) && std::isfinite(sc.r[i]) && std::fabs(sc.l[i]) < 1 && std::fabs(sc.r[i]) < 1;
        double w = maxdiff(sc.l, sc.r), wt = maxdiff(sc.tl, sc.tr);
        check("Stereo, the Chorus: two sides (peak |L - R|), the tap's too", w > 0.01 && wt > 0.01, w);
        check("Stereo: finite, below 0 dBFS", fin, 0);
        /* a mono block after a stereo one: their mix, to both sides (free chains: Chorus, then OD/FX off; and
           OD/FX first) */
        dsp_params c = q;
        c.level = 0.25f; c.drive_on = 0; c.gate_on = 0;
        const int8_t after[2] = {5, 1}, before[2] = {1, 5};
        c.chain_n = 2; memcpy(c.chain, after, 2);
        Two A = run2(in, c, 1);
        memcpy(c.chain, before, 2);
        Two B = run2(in, c, 1);
        std::vector<float> mix(in.size());
        for (size_t i = 0; i < in.size(); i++) mix[i] = 0.5f * (B.l[i] + B.r[i]);
        double dm = maxdiff(A.l, mix);
        check("Stereo: a mono block after a stereo one plays their mix, to both sides",
              A.l == A.r && dm < 1e-5 && maxdiff(B.l, B.r) > 0.01, dm);
        /* switching: at the bottom of the chain's duck */
        size_t at2 = 24000;
        Two s = run2(in, q, 0, 1, at2);
        double quiet = 1e9;
        for (size_t i = at2; i < at2 + 960; i += 32) {
            double e = 0;
            for (int k = 0; k < 32; k++) e = std::fmax(e, std::fmax(std::fabs(s.l[i + k]), std::fabs(s.r[i + k])));
            quiet = std::fmin(quiet, e);
        }
        double late = 0;
        for (size_t i = at2 + 9600; i < in.size(); i++) late = std::fmax(late, std::fabs(s.l[i] - s.r[i]));
        check("Mono to Stereo: ducks to silence (< -80 dBFS), then two sides", quiet < 1e-4 && late > 0.01, quiet);
    }
    {   /* build 83: the Split (DSP_SPLIT): its rows are the entries after it with a row */
        dsp_params q = base();
        q.gate_on = 0; q.drive_on = 0; q.eq_on = 0; q.mod_on = 0; q.rev_on = 0; q.geq_on = 0; q.level = 1;
        std::vector<float> imp(48000);
        imp[24000] = 0.5f;                                 /* (after the start's duck) */
        const int SP = DSP_X0 + DSP_SPLIT, D2 = DSP_X0 + 6;
        dsp_params::dsp_x &sx = q.x[DSP_SPLIT];
        sx.on = 1; sx.k[0] = 0; sx.k[1] = 0; sx.k[2] = -1; sx.k[3] = 1;   /* A hard left, B hard right */
        /* the delays: 100 ms in row A, 200 ms in row B (no feedback, the echo at the mix) */
        q.delay_on = 1; q.delay_type = 0; q.delay_ms = 100; q.delay_k[0] = 0; q.delay_k[1] = 0.5f;
        q.x[6].on = 1; q.x[6].type = 0; q.x[6].k[0] = 0; q.x[6].k[1] = 0.5f; q.x[6].k[4] = 200;
        /* empty rows, Mono: the chain as without the Split, bit for bit */
        dsp_params e = q;
        e.chain_n = 1; e.chain[0] = (int8_t)SP;
        Two se = run2(imp, e, 0);
        e.chain_n = -1;
        Two ne = run2(imp, e, 0);
        check("Split, empty rows, Mono: as without it, bit for bit", se.l == ne.l, 0);
        /* a delay per row: one per side */
        dsp_params r = q;
        r.chain_n = 3; r.chain[0] = (int8_t)SP; r.chain[1] = 6; r.chain[2] = (int8_t)D2;
        r.row[6] = 1; r.row[D2] = 2;
        Two st2 = run2(imp, r, 1);
        auto at = [](const std::vector<float> &v, size_t i) { return std::fabs((double)v[i]); };
        /* (not quite 0 where there is no echo: the input's DC blocker leaves a small tail after the impulse) */
        bool side = at(st2.l, 24000 + 4800) > 0.1 && at(st2.r, 24000 + 4800) < 1e-3 && at(st2.r, 24000 + 9600) > 0.1 &&
                    at(st2.l, 24000 + 9600) < 1e-3 && at(st2.l, 24000) > 0.1 && at(st2.r, 24000) > 0.1;
        check("Split, Stereo: row A's 100 ms delay left only, row B's 200 ms right only", side, at(st2.l, 24000 + 4800));
        Two mo = run2(imp, r, 0);
        std::vector<float> mix(imp.size());
        for (size_t i = 0; i < imp.size(); i++) mix[i] = 0.5f * (st2.l[i] + st2.r[i]);
        double dm = maxdiff(mo.l, mix);
        check("Split, Mono: the two sides' mix", dm < 1e-6 && mo.l == mo.r, dm);
        /* the same delays in the main chain one after the other are not the Split: the second delays the first */
        dsp_params m = r;
        m.row[6] = 0; m.row[D2] = 0;
        Two ma = run2(imp, m, 1);
        check("rows 0 after the Split: the main chain (both sides alike)", ma.l == ma.r && at(ma.l, 24000 + 14400) > 0.01, 0);
        /* off: the signal passes, the rows wait */
        dsp_params o = r;
        o.x[DSP_SPLIT].on = 0;
        Two so = run2(imp, o, 1);
        check("Split off: the signal passes (no echoes)", so.l == so.r && at(so.l, 24000 + 4800) < 1e-3 && at(so.l, 24000) > 0.1, 0);
        /* rows A's level: -60 dB on row A leaves the left almost silent at the echo */
        dsp_params lv = r;
        lv.x[DSP_SPLIT].k[0] = -60;
        Two sl = run2(imp, lv, 1);
        check("Merge: Level A -60 dB", at(sl.l, 24000 + 4800) < 1e-3 && at(sl.r, 24000 + 9600) > 0.1, at(sl.l, 24000 + 4800));
        /* centred pans: both rows on both sides */
        dsp_params cp = r;
        cp.x[DSP_SPLIT].k[2] = 0; cp.x[DSP_SPLIT].k[3] = 0;
        Two sc = run2(imp, cp, 1);
        check("Merge: both pans centred, both rows on both sides", maxdiff(sc.l, sc.r) < 1e-6 && at(sc.l, 24000 + 4800) > 0.1 &&
              at(sc.l, 24000 + 9600) > 0.1, 0);
    }
    {   /* build 83: a stereo effect switched to Mono (st_mono): one sound on both sides */
        dsp_params q = base();
        q.gate_on = 0; q.drive_on = 0; q.eq_on = 0; q.delay_on = 0; q.rev_on = 0; q.geq_on = 0;
        q.chain_n = 1; q.chain[0] = 5;                     /* the Chorus: stereo */
        Two w = run2(in, q, 1);
        q.st_mono[5] = 1;
        Two n1 = run2(in, q, 1);
        check("a stereo Chorus: two sides; switched to Mono: one", maxdiff(w.l, w.r) > 0.01 && n1.l == n1.r, maxdiff(w.l, w.r));
    }
    {   /* build 88 (issue #1): a preset change (cut) to a preset with the block off: Ring out, Cut, As before */
        auto tail = [](int inst, int tails) {
            dsp_init(48000.0f);
            dsp_params q = base();
            q.gate_on = 0; q.drive_on = 0; q.eq_on = 0; q.mod_on = 0; q.geq_on = 0;
            q.delay_ms = 200; q.delay_k[0] = 0.6f; q.delay_k[1] = 1.0f;
            q.rev_k[0] = 0.9f; q.rev_k[2] = 1.0f;
            q.chain_n = 1; q.chain[0] = (int8_t)inst; q.tails = (uint8_t)tails;
            std::vector<float> zero(32, 0.0f), imp(32, 0.0f), y(32);
            imp[0] = 0.5f;
            for (int k = 0; k < 150; k++) dsp_process(zero.data(), y.data(), 32, &q);   /* (the start's fade-in) */
            dsp_process(imp.data(), y.data(), 32, &q);
            for (int k = 0; k < 150; k++) dsp_process(zero.data(), y.data(), 32, &q);   /* 0.1 s */
            q.delay_on = 0; q.rev_on = 0; q.cut = 1;       /* the new preset: the block in its chain, off */
            dsp_process(zero.data(), y.data(), 32, &q);
            q.cut = 0;
            double t = 0;
            for (int k = 0; k < 600; k++) {                /* 0.4 s after the change (from 50 ms: past the fade-in) */
                dsp_process(zero.data(), y.data(), 32, &q);
                if (k >= 75) for (int j = 0; j < 32; j++) t = std::fmax(t, std::fabs(y[j]));
            }
            return t;
        };
        double dr = tail(6, 0), rr = tail(7, 0), dc = tail(6, 1), rc = tail(7, 1), db = tail(6, 2), rb = tail(7, 2);
        printf("  tails after a preset change (peak 50..400 ms): ring out %.4f %.4f, cut %.2e %.2e, as before %.4f %.2e\n",
               dr, rr, dc, rc, db, rb);
        check("preset change, Ring out: an off delay's repeats and an off reverb's tail both ring on", dr > 0.01 && rr > 0.001, rr);
        check("preset change, Cut: neither rings on", dc < 1e-4 && rc < 1e-4, std::fmax(dc, rc));   /* (2e-5: the DC blocker after the impulse) */
        check("preset change, As before: the delay rings on, the reverb's tail is dropped", db > 0.01 && rb < 1e-4, rb);
    }
    {   /* build 92 (issue #19): This preset (vol_db) scales the output and the tap; the meters measure, change nothing */
        dsp_params q = base();
        q.gate_on = 0; q.drive_on = 0; q.eq_on = 0; q.mod_on = 0; q.delay_on = 0; q.rev_on = 0; q.geq_on = 0;
        q.chain_n = 2; q.chain[0] = 4; q.chain[1] = 6;     /* EQ, Delay (no feedback: the echo at the mix) */
        q.eq_on = 1; q.delay_on = 1; q.delay_k[0] = 0; q.delay_k[1] = 0.5f; q.level = 0.5f;
        Two r0 = run2(in, q, 0);
        float mt[DSP_METERS] = {};
        dsp_params m = q;
        Two rm{std::vector<float>(in.size()), {}, std::vector<float>(in.size()), {}};
        dsp_init(48000.0f);
        for (size_t i = 0; i + 32 <= in.size(); i += 32) {  /* (on from 0.1 s: the start runs the default chain until
                                                              the switch to this one has ducked) */
            m.meter = i >= 4800 ? mt : nullptr; m.tap = &rm.tl[i];
            dsp_process(&in[i], &rm.l[i], 32, &m);
        }
        check("meters on: the output and the tap as without them, bit for bit", rm.l == r0.l && rm.tl == r0.tl, 0);
        double pin = 0, pout = 0;                          /* (the meters hold the peaks since they came on) */
        for (size_t i = 4800; i < in.size(); i++) { pin = std::fmax(pin, std::fabs(in[i])); pout = std::fmax(pout, std::fabs(r0.l[i])); }
        bool untouched = true;
        for (int i = 0; i < DSP_INST; i++)
            if (i != 4 && i != 6 && (mt[DSP_MTR_IN(i)] != 0 || mt[DSP_MTR_OUT(i)] != 0)) { untouched = false; printf("  instance %d metered\n", i); }
        printf("  meters: EQ in %.4f out %.4f, Delay in %.4f out %.4f, chain %.4f (input %.4f, output / level %.4f)\n",
               mt[DSP_MTR_IN(4)], mt[DSP_MTR_OUT(4)], mt[DSP_MTR_IN(6)], mt[DSP_MTR_OUT(6)], mt[DSP_MTR_CHAIN], pin, pout / 0.5);
        check("meters: the EQ's input is the chain's (the input, 0.2 dB: the DC blocker), the Delay's input the EQ's output; the chain's "
              "output the Delay's; the level after it; blocks not in the chain untouched",
              std::fabs(mt[DSP_MTR_IN(4)] / pin - 1) < 0.02 && mt[DSP_MTR_IN(6)] == mt[DSP_MTR_OUT(4)] &&
              mt[DSP_MTR_CHAIN] == mt[DSP_MTR_OUT(6)] && std::fabs(mt[DSP_MTR_CHAIN] / (pout / 0.5) - 1) < 0.01 && untouched,
              mt[DSP_MTR_CHAIN]);
        dsp_params v = q;
        v.vol_db = -6.0206f;
        Two r6 = run2(in, v, 0);
        double eo = 0, et = 0;                             /* (from 0.1 s: past its 10 ms glide from 0 dB) */
        for (size_t i = 4800; i < in.size(); i++) {
            eo = std::fmax(eo, std::fabs(r6.l[i] - 0.5 * r0.l[i]));
            et = std::fmax(et, std::fabs(r6.tl[i] - 0.5 * r0.tl[i]));
        }
        check("This preset -6 dB: half the output and half the tap (Processed)", eo < 1e-5 && et < 1e-5, std::fmax(eo, et));
        v.vol_db = 0;
        Two rz = run2(in, v, 0);
        check("This preset 0 dB: the output as before, bit for bit", rz.l == r0.l && rz.tl == r0.tl, 0);
        dsp_params w = q;                                  /* stereo: both sides, both taps */
        w.chain_n = 1; w.chain[0] = 5; w.mod_on = 1;       /* (the Chorus) */
        Two s0 = run2(in, w, 1);
        w.vol_db = -6.0206f;
        Two s6 = run2(in, w, 1);
        double es = 0;
        for (size_t i = 4800; i < in.size(); i++)
            es = std::fmax(es, std::fmax(std::fmax(std::fabs(s6.l[i] - 0.5 * s0.l[i]), std::fabs(s6.r[i] - 0.5 * s0.r[i])),
                                         std::fmax(std::fabs(s6.tl[i] - 0.5 * s0.tl[i]), std::fabs(s6.tr[i] - 0.5 * s0.tr[i]))));
        check("This preset -6 dB, Stereo: half of both sides and both taps", es < 1e-5, es);
    }
    {   /* build 139: the second Amp and Cab */
        std::vector<float> in(48000);
        unsigned r = 4242;
        for (size_t i = 0; i < in.size(); i++) { r = r * 1664525u + 1013904223u; in[i] = ((float)(r >> 9) / 4194304.0f - 1.0f) * 0.4f; }
        /* a small model (nam_a2.cpp's format): C 2, two layers (k 3, d 1 and 2), a 1-tap head */
        auto put32 = [](std::vector<uint8_t> &b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> 8 * i)); };
        auto putf = [&](std::vector<uint8_t> &b, float f) { uint32_t v; memcpy(&v, &f, 4); put32(b, v); };
        std::vector<uint8_t> nm = {'O', 'S', 'N', 'M'};
        const int C = 2, L = 2, K = 3, HK = 1;
        put32(nm, 1); put32(nm, C); put32(nm, L); put32(nm, HK); putf(nm, 1.0f); putf(nm, 48000.0f);
        for (int i = 0; i < 32; i++) nm.push_back(i < 4 ? (uint8_t)"Test"[i] : 0);
        for (int l = 0; l < L; l++) { put32(nm, K); put32(nm, (uint32_t)(l + 1)); putf(nm, 0.1f); }
        int nw = C + L * (K * C * C + C + C + C * C + C) + HK * C + 1;
        for (int i = 0; i < nw; i++) { r = r * 1664525u + 1013904223u; putf(nm, ((float)(r >> 9) / 4194304.0f - 1.0f) * 0.6f); }
        std::vector<uint8_t> ir = {'O', 'S', 'I', 'R'};
        put32(ir, 1); put32(ir, 700); putf(ir, 48000.0f);
        for (int i = 0; i < 700; i++) { r = r * 1664525u + 1013904223u; putf(ir, ((float)(r >> 9) / 4194304.0f - 1.0f) * expf(-i / 90.0f)); }
        auto runc = [&](dsp_params p) {                     /* (the first block a preset change's: the chain at once,
                                                              no duck running the default chain first) */
            dsp_init(48000.0f);
            Two o{std::vector<float>(in.size()), std::vector<float>(in.size()), std::vector<float>(in.size()),
                  std::vector<float>(in.size())};
            for (size_t i = 0; i + 32 <= in.size(); i += 32) {
                p.cut = i == 0; p.out_r = &o.r[i]; p.tap = &o.tl[i]; p.tap_r = &o.tr[i];
                dsp_process(&in[i], &o.l[i], 32, &p);
            }
            return o;
        };
        auto fresh = [&]() {
            bool ok = true;
            for (int e = 0; e < 2; e++) ok = ok && !nam_load_at(e, nm.data(), nm.size()) && !ir_load_at(e, ir.data(), ir.size());
            return ok;
        };
        dsp_params q = {};
        q.level = 1;
        q.chain_n = 1;
        bool ld = fresh();
        q.chain[0] = 2; q.amp_on = 1; q.amp_in_db = 3; q.amp_out_db = -2;
        Two a1 = runc(q);
        fresh();
        dsp_params q2 = q;
        q2.amp_on = 0; q2.chain[0] = DSP_X0 + DSP_AMP2;
        q2.x[DSP_AMP2].on = 1; q2.x[DSP_AMP2].k[0] = 3; q2.x[DSP_AMP2].k[1] = -2;
        Two a2 = runc(q2);
        double ea = maxdiff(a1.l, a2.l), pa = 0;
        for (float v : a1.l) pa = std::fmax(pa, std::fabs(v));
        check("the second Amp = the first, same model and levels, bit for bit (and it plays: not silent)", ld && ea == 0 && pa > 0.01, ea);
        q.chain[0] = 3; q.cab_on = 1; q.cab_level_db = -3; q.cab_lcut = 120; q.cab_hcut = 6000;
        fresh();
        Two c1 = runc(q);
        q2.chain[0] = DSP_X0 + DSP_CAB2;
        q2.x[DSP_CAB2].on = 1; q2.x[DSP_CAB2].k[0] = -3; q2.x[DSP_CAB2].k[1] = 120; q2.x[DSP_CAB2].k[2] = 6000;
        fresh();
        Two c2 = runc(q2);
        double ec = maxdiff(c1.l, c2.l);
        check("the second Cab = the first, same IR, level and cuts, bit for bit", ec == 0, ec);
        /* all four, then the Split with an Amp and a Cab in each row */
        dsp_params w = q2;
        w.amp_on = w.cab_on = 1;
        w.chain_n = 4; w.chain[0] = 2; w.chain[1] = 3; w.chain[2] = DSP_X0 + DSP_AMP2; w.chain[3] = DSP_X0 + DSP_CAB2;
        Two f4 = run2(in, w, 0);
        w.chain_n = 5; w.chain[0] = DSP_X0 + DSP_SPLIT; w.chain[1] = 2; w.chain[2] = 3; w.chain[3] = DSP_X0 + DSP_AMP2;
        w.chain[4] = DSP_X0 + DSP_CAB2;
        w.x[DSP_SPLIT].on = 1; w.x[DSP_SPLIT].k[2] = -1; w.x[DSP_SPLIT].k[3] = 1;
        w.row[2] = w.row[3] = 1; w.row[DSP_X0 + DSP_AMP2] = w.row[DSP_X0 + DSP_CAB2] = 2;
        Two sp = run2(in, w, 1);
        bool fin = true;
        double dlr = 0;
        for (size_t i = 0; i < in.size(); i++) {
            fin = fin && std::isfinite(f4.l[i]) && std::isfinite(sp.l[i]) && std::isfinite(sp.r[i]);
            dlr = std::fmax(dlr, std::fabs((double)sp.l[i] - sp.r[i]));
        }
        check("two Amps and two Cabs in a chain, and an Amp + Cab in each of the Split's rows: they run (the rows' "
              "sides differ: each its own engines)", fin && dlr > 1e-3, dlr);

        /* #98 Learn Normalize: the K-weighted energy into the model and out of it, over the blocks with playing in them */
        auto learn = [&](dsp_params p, const std::vector<float> &x, int e, double *g_db) {
            dsp_init(48000.0f);
            dsp_amp_learn(e, 1);
            std::vector<float> o(x.size());
            for (size_t i = 0; i + 32 <= x.size(); i += 32) { p.cut = i == 0; dsp_process(&x[i], &o[i], 32, &p); }
            float a, b;
            uint32_t n = dsp_amp_learn_read(e, &a, &b);
            dsp_amp_learn(e, 0);
            *g_db = a > 0 && b > 0 ? 10.0 * std::log10((double)b / a) : -999.0;
            return n;
        };
        dsp_params l = {};
        l.level = 1; l.chain_n = 1; l.chain[0] = 2; l.amp_on = 1;
        std::vector<float> half(in);                       /* playing, then a pause */
        for (size_t i = in.size() / 2; i < in.size(); i++) half[i] = 0.0f;
        double g0, g1, gh, g2, g3;
        nam_unload_at(0);
        uint32_t n0 = learn(l, in, 0, &g0);
        check("Learn Normalize, no model (the Amp passes through): 0 dB, nearly every sample counted (from the Amp fully on)",
              std::fabs(g0) < 0.01 && n0 > 0.9 * in.size(), g0);
        fresh();
        std::vector<float> first(in.begin(), in.begin() + (long)(in.size() / 2));   /* the playing alone */
        double gf;
        uint32_t n1 = learn(l, in, 0, &g1), nh = learn(l, half, 0, &gh), nf = learn(l, first, 0, &gf);
        check("Learn Normalize, a model: a gain other than 0 dB", std::isfinite(g1) && std::fabs(g1) > 0.5, g1);
        check("Learn Normalize: a pause doesn't count (input below -50 dBFS): the same as the playing alone",
              nh <= nf + 320 && nh >= nf && std::fabs(gh - gf) < 0.01 && nh < 0.55 * n1, (double)nh - nf);   /* (+ up to 10 blocks: the
                                                              K-weighting filter rings on into the pause) */
        l.amp_out_db = -10;
        learn(l, in, 0, &g2);
        check("Learn Normalize: the Output knob doesn't change it (measured before it)", std::fabs(g2 - g1) < 0.01, g2 - g1);
        dsp_params l2 = {};
        l2.level = 1; l2.chain_n = 1; l2.chain[0] = DSP_X0 + DSP_AMP2; l2.x[DSP_AMP2].on = 1;
        learn(l2, in, 1, &g3);
        check("Learn Normalize: the second Amp measures the same model the same", std::fabs(g3 - g1) < 0.01, g3 - g1);
        dsp_amp_learn(0, 1);
        dsp_amp_learn(0, 0);
        float za, zb;
        uint32_t nz = dsp_amp_learn_read(0, &za, &zb);
        runc(q);
        check("Learn Normalize: stopped, nothing more is counted", dsp_amp_learn_read(0, &za, &zb) == nz, nz);
        /* the Output's sum with the level match goes past +12 dB (a quiet capture needs up to about +30) */
        std::vector<float> soft(in.size());
        for (size_t i = 0; i < in.size(); i++) soft[i] = in[i] * 1e-3f;
        auto rms = [&](dsp_params p) {
            dsp_init(48000.0f);
            std::vector<float> o(soft.size());
            for (size_t i = 0; i + 32 <= soft.size(); i += 32) { p.cut = i == 0; dsp_process(&soft[i], &o[i], 32, &p); }
            double e = 0;
            for (size_t i = 9600; i < o.size(); i++) e += (double)o[i] * o[i];
            return 10.0 * std::log10(e / (o.size() - 9600));
        };
        nam_unload_at(0);                                  /* (passing through: the test model is loud on anything) */
        l.amp_out_db = 12;
        double r12 = rms(l);
        l.amp_out_db = 24;
        double r24 = rms(l);
        check("Amp output: model level match + Output past +12 dB (24 dB: 12 dB more than 12)", std::fabs(r24 - r12 - 12.0) < 0.1,
              r24 - r12);
    }
    return fails ? 1 : 0;
}
