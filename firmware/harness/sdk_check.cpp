/* The effect SDK (firmware/sdk), desktop. Exit status 1 on any failure.
 *   - the effects rewritten on the SDK sound like the firmware's own, on plucks and noise with the knobs moved at
 *     random: Red Drive and Red Comp (odfx::OdFx types 6, 1), Chorus, Phaser and Detune (fxt::Mod types 0, 3, 8),
 *     Analog and Reverse Delay (fxt::Delay types 1, 4), Hall (fxt::Rev type 1)
 *   - os::Slot (the host's side) runs them as the firmware runs its own: Chorus and Analog Delay switched on and off
 *     against fxt::Mod / fxt::Delay's whole process (fades, the chorus's restart and warm-up, the delay ringing out)
 *   - the core: knobs listed in order with their ranges, clamped, gliding (or not), knobs_changed only when one
 *     moves; too many knobs or too little memory refuse the effect
 *   - the building blocks: filter responses at known points, LFO shapes in range, delay-line reads */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "fx_types.h"
#include "od_fx.h"
#include "os4_fir.h"
#include "../sdk/effects/chorus.h"
#include "../sdk/effects/analog_delay.h"
#include "../sdk/effects/red_drive.h"
#include "../sdk/effects/red_comp.h"
#include "../sdk/effects/phaser.h"
#include "../sdk/effects/detune.h"
#include "../sdk/effects/reverse_delay.h"
#include "../sdk/effects/hall.h"
#include "../sdk/effects/rodent.h"
#include "../sdk/os/slot.h"

static const float FS = 48000.0f;
static const int N = 32, SECONDS = 12;
static const float KC = 32.0f / (32.0f + 480.0f);                 /* the pedal's control glide per block */
static int fails = 0;
static void check(bool ok, const char *what, double v)
{
    printf("%s %-72s %.4g\n", ok ? "ok  " : "FAIL", what, v);
    if (!ok) fails++;
}

/* plucks (41..330 Hz with harmonics, some loud enough to clip a drive) with a little noise, then silence */
static float sig(int i)
{
    int note = i / 18000, t = i % 18000;
    if (i >= (SECONDS - 2) * 48000) return 0.0f;
    float f = 41.2f * std::pow(2.0f, (float)(note * 7 % 36) / 12.0f), e = std::exp(-(float)t / 7000.0f);
    float ph = 2.0f * (float)M_PI * f * (float)t / FS;
    static uint32_t s = 1;
    s = s * 1664525u + 1013904223u;
    float nz = (float)(int32_t)s * (1.0f / 2147483648.0f);
    return (0.3f + 0.5f * (float)(note % 3)) * e * (std::sin(ph) + 0.4f * std::sin(2 * ph) + 0.2f * std::sin(3 * ph)) + 0.01f * nz;
}

static uint32_t rs = 7;
static float rnd() { rs = rs * 1664525u + 1013904223u; return (float)(rs >> 8) / 16777216.0f; }

/* the knobs: every ~0.4 s (random) each jumps somewhere in its range */
struct Moves {
    int nk;
    const float *lo, *hi;
    float k[8];
    void step(int b) { if (b == 0 || rnd() < 0.08f) for (int i = 0; i < nk; i++) k[i] = lo[i] + (hi[i] - lo[i]) * rnd(); }
};

static void null_report(const char *name, const std::vector<float> &a, const std::vector<float> &b, double limit_db)
{
    double md = 0, e = 0;
    for (size_t i = 0; i < a.size(); i++) { md = std::fmax(md, std::fabs((double)a[i] - b[i])); e += (double)b[i] * b[i]; }
    double rms = std::sqrt(e / (double)a.size()), db = md > 0 ? 20 * std::log10(md / rms) : -INFINITY;
    char what[128];
    snprintf(what, sizeof what, "%s: SDK vs firmware, worst difference re RMS (dB, limit %.0f)", name, limit_db);
    check(db <= limit_db, what, db);
}

static std::vector<float> arena(1u << 20);                         /* the effects' SDRAM: 4 MB */
static os::Host host()
{
    os::Host h;
    h.fs = FS; h.max_block = N; h.mem = arena.data(); h.size = (uint32_t)arena.size();
    return h;
}
alignas(16) static unsigned char slot[64 * 1024];

