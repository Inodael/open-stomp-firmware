/* Mod / Delay / Reverb type checks (dsp/fx_types.h), desktop. Exit status 1 on any failure.
 *   - every type at mid settings and at every knob corner: finite, bounded, (delay / reverb) silent after the input
 *     stops and the block is switched off (feedback below self-oscillation)
 *   - mod off: dry, bit-exact, once faded; delay / reverb off: no new input, the tail rings out
 *   - type changes on a steady tone: no discontinuity above -40 dB re the level (the 10 ms fade)
 *   - the reverb arena holds every type
 *   - the type-0 engines sound like the v33 ones: Chorus vs osfx::Chorus, Room vs osfx::Reverb, Digital vs a
 *     plain delay line with linear interpolation
 *   - stereo (build 77, xr): with both sides alike in, every type's left is its mono output, sample for sample, knobs
 *     moving, on and off; the wide ones' right differs (and their mix is near the mono one), the others' is the left;
 *     every stereo type keeps a stereo input's sides */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "fx_types.h"
#include "fx_v33.h"

static const float FS = 48000.0f;
static int fails = 0;
static void check(bool ok, const char *what, double v)
{
    printf("%s %-72s %.4g\n", ok ? "ok  " : "FAIL", what, v);
    if (!ok) fails++;
}
static std::vector<float> mod_mem(fxt::Mod::LEN), dly_mem(fxt::Delay::LEN), rev_mem(fxt::ARENA + 64);
static fxt::Mod mod;
static fxt::Delay dly;
static fxt::Rev rev;
static std::vector<float> mod_mem2(fxt::Mod::LEN), dly_mem2(fxt::Delay::LEN), rev_mem2(fxt::ARENA + 64);
static fxt::Mod mod2;                                      /* (6: the stereo side's copies) */
static fxt::Delay dly2;
static fxt::Rev rev2;
static const float KC = 32.0f / (32.0f + 480.0f);

/* a bass-ish test signal: plucks of 41..110 Hz with harmonics, then silence */
static float sig(int i)
{
    int note = i / 24000, t = i % 24000;
    if (i >= 96000) return 0.0f;
    float f = 41.2f * std::pow(2.0f, (float)(note * 5 % 12) / 12.0f), e = std::exp(-(float)t / 9000.0f);
    float ph = 2.0f * (float)M_PI * f * (float)t / FS;
    return 0.5f * e * (std::sin(ph) + 0.4f * std::sin(2 * ph) + 0.2f * std::sin(3 * ph));
}

enum Kind { MOD, DLY, REV };
struct Spec { Kind kind; int type; const char *name; int nk; float lo[5], hi[5], mid[5]; };
static const Spec specs[] = {
    {MOD, 0, "Chorus", 3, {0.1f, 0, 0}, {5, 1, 1}, {0.8f, 0.5f, 0.5f}},
    {MOD, 1, "Vibrato", 2, {0.2f, 0}, {10, 1}, {4, 0.4f}},
    {MOD, 2, "Flanger", 4, {0.05f, 0, 0, 0}, {5, 1, 0.95f, 1}, {0.3f, 0.7f, 0.5f, 0.5f}},
    {MOD, 3, "Phaser", 4, {0.05f, 0, 0, 0}, {5, 1, 0.9f, 1}, {0.5f, 0.8f, 0.4f, 1}},
    {MOD, 4, "Uni-Vibe", 3, {0.2f, 0, 0}, {8, 1, 1}, {2, 0.7f, 0}},
    {MOD, 5, "Tremolo", 3, {0.5f, 0, 0}, {15, 1, 1}, {5, 0.6f, 0.3f}},
    {MOD, 6, "Rotary", 3, {0, 0, 0}, {1, 1, 1}, {1, 0.7f, 1}},
    {MOD, 7, "Env filter", 5, {0, 0, 0, 0, 0}, {1, 1, 1, 1, 1}, {0.6f, 0.7f, 0.5f, 0, 1}},
    {MOD, 8, "Detune", 2, {0, 0}, {30, 1}, {10, 0.5f}},
    {DLY, 0, "Digital", 2, {0, 0}, {0.9f, 1}, {0.35f, 0.35f}},
    {DLY, 1, "Analog", 3, {0, 0, 0}, {0.9f, 1, 1}, {0.5f, 0.4f, 0.5f}},
    {DLY, 2, "Tape", 4, {0, 0, 0, 0}, {0.9f, 1, 1, 1}, {0.5f, 0.4f, 0.4f, 0.4f}},
    {DLY, 3, "Mod delay", 4, {0, 0, 0.1f, 0}, {0.9f, 1, 3, 1}, {0.4f, 0.4f, 0.8f, 0.5f}},
    {DLY, 4, "Reverse", 2, {0, 0}, {0.9f, 1}, {0.3f, 0.5f}},
    {REV, 0, "Room", 3, {0, 0, 0}, {1, 1, 1}, {0.5f, 0.6f, 0.3f}},
    {REV, 1, "Hall", 4, {0, 0, 0, 0}, {1, 99, 1, 1}, {0.5f, 20, 0.5f, 0.35f}},
    {REV, 2, "Plate", 4, {0, 0, 0, 0}, {1, 99, 1, 1}, {0.5f, 10, 0.6f, 0.35f}},
    {REV, 3, "Spring", 3, {0, 0, 0}, {1, 1, 1}, {0.5f, 0.5f, 0.35f}},
    {REV, 4, "Shimmer", 4, {0, 0, 0, 0}, {1, 1, 1, 1}, {0.6f, 0.5f, 0.6f, 0.4f}},
};