static void chorus_null()
{
    static const float lo[3] = {0.1f, 0, 0}, hi[3] = {5, 1, 1};
    Moves mv{3, lo, hi, {}};
    std::vector<float> mem(fxt::Mod::LEN);
    static fxt::Mod m;
    m.init(mem.data(), FS);
    os::Host h = host();
    os::Instance *e = Chorus::make(slot, h);
    std::vector<float> a, b;
    for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
        mv.step(blk);
        float x[N], y[N], kn[5] = {mv.k[0], mv.k[1], mv.k[2], 0, 0};
        for (int i = 0; i < N; i++) x[i] = sig(blk * N + i);
        if (blk == 0) m.reset(fxt::MOD_CHORUS, kn);
        for (int i = 0; i < fxt::MOD_K; i++) m.kk[i] += (kn[i] - m.kk[i]) * KC;
        m.run(x, N);
        e->render(x, y, N, mv.k, KC);
        a.insert(a.end(), y, y + N);
        b.insert(b.end(), m.y, m.y + N);
    }
    null_report("Chorus", a, b, -120);
}

static void delay_null()
{
    static const float lo[4] = {20, 0, 0, 0}, hi[4] = {1500, 1.05f, 1, 1};
    Moves mv{4, lo, hi, {}};
    static fxt::Delay dl;
    std::vector<float> mem(fxt::Delay::LEN);
    dl.init(mem.data(), FS);
    dl.amt = 1.0f; dl.send = 1.0f;
    os::Host h = host();
    os::Instance *e = AnalogDelay::make(slot, h);
    std::vector<float> a, b;
    for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
        mv.step(blk);
        float x[N], y[N], z[N], kn[4] = {mv.k[1], mv.k[2], mv.k[3], 0};
        if (blk == 0) { dl.fb = mv.k[1]; dl.mix = mv.k[2]; }
        for (int i = 0; i < N; i++) z[i] = x[i] = sig(blk * N + i);
        dl.process(z, N, true, fxt::DLY_ANALOG, mv.k[0], kn, KC);
        e->render(x, y, N, mv.k, KC);                              /* (Tail::RingOut: dry + wet) */
        a.insert(a.end(), y, y + N);
        b.insert(b.end(), z, z + N);
    }
    null_report("Analog Delay", a, b, -120);
}

static void drive_null()
{
    static const float lo[3] = {0, 0, 0}, hi[3] = {1, 1, 1};
    Moves mv{3, lo, hi, {}};
    static odfx::OdFx od;
    static float up_coef[160], up_state[160 / 4 + 64 - 1], down_state[160 + 4 * 64 - 1], ubuf[4 * 64];
    static arm_fir_interpolate_instance_f32 up;
    static arm_fir_decimate_instance_f32 down;
    for (int i = 0; i < 160; i++) up_coef[i] = os4_fir[i] * 4;
    arm_fir_interpolate_init_f32(&up, 4, 160, up_coef, up_state, N);
    arm_fir_decimate_init_f32(&down, 160, 4, os4_fir, down_state, 4 * N);
    od.init(FS);
    os::Host h = host();
    os::Instance *e = RedDrive::make(slot, h);
    std::vector<float> a, b;
    for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
        mv.step(blk);
        float x[N], y[N], z[N], kn[4] = {mv.k[0], mv.k[1], mv.k[2], 0};
        for (int i = 0; i < N; i++) x[i] = sig(blk * N + i);
        od.process(odfx::T_RED_DRIVE, kn, x, z, N, KC, &up, &down, ubuf);
        e->render(x, y, N, mv.k, KC);
        a.insert(a.end(), y, y + N);
        b.insert(b.end(), z, z + N);
    }
    null_report("Red Drive", a, b, -130);         /* (bit-exact but for the order of a few roundings) */
}

/* the firmware's Mod type t (its run(), as Mod::process calls it when on) against an SDK effect */
static void mod_null(const char *name, int type, const os::Descriptor &d, int nk, const float *lo, const float *hi, double limit)
{
    Moves mv{nk, lo, hi, {}};
    std::vector<float> mem(fxt::Mod::LEN);
    static fxt::Mod m;
    m.init(mem.data(), FS);
    os::Host h = host();
    os::Instance *e = d.make(slot, h);
    std::vector<float> a, b;
    for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
        mv.step(blk);
        float x[N], y[N], kn[5] = {0, 0, 0, 0, 0};
        for (int i = 0; i < nk; i++) kn[i] = mv.k[i];
        for (int i = 0; i < N; i++) x[i] = sig(blk * N + i);
        if (blk == 0) m.reset(type, kn);
        for (int i = 0; i < fxt::MOD_K; i++) m.kk[i] += (kn[i] - m.kk[i]) * KC;
        m.run(x, N);
        e->render(x, y, N, mv.k, KC);
        a.insert(a.end(), y, y + N);
        b.insert(b.end(), m.y, m.y + N);
    }
    null_report(name, a, b, limit);
}

static void reverse_null()
{
    static const float lo[3] = {20, 0, 0}, hi[3] = {1500, 0.95f, 1};
    Moves mv{3, lo, hi, {}};
    static fxt::Delay dl;
    std::vector<float> mem(fxt::Delay::LEN);
    dl.init(mem.data(), FS);
    dl.amt = 1.0f; dl.send = 1.0f;
    os::Host h = host();
    os::Instance *e = ReverseDelay::make(slot, h);
    std::vector<float> a, b;
    for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
        mv.step(blk);
        float x[N], y[N], z[N], kn[4] = {mv.k[1], mv.k[2], 0, 0};
        if (blk == 0) { dl.fb = mv.k[1]; dl.mix = mv.k[2]; }
        for (int i = 0; i < N; i++) z[i] = x[i] = sig(blk * N + i);
        dl.process(z, N, true, fxt::DLY_REVERSE, mv.k[0], kn, KC);
        e->render(x, y, N, mv.k, KC);
        a.insert(a.end(), y, y + N);
        b.insert(b.end(), z, z + N);
    }
    null_report("Reverse Delay", a, b, -120);
}

static void comp_null()
{
    static const float lo[2] = {0, 0}, hi[2] = {1, 1};
    Moves mv{2, lo, hi, {}};
    static odfx::OdFx od;
    od.init(FS);
    os::Host h = host();
    os::Instance *e = RedComp::make(slot, h);
    std::vector<float> a, b;
    for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
        mv.step(blk);
        float x[N], y[N], z[N], kn[4] = {mv.k[0], mv.k[1], 0, 0};
        for (int i = 0; i < N; i++) x[i] = sig(blk * N + i);
        od.process(odfx::T_RED_COMP, kn, x, z, N, KC, nullptr, nullptr, nullptr);
        e->render(x, y, N, mv.k, KC);
        a.insert(a.end(), y, y + N);
        b.insert(b.end(), z, z + N);
    }
    null_report("Red Comp", a, b, -130);
}

static void hall_null()
{
    static const float lo[4] = {0, 0, 0, 0}, hi[4] = {1, 99, 1, 1};
    Moves mv{4, lo, hi, {}};
    static std::vector<float> mem(fxt::ARENA + 64);
    static fxt::Rev rv;
    rv.init(mem.data(), FS);
    os::Host h = host();
    os::Instance *e = Hall::make(slot, h);
    std::vector<float> a, b;
    for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
        mv.step(blk);
        float x[N], y[N], z[N];
        if (blk == 0) { rv.amt = 1.0f; rv.send = 1.0f; rv.mix = mv.k[3]; }
        for (int i = 0; i < N; i++) z[i] = x[i] = sig(blk * N + i);
        rv.process(z, N, true, fxt::REV_HALL, mv.k, KC);
        e->render(x, y, N, mv.k, KC);
        a.insert(a.end(), y, y + N);
        b.insert(b.end(), z, z + N);
    }
    null_report("Hall", a, b, -120);
}

/* build 77, stereo: the Chorus (in a Slot, on / off) and the Hall, both sides alike in, against fxt's stereo (xr);
 * then a stereo input (the sides differ) */
static void stereo_null()
{
    std::vector<float> slot_mem(1u << 19);
    alignas(16) static unsigned char obj[sizeof(Chorus)];
    {
        static const float lo[3] = {0.1f, 0, 0}, hi[3] = {5, 1, 1};
        Moves mv{3, lo, hi, {}};
        std::vector<float> mem(fxt::Mod::LEN);
        static fxt::Mod m;
        m = fxt::Mod();
        m.init(mem.data(), FS);
        os::Slot sl;
        bool ok = sl.start(os_effect_Chorus, obj, slot_mem.data(), (uint32_t)slot_mem.size(), FS, N);
        std::vector<float> al, ar, bl, br;
        bool on = true;
        for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
            mv.step(blk);
            if (blk % 700 == 350) on = !on;
            float x[N], y[N], z[N], zr[N], kn[5] = {mv.k[0], mv.k[1], mv.k[2], 0, 0};
            bool two = blk >= SECONDS * 48000 / N / 2;              /* (the second half: a stereo input) */
            for (int i = 0; i < N; i++) {
                z[i] = x[i] = sig(blk * N + i);
                zr[i] = y[i] = two ? 0.7f * x[i] + 0.2f * sig(blk * N + i + 777) : x[i];
            }
            m.process(z, N, on, fxt::MOD_CHORUS, kn, KC, zr);
            sl.process(x, y, N, on, mv.k, KC);
            al.insert(al.end(), x, x + N); ar.insert(ar.end(), y, y + N);
            bl.insert(bl.end(), z, z + N); br.insert(br.end(), zr, zr + N);
        }
        check(ok && Chorus::info.is_stereo(), "stereo: Chorus started, stereo", 0);
        null_report("stereo: Slot: Chorus on / off, the left", al, bl, -130);
        null_report("stereo: Slot: Chorus on / off, the right", ar, br, -130);
    }
    {
        static const float lo[4] = {0, 0, 0, 0}, hi[4] = {1, 99, 1, 1};
        Moves mv{4, lo, hi, {}};
        static std::vector<float> mem(fxt::ARENA + 64);
        static fxt::Rev rv;
        rv = fxt::Rev();
        rv.init(mem.data(), FS);
        os::Host h = host();
        os::Instance *e = Hall::make(slot, h);
        std::vector<float> al, ar, bl, br;
        for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
            mv.step(blk);
            float x[N], xr[N], y[N], yr[N], z[N], zr[N];
            if (blk == 0) { rv.amt = 1.0f; rv.send = 1.0f; rv.mix = mv.k[3]; }
            bool two = blk >= SECONDS * 48000 / N / 2;
            for (int i = 0; i < N; i++) {
                z[i] = x[i] = sig(blk * N + i);
                zr[i] = xr[i] = two ? 0.7f * x[i] + 0.2f * sig(blk * N + i + 777) : x[i];
            }
            rv.process(z, N, true, fxt::REV_HALL, mv.k, KC, zr);
            os::Frame f;
            e->render2(x, xr, y, yr, N, mv.k, KC, f);
            al.insert(al.end(), y, y + N); ar.insert(ar.end(), yr, yr + N);
            bl.insert(bl.end(), z, z + N); br.insert(br.end(), zr, zr + N);
        }
        check(Hall::info.is_stereo(), "stereo: Hall is stereo", 0);
        null_report("stereo: Hall, the left", al, bl, -120);
        null_report("stereo: Hall, the right", ar, br, -120);
    }
}