static void init_all()
{
    mod.init(mod_mem.data(), FS);
    dly.init(dly_mem.data(), FS);
    rev.init(rev_mem.data(), FS);
}
/* one block through the block under test */
static void run(const Spec &s, float *x, int n, bool on, const float *k, float ms = 300.0f)
{
    if (s.kind == MOD) mod.process(x, n, on, s.type, k, KC);
    else if (s.kind == DLY) dly.process(x, n, on, s.type, ms, k, KC);
    else rev.process(x, n, on, s.type, k, KC);
}

int main()
{
    /* 1: every type, mid and corners: finite, bounded; then off: silent (delay / reverb tails die) */
    for (const Spec &s : specs) {
        bool fin = true, quiet = true;
        float peak = 0;
        int corners = 1 << s.nk;
        for (int c = -1; c < corners; c++) {
            float k[5] = {0};
            for (int j = 0; j < s.nk; j++) k[j] = c < 0 ? s.mid[j] : (c >> j & 1) ? s.hi[j] : s.lo[j];
            init_all();
            float tail = 0;
            for (int b = 0; b < 48000 * 14 / 32; b++) {     /* 2 s of plucks, then off, 12 s more */
                float x[32];
                for (int i = 0; i < 32; i++) x[i] = sig(b * 32 + i);
                bool on = b * 32 < 96000;
                run(s, x, 32, s.kind == MOD ? true : on, k, 2000.0f * (c < 0 ? 0.15f : (c & 1) ? 1.0f : 0.01f));
                for (int i = 0; i < 32; i++) {
                    fin = fin && std::isfinite(x[i]);
                    float a = std::fabs(x[i]);
                    peak = std::fmax(peak, a);
                    if (b * 32 > 48000 * 13) tail = std::fmax(tail, a);
                }
            }
            if (s.kind != MOD && c < 0) quiet = quiet && tail < 1e-3f;   /* (at mid settings: feedback 0.9 at 2 s takes minutes) */
        }
        char t[96];
        snprintf(t, sizeof t, "%s: finite and below +12 dBFS at mid and all %d corners (peak)", s.name, corners);
        check(fin && peak < 4.0f, t, peak);
        if (s.kind != MOD) {
            snprintf(t, sizeof t, "%s: off, the tail dies at mid settings (below -60 dBFS 11 s after)", s.name);
            check(quiet, t, 0);
        }
    }

    /* 2: mod off = dry, bit-exact once faded */
    {
        bool exact = true;
        for (const Spec &s : specs) {
            if (s.kind != MOD) continue;
            init_all();
            for (int b = 0; b < 400; b++) {
                float x[32], y[32];
                for (int i = 0; i < 32; i++) x[i] = y[i] = sig(b * 32 + i);
                mod.process(y, 32, b < 200, s.type, s.mid, KC);
                if (b > 220) for (int i = 0; i < 32; i++) exact = exact && x[i] == y[i];
            }
        }
        check(exact, "mod off: the dry signal, bit-exact (every type)", 0);
    }

    /* 3: type changes on a steady 220 Hz tone (moderate settings): no discontinuity above -40 dB */
    {
        double worst = -200;
        for (int kind = 0; kind < 3; kind++)
            for (int a = 0; a < (int)(sizeof specs / sizeof specs[0]); a++)
                for (int b = 0; b < (int)(sizeof specs / sizeof specs[0]); b++) {
                    const Spec &s1 = specs[a], &s2 = specs[b];
                    if (s1.kind != kind || s2.kind != kind || a == b) continue;
                    if (kind == MOD && (s1.type == 5 || s2.type == 5 || s1.type == 6 || s2.type == 6)) continue;   /* AM: see below */
                    init_all();
                    float h1 = 0, h2 = 0, p1 = 0, p2 = 0, d2_st = 0, d2_sw = 0, a_st = 0, a_sw = 0;
                    for (int blk = 0; blk < 7000; blk++) {             /* switch at 2000; the fades take < 50 ms */
                        float x[32];
                        for (int i = 0; i < 32; i++) x[i] = 0.25f * (float)std::sin(2 * M_PI * 220.0 * (blk * 32 + i) / FS);
                        bool second = blk >= 2000;
                        run(second ? s2 : s1, x, 32, true, second ? s2.mid : s1.mid);
                        for (int i = 0; i < 32; i++) {
                            float lp = 0.25f * (x[i] + 2 * h1 + h2);
                            h2 = h1; h1 = x[i];
                            float d2 = std::fabs(lp - 2 * p1 + p2), am = std::fabs(lp);
                            p2 = p1; p1 = lp;
                            /* steady: seconds of each type (whole LFO cycles); switching: the 130 ms around it */
                            if (blk > 200 && (blk < 2000 || blk >= 2200)) { d2_st = std::fmax(d2_st, d2); a_st = std::fmax(a_st, am); }
                            if (blk >= 2000 && blk < 2200) { d2_sw = std::fmax(d2_sw, d2); a_sw = std::fmax(a_sw, am); }
                        }
                    }
                    double sc = 20 * std::log10(std::fmax(1e-9, (d2_sw - d2_st * std::fmax(1.0f, a_sw / std::fmax(a_st, 1e-9f))) / a_sw));
                    if (std::getenv("FX_DEBUG") && sc > -40) printf("  %s -> %s: %.1f dB\n", s1.name, s2.name, sc);
                    worst = std::fmax(worst, sc);
                }
        check(worst < -40, "type changes (mod, delay, reverb): worst discontinuity, dB re level", worst);
    }

    /* 4: the reverb arena */
    {
        int most = 0;
        for (int t = 0; t < fxt::REV_TYPES; t++) {
            init_all();
            float x[32] = {0}, k[4] = {0.5f, 10, 0.5f, 0.3f};
            rev.process(x, 32, true, t, k, KC);
            most = most > rev.used ? most : rev.used;
        }
        check(most <= fxt::ARENA, "reverb arena: the largest type fits (floats used)", most);
    }

    /* 5: type 0s sound like v33's */
    {
        static float old_rev_mem[osfx::Reverb::TOTAL];
        osfx::Chorus och;
        osfx::Reverb orv;
        och.init(FS);
        orv.init(old_rev_mem, FS);
        std::vector<float> line(48000, 0.0f);
        int lw = 0;
        float ofb = 0, omix = 0, osend = 0;
        init_all();
        double ec = 0, er = 0, ed = 0, rc = 0, rr = 0, rd = 0;
        float kc[5] = {0.8f, 0.5f, 0.5f}, kr[4] = {0.5f, 0.6f, 0.3f}, kd[4] = {0.35f, 0.35f};
        for (int b = 0; b < 5000; b++) {
            float x[32], a1[32], a2[32], b1[32], b2[32], c1[32], c2[32];
            for (int i = 0; i < 32; i++) x[i] = a1[i] = a2[i] = b1[i] = b2[i] = c1[i] = c2[i] = sig(b * 32 % 96000 + i);
            och.process(a1, 32, 0.8f, 0.5f, 0.5f, KC);
            mod.process(a2, 32, true, 0, kc, KC);
            orv.process(b1, 32, 0.5f, 0.6f, 0.3f, 1.0f, KC);
            rev.process(b2, 32, true, 0, kr, KC);
            ofb += (0.35f - ofb) * KC; omix += (0.35f - omix) * KC; osend += (1.0f - osend) * KC;   /* the v5 delay */
            for (int i = 0; i < 32; i++) {
                float d = 14400.0f, r = (float)lw - d;
                if (r < 0) r += 48000.0f;
                int i0 = (int)r, i1 = i0 + 1 >= 48000 ? 0 : i0 + 1;
                float e = line[i0] + (line[i1] - line[i0]) * (r - (float)i0);
                line[lw] = c1[i] * osend + e * ofb;
                lw = lw + 1 >= 48000 ? 0 : lw + 1;
                c1[i] += e * omix;
            }
            dly.process(c2, 32, true, 0, 300.0f, kd, KC);
            if (b > 3000)                                    /* (the start-up's smoothing rings on in tails and echoes) */
                for (int i = 0; i < 32; i++) {
                    ec += (a1[i] - a2[i]) * (a1[i] - a2[i]); rc += (a1[i] - x[i]) * (a1[i] - x[i]);
                    er += (b1[i] - b2[i]) * (b1[i] - b2[i]); rr += (b1[i] - x[i]) * (b1[i] - x[i]);
                    ed += (c1[i] - c2[i]) * (c1[i] - c2[i]); rd += (c1[i] - x[i]) * (c1[i] - x[i]);
                }
        }
        double dc = 10 * std::log10(ec / rc + 1e-30), dr = 10 * std::log10(er / rr + 1e-30), dd = 10 * std::log10(ed / rd + 1e-30);
        check(dc < -30, "Chorus vs v33 chorus: difference re the effect, dB", dc);
        check(dr < -60, "Room vs v33 reverb: difference re the effect, dB", dr);
        check(dd < -60, "Digital vs v5 delay: difference re the effect, dB", dd);
    }

    /* 6: stereo: the left is the mono output; the right the stereo types' partner */
    for (const Spec &s : specs) {
        mod = fxt::Mod(); dly = fxt::Delay(); rev = fxt::Rev();   /* (both fresh: init keeps some of a past type's state) */
        mod2 = fxt::Mod(); dly2 = fxt::Delay(); rev2 = fxt::Rev();
        init_all();
        mod2.init(mod_mem2.data(), FS); dly2.init(dly_mem2.data(), FS); rev2.init(rev_mem2.data(), FS);
        bool same = true;
        int first = -1;                                    /* (the first that differs) */
        double dlr = 0, dmix = 0, e = 0;
        for (int b = 0; b < 48000 * 4 / 32; b++) {         /* 2 s of plucks (on), 2 s off: tails */
            float x[32], l[32], r[32], k[5];
            for (int i = 0; i < 32; i++) x[i] = l[i] = r[i] = sig(b * 32 + i);
            for (int j = 0; j < s.nk; j++) k[j] = s.mid[j] + (s.hi[j] - s.mid[j]) * 0.3f * (float)((b / 50) % 3);
            bool on = b < 3000;
            float ms = 250.0f + (float)((b / 100) % 2) * 60.0f;
            run(s, x, 32, on, k, ms);
            if (s.kind == MOD) mod2.process(l, 32, on, s.type, k, KC, r);
            else if (s.kind == DLY) dly2.process(l, 32, on, s.type, ms, k, KC, r);
            else rev2.process(l, 32, on, s.type, k, KC, r);
            for (int i = 0; i < 32; i++) {
                bool eq = l[i] == x[i] || (l[i] != l[i] && x[i] != x[i]);
                if (!eq && same) { first = b * 32 + i; if (std::getenv("FX_DEBUG")) printf("  %.9g %.9g\n", l[i], x[i]); }
                same = same && eq;
                dlr = std::fmax(dlr, std::fabs(l[i] - r[i]));
                double m = 0.5 * (l[i] + r[i]) - x[i];
                dmix += m * m; e += (double)x[i] * x[i];
            }
        }
        /* stereo: wide (a right of its own: Chorus, Rotary, Mod delay, the reverbs) or keeping a stereo input's sides
         * (Tremolo, the other delays: their right is the left's when both are alike) */
        bool two = s.kind != MOD || fxt::Mod::stereo(s.type);
        bool wide = s.kind == REV || (s.kind == MOD && s.type != fxt::MOD_TREMOLO && two) || (s.kind == DLY && s.type == 3);
        char what[96];
        snprintf(what, sizeof what, "stereo %s: the left is the mono output, bit for bit", s.name);
        check(same, what, first);
        snprintf(what, sizeof what, wide ? "stereo %s: the right is its own (peak |L - R|)" : "stereo %s: the right is the left",
                 s.name);
        check(wide ? dlr > 1e-3 : dlr == 0, what, dlr);
        if (wide) {
            double mx = 10 * std::log10(dmix / e + 1e-30);
            snprintf(what, sizeof what, "stereo %s: (L + R) / 2 near the mono output, dB re it", s.name);
            check(mx < -6, what, mx);
        }
        if (!two) continue;
        /* a stereo input's sides: only a side (R = -L) in: nothing in their mix, the sides pass as they are */
        mod2 = fxt::Mod(); dly2 = fxt::Delay(); rev2 = fxt::Rev();
        mod2.init(mod_mem2.data(), FS); dly2.init(dly_mem2.data(), FS); rev2.init(rev_mem2.data(), FS);
        bool kept = true;
        for (int b = 0; b < 48000 / 32; b++) {
            float l[32], r[32];
            for (int i = 0; i < 32; i++) { l[i] = sig(b * 32 + i); r[i] = -l[i]; }
            if (s.kind == MOD) mod2.process(l, 32, true, s.type, s.mid, KC, r);
            else if (s.kind == DLY) dly2.process(l, 32, true, s.type, 300.0f, s.mid, KC, r);
            else rev2.process(l, 32, true, s.type, s.mid, KC, r);
            for (int i = 0; i < 32; i++) kept = kept && r[i] == -l[i] && std::isfinite(l[i]);
        }
        snprintf(what, sizeof what, "stereo %s: a stereo input's sides kept (L, -L in: R = -L out)", s.name);
        check(kept, what, 0);
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