/* ---- os::Slot: on / off as the firmware's own blocks ---- */
static void slot_null()
{
    std::vector<float> slot_mem(1u << 19);
    alignas(16) static unsigned char obj[sizeof(AnalogDelay) > sizeof(Chorus) ? sizeof(AnalogDelay) : sizeof(Chorus)];
    {
        static const float lo[3] = {0.1f, 0, 0}, hi[3] = {5, 1, 1};
        Moves mv{3, lo, hi, {}};
        std::vector<float> mem(fxt::Mod::LEN);
        static fxt::Mod m;
        m.init(mem.data(), FS);
        os::Slot sl;
        bool ok = sl.start(os_effect_Chorus, obj, slot_mem.data(), (uint32_t)slot_mem.size(), FS, N);
        std::vector<float> a, b;
        bool on = true;
        for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
            mv.step(blk);
            if (blk % 700 == 350) on = !on;                          /* off and on again every ~0.5 s */
            float x[N], z[N], kn[5] = {mv.k[0], mv.k[1], mv.k[2], 0, 0};
            for (int i = 0; i < N; i++) z[i] = x[i] = sig(blk * N + i);
            m.process(z, N, on, fxt::MOD_CHORUS, kn, KC);
            sl.process(x, N, on, mv.k, KC);
            a.insert(a.end(), x, x + N);
            b.insert(b.end(), z, z + N);
        }
        check(ok, "Slot: Chorus started", 0);
        null_report("Slot: Chorus on / off", a, b, -130);
    }
    {
        static const float lo[4] = {20, 0, 0, 0}, hi[4] = {800, 0.9f, 1, 1};
        Moves mv{4, lo, hi, {}};
        static fxt::Delay dl;
        std::vector<float> mem(fxt::Delay::LEN);
        dl.init(mem.data(), FS);
        os::Slot sl;
        bool ok = sl.start(os_effect_AnalogDelay, obj, slot_mem.data(), (uint32_t)slot_mem.size(), FS, N);
        std::vector<float> a, b;
        bool on = true;
        for (int blk = 0; blk < SECONDS * 48000 / N; blk++) {
            mv.step(blk);
            if (blk % 900 == 450) on = !on;
            float x[N], z[N], kn[4] = {mv.k[1], mv.k[2], mv.k[3], 0};
            if (blk == 0) { dl.fb = mv.k[1]; dl.mix = mv.k[2]; dl.amt = 1.0f; }
            for (int i = 0; i < N; i++) z[i] = x[i] = sig(blk * N + i);
            dl.process(z, N, on, fxt::DLY_ANALOG, mv.k[0], kn, KC);
            sl.process(x, N, on, mv.k, KC);
            a.insert(a.end(), x, x + N);
            b.insert(b.end(), z, z + N);
        }
        check(ok, "Slot: Analog Delay started", 0);
        null_report("Slot: Analog Delay on / off (rings out)", a, b, -130);
    }
    {   /* off long enough: rung out, it stops running; the output is then exactly the input */
        os::Slot sl;
        sl.start(os_effect_AnalogDelay, obj, slot_mem.data(), (uint32_t)slot_mem.size(), FS, N);
        float kn[4] = {300, 0.5f, 0.5f, 0.5f};
        int same = 0;
        for (int blk = 0; blk < 12 * 48000 / N; blk++) {
            float x[N], y[N];
            for (int i = 0; i < N; i++) y[i] = x[i] = blk < 1500 ? sig(i + blk * N) : 0.001f;
            sl.process(y, N, blk < 1000, kn, KC);
            if (blk > 11 * 48000 / N) same += !memcmp(x, y, sizeof x);
        }
        check(same == 48000 / N - 1, "Slot: a delay switched off rings out, then stops running", same);
    }
}

/* the example in sdk/README.md, as written there */
struct Tremolo : os::Effect<Tremolo> {
    static constexpr os::Info info{"Tremolo", os::Kind::Mod};
    os::Knob rate{"Rate", 0.5f, 15, 5, os::Unit::Hz, os::Taper::Log};
    os::Knob depth{"Depth", 0, 1, 0.6f, os::Unit::Percent};
    os::Lfo lfo;

    void block() { lfo.block(rate, n(), fs()); }
    float sample(float x) { return x * (1 - depth * (0.5f + 0.5f * lfo.next())); }
};
OS_EFFECT(Tremolo)
static void readme_check()
{
    os::Host h = host();
    os::Instance *e = Tremolo::make(slot, h);
    float kn[2] = {5, 1}, x[N], y[N], mn = 9, mx = -9;
    for (float &v : x) v = 1.0f;
    for (int b = 0; b < 1500; b++) { e->render(x, y, N, kn, KC); for (float v : y) { mn = std::fmin(mn, v); mx = std::fmax(mx, v); } }
    check(e && mn < 0.01f && mx > 0.99f, "the README's Tremolo: full depth swings 0..1", mn);
}

/* ---- the core ---- */
static int changed_calls = 0;
struct Probe : os::Effect<Probe> {
    static constexpr os::Info info{"Probe", os::Kind::Other};
    os::Knob a{"A", 0.0f, 10.0f, 5.0f};
    os::Knob b{"B", 20.0f, 2000.0f, 400.0f, os::Unit::ms, os::Taper::Log, os::Glide::None};
    static constexpr const char *L[3] = {"One", "Two", "Three"};
    os::Knob c{"C", L, 3, 1};
    void knobs_changed() { changed_calls++; }
    float sample(float x) { return x * ramp(a); }
};
struct Nine : os::Effect<Nine> {
    static constexpr os::Info info{"Nine", os::Kind::Other};
    os::Knob k[9] = {{"1", 0, 1, 0}, {"2", 0, 1, 0}, {"3", 0, 1, 0}, {"4", 0, 1, 0}, {"5", 0, 1, 0},
                     {"6", 0, 1, 0}, {"7", 0, 1, 0}, {"8", 0, 1, 0}, {"9", 0, 1, 0}};
    float sample(float x) { return x; }
};
struct Hungry : os::Effect<Hungry> {
    static constexpr os::Info info{"Hungry", os::Kind::Delay};
    os::Ring r;
    void init(os::Host &h) { r.init(h, 1u << 22); }
    float sample(float x) { return x; }
};

static void core_checks()
{
    os::Host h = host();
    os::Instance *e = Probe::make(slot, h);
    check(e && e->knob_count() == 3, "knobs: three, listed", e ? e->knob_count() : -1);
    check(e && !strcmp(e->knob(0)->name(), "A") && !strcmp(e->knob(1)->name(), "B") && !strcmp(e->knob(2)->name(), "C")
              && e->knob(3) == nullptr, "knobs: in the order declared", 0);
    check(e && e->knob(2)->unit() == os::Unit::List && !strcmp(e->knob(2)->label(2), "Three") && e->knob(2)->hi() == 2,
          "knobs: a list knob's labels and range", 0);
    check(!strcmp(e->info().name, "Probe") && os_effect_Chorus.size == sizeof(Chorus) && os_effect_Chorus.info == &Chorus::info,
          "OS_EFFECT: name, size", (double)os_effect_Chorus.size);
    Probe &p = *static_cast<Probe *>(e);
    float x[N], y[N];
    for (float &v : x) v = 1.0f;
    float kn[3] = {20.0f, 5000.0f, 2.0f};                       /* out of range: clamped */
    e->render(x, y, N, kn, KC);
    check(p.a.value() == 10.0f && p.b.value() == 2000.0f && p.c.index() == 2, "knobs: clamped; the first block starts there", p.a.value());
    check(y[0] == 10.0f && y[N - 1] == 10.0f && changed_calls == 1, "knobs: no ramp in the first block; knobs_changed once", changed_calls);
    kn[0] = 0.0f; kn[1] = 100.0f;
    e->render(x, y, N, kn, KC);
    float want = 10.0f + (0.0f - 10.0f) * KC;
    check(std::fabs(p.a.value() - want) < 1e-5f && p.b.value() == 100.0f, "knobs: glide by k_ctl; Glide::None jumps", p.a.value());
    check(std::fabs(y[0] - (10.0f + (want - 10.0f) / N)) < 1e-5f && std::fabs(y[N - 1] - want) < 1e-5f, "ramp(): last block's value to this one's", y[N - 1]);
    for (int i = 0; i < 400; i++) e->render(x, y, N, kn, KC);
    int c0 = changed_calls;
    for (int i = 0; i < 50; i++) e->render(x, y, N, kn, KC);
    check(c0 > 2 && changed_calls == c0, "knobs_changed: while gliding, not once settled", changed_calls);
    os::Host h2 = host();
    check(Nine::make(slot, h2) == nullptr, "more than 8 knobs: refused", 0);
    os::Host h3 = host();
    check(Hungry::make(slot, h3) == nullptr && h3.failed(), "memory beyond the arena: refused", 0);
    os::Host h4 = host();
    float *m = h4.alloc(3);
    check(m && h4.used_floats() == 8 && ((uintptr_t)(m + 8) & 31) == ((uintptr_t)m & 31), "alloc: 32-byte steps", h4.used_floats());
}

/* ---- the building blocks ---- */
static double gain_at(os::Biquad bq, float f)                    /* a steady tone's gain, by running it */
{
    double e_in = 0, e_out = 0;
    for (int i = 0; i < 48000; i++) {
        float x = (float)std::sin(2 * M_PI * f * i / FS), y = bq.tick(x);
        if (i >= 24000) { e_in += x * x; e_out += y * y; }
    }
    return 10 * std::log10(e_out / e_in);
}
static void block_checks()
{
    os::Biquad b;
    b.lowpass(1000, 0.70710678f, FS);
    check(std::fabs(gain_at(b, 50)) < 0.05 && std::fabs(gain_at(b, 1000) + 3.01) < 0.1 && gain_at(b, 8000) < -35,
          "Biquad low-pass 1 kHz: 0 dB at 50 Hz, -3 dB at 1 kHz, < -35 dB at 8 kHz", gain_at(b, 1000));
    b.reset(); b.highpass(1000, 0.70710678f, FS);
    check(std::fabs(gain_at(b, 10000)) < 0.1 && gain_at(b, 100) < -38, "Biquad high-pass 1 kHz", gain_at(b, 100));
    b.reset(); b.peak(1000, 1.0f, 6.0f, FS);
    check(std::fabs(gain_at(b, 1000) - 6.0) < 0.1 && std::fabs(gain_at(b, 50)) < 0.1, "Biquad peak +6 dB at 1 kHz", gain_at(b, 1000));
    b.reset(); b.low_shelf(200, -6.0f, FS);
    check(std::fabs(gain_at(b, 30) + 6.0) < 0.2 && std::fabs(gain_at(b, 5000)) < 0.1, "Biquad low shelf -6 dB", gain_at(b, 30));
    b.reset(); b.notch(1000, 2.0f, FS);
    check(gain_at(b, 1000) < -30, "Biquad notch", gain_at(b, 1000));

    os::LowPass1 lp;
    lp.set(1000, FS);
    double e_in = 0, e_out = 0;
    for (int i = 0; i < 48000; i++) {
        float x = (float)std::sin(2 * M_PI * 1000 * i / FS), y = lp.tick(x);
        if (i > 24000) { e_in += x * x; e_out += y * y; }
    }
    check(std::fabs(10 * std::log10(e_out / e_in) + 3.0) < 0.3, "LowPass1 1 kHz: -3 dB at 1 kHz", 10 * std::log10(e_out / e_in));

    os::Svf s;
    s.set(1000, 0.0f, FS);
    double el = 0, eh = 0;
    for (int i = 0; i < 48000; i++) {
        float x = (float)std::sin(2 * M_PI * 100 * i / FS);
        s.tick(x);
        if (i > 24000) { el += s.low * s.low; eh += s.high * s.high; }
    }
    check(el > 1000 * eh, "Svf: a 100 Hz tone through the low output, not the high", 10 * std::log10(el / (eh + 1e-30)));

    bool ok = true;
    for (os::Wave w : {os::Wave::Sine, os::Wave::Triangle, os::Wave::Square, os::Wave::Saw}) {
        os::Lfo l;
        l.wave = w;
        float mn = 9, mx = -9;
        for (int b2 = 0; b2 < 3000; b2++) { l.block(3.0f, N, FS); for (int i = 0; i < N; i++) { float v = l.next(); mn = std::fmin(mn, v); mx = std::fmax(mx, v); } }
        ok = ok && mn >= -1.0001f && mx <= 1.0001f && mn < -0.9f && mx > 0.9f;
    }
    check(ok, "Lfo: every wave spans -1..1", 0);

    os::Host h = host();
    os::Ring r;
    r.init(h, 100);
    for (int i = 0; i < 128; i++) r.push((float)i);                /* a ramp: every read is exact */
    check(r.mask == 127 && r.read(10.25f) == 117.75f && std::fabs(r.cubic(10.25f) - 117.75f) < 1e-4f && r.at(1) == 127.0f,
          "Ring: power of two, linear and cubic reads", r.cubic(10.25f));
}

static void block_checks2()
{
    /* the compressor's curve: a steady tone 20 dB over the threshold at 4:1, no knee: 15 dB down, + make-up */
    os::Compressor c;
    c.set(-40.0f, 4.0f, 0.0f, 1.0f, 1000.0f, 3.0f, FS);          /* (a 0.1 sine peaks at -20 dBFS) */
    float gdb = 0;
    for (int i = 0; i < 48000; i++) { float x = 0.1f * (float)std::sin(2 * M_PI * 220 * i / FS); gdb = os::gain_to_db(c.gain(x)); }
    check(std::fabs(gdb - (-15.0f + 3.0f)) < 0.7f, "Compressor: 20 dB over at 4:1 -> -15 dB (+3 make-up)", gdb);
    os::Gate gt;
    gt.set(-50.0f, 50.0f, FS);
    float g_on = 0, g_off = 1;
    for (int i = 0; i < 24000; i++) g_on = gt.gain(0.1f * (float)std::sin(2 * M_PI * 220 * i / FS));
    for (int i = 0; i < 24000; i++) g_off = gt.gain(0.0001f * (float)std::sin(2 * M_PI * 220 * i / FS));
    check(g_on > 0.99f && g_off < 0.001f, "Gate: open on -20 dB, shut on -80 dB", g_off);

    /* the shifter: 220 Hz a semitone up -> 233.1 Hz, within fs (ratio - 1) / w = 2.8 Hz (its documented waver) */
    os::Host h = host();
    os::Ring r;
    r.init(h, 2048);
    os::Shifter sh;
    sh.set(std::pow(2.0f, 1.0f / 12.0f));
    std::vector<float> out;
    for (int i = 0; i < 3 * 48000; i++) {
        r.push((float)std::sin(2 * M_PI * 220 * i / FS));
        float y = sh.tick(r);
        if (i >= 48000) out.push_back(y);
    }
    double best = 0, best_p = 0;                                /* the strongest frequency, 0.25 Hz steps */
    for (double f = 200; f <= 270; f += 0.25) {
        double re = 0, im = 0;
        for (size_t i = 0; i < out.size(); i++) { re += out[i] * std::cos(2 * M_PI * f * i / FS); im += out[i] * std::sin(2 * M_PI * f * i / FS); }
        if (re * re + im * im > best_p) { best_p = re * re + im * im; best = f; }
    }
    check(std::fabs(best - 233.08) < 3.0, "Shifter: 220 Hz a semitone up is strongest within 3 Hz of 233.1 Hz", best);

    check(os::note_ms(120, os::Note::Quarter) == 500.0f && std::fabs(os::note_ms(120, os::Note::DottedEighth) - 375.0f) < 0.01f
              && std::fabs(os::note_ms(100, os::Note::EighthTriplet) - 200.0f) < 0.01f, "note_ms: 1/4, dotted 1/8, 1/8 triplet", os::note_ms(120, os::Note::DottedEighth));

    float v[8], w[8];
    bool orth = true;
    for (int i = 0; i < 8; i++) {                               /* H H = 8 I */
        for (int j = 0; j < 8; j++) v[j] = i == j;
        os::hadamard<8>(v);
        for (int j = 0; j < 8; j++) w[j] = v[j];
        os::hadamard<8>(w);
        for (int j = 0; j < 8; j++) orth = orth && w[j] == (i == j ? 8.0f : 0.0f);
    }
    check(orth, "hadamard<8>: orthogonal (H H = 8 I)", 0);

    /* an FDN set for 1 s: an impulse's energy 60 dB down after about a second (no damping) */
    os::Fdn<8> f;
    static const int L[8] = {1601, 1867, 2053, 2251, 2399, 2617, 2789, 3011};
    f.init(h, L);
    f.decay(1.0f, FS);
    double e_early = 0, e_late = 0;
    for (int i = 0; i < 2 * 48000; i++) {
        f.tick(i == 0 ? 1.0f : 0.0f);
        double s2 = 0;
        for (float z : f.z) s2 += z * z;
        if (i >= 4000 && i < 8800) e_early += s2;
        if (i >= 4000 + 48000 && i < 8800 + 48000) e_late += s2;
    }
    double drop = 10 * std::log10(e_late / e_early);
    check(drop < -55 && drop > -65, "Fdn: decay(1 s) falls 60 dB in a second", drop);
}

/* circuit.h, reset(), and the Rodent example */
static void circuit_checks()
{
    double worst = 0;
    static os::DiodeClipper d;
    d.set(1000.0f, os::diode::Si);
    for (int i = -1200; i <= 1200; i++) {                            /* the table against the exact answer */
        float v = (float)i * 0.01f;
        worst = std::fmax(worst, std::fabs(d.tick(v) - os::diode_pair_solve(v, 1000.0f, os::diode::Si, os::diode::Si)));
    }
    check(worst < 2e-3, "DiodeClipper: the table within 2 mV of the diode equation, -12..12 V", worst);
    float v1 = os::diode_pair_solve(10.0f, 1000.0f, os::diode::Si, os::diode::Si);
    float i1 = (10.0f - v1) / 1000.0f, id = os::diode::Si.is * (std::exp(v1 / (os::diode::Si.n * os::Diode::VT)) - 1.0f);
    check(std::fabs(i1 - id) / i1 < 1e-3f && v1 > 0.6f && v1 < 0.75f, "diode_pair_solve: 10 V through 1 k, the currents agree", v1);
    float va = os::diode_pair_solve(-3.0f, 1000.0f, os::diode::Si, os::diode::LedRed);
    float vb = os::diode_pair_solve(3.0f, 1000.0f, os::diode::Si, os::diode::LedRed);
    check(vb > 0.55f && vb < 0.7f && va < -1.4f && va > -1.9f, "diode_pair_solve: Si one way, an LED the other", va);
    os::Slew sl;
    sl.set(0.3f, 192000.0f);
    float y = 0;
    for (int i = 0; i < 3; i++) y = sl.tick(5.0f);
    float y2 = sl.tick(5.0f);
    check(std::fabs(y - 3 * 0.3e6f / 192000.0f) < 1e-4f && y2 == 5.0f, "Slew: 0.3 V/us at 192 kHz (1.56 V a sample)", y);

    /* switched on again with reset(): the same as made afresh (the Slot uses reset() when there is one) */
    alignas(16) static unsigned char o1[sizeof(Rodent)], o2[sizeof(Rodent)];
    os::Host h1 = host();
    os::Instance *a = Rodent::make(o1, h1);
    float kn[3] = {0.8f, 0.3f, 0.6f};
    std::vector<float> ya, yb;
    for (int blk = 0; blk < 300; blk++) { float x[N]; for (int i = 0; i < N; i++) x[i] = sig(blk * N + i); a->render(x, x, N, kn, KC); }
    check(a->restart(), "Rodent: has reset()", 0);
    os::Host h2 = host();
    os::Instance *b = Rodent::make(o2, h2);
    float kn2[3] = {0.3f, 0.9f, 0.4f};
    for (int blk = 0; blk < 1500; blk++) {
        float x[N], z[N];
        for (int i = 0; i < N; i++) z[i] = x[i] = sig(blk * N + i + 777);
        a->render(x, x, N, kn2, KC);
        b->render(z, z, N, kn2, KC);
        ya.insert(ya.end(), x, x + N);
        yb.insert(yb.end(), z, z + N);
    }
    check(!memcmp(ya.data(), yb.data(), ya.size() * 4), "reset(): the same output as made afresh", 0);
    double mx = 0;
    bool fin = true;
    for (float v : ya) { mx = std::fmax(mx, std::fabs(v)); fin = fin && std::isfinite(v); }
    check(fin && mx > 0.01 && mx < 2.0, "Rodent: finite, and within the circuit's swing", mx);
    check(!Chorus::make(o2, h2)->restart(), "Chorus: no reset(), so the Slot makes it afresh", 0);
}

int main()
{
    circuit_checks();
    core_checks();
    block_checks();
    block_checks2();
    chorus_null();
    delay_null();
    drive_null();
    comp_null();
    {
        static const float plo[4] = {0.05f, 0, 0, 0}, phi[4] = {5, 1, 0.9f, 1};
        mod_null("Phaser", fxt::MOD_PHASER, os_effect_Phaser, 4, plo, phi, -120);
        static const float dlo[2] = {0, 0}, dhi[2] = {30, 1};
        mod_null("Detune", fxt::MOD_DETUNE, os_effect_Detune, 2, dlo, dhi, -120);
    }
    reverse_null();
    hall_null();
    stereo_null();
    slot_null();
    readme_check();
    printf("%s\n", fails ? "FAILED" : "all ok");
    return fails ? 1 : 0;
}
