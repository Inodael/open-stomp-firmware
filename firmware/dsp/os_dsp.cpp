/* Chain: DC block (DaisySP) -> gate -> [drive: 4x oversampled asymmetric soft clipper -> tone
 *        (RBJ low-pass) -> dry/driven blend, crossfaded by drive on/off] -> amp (NAM A2-Lite, crossfaded)
 *        -> cab (partitioned IR convolution) -> EQ -> mod -> delay (gliding time, trails) -> reverb -> level
 *        -> global EQ -> peak limiter (transparent below -1 dBFS). EQ: os_fx.h; mod, delay and reverb types:
 *        fx_engine.h, one engine per type, in the host's slots (fx_host.h: modules on the pedal). The eight blocks between the DC block and the level run in dsp_params.order
 *        (default as listed); a change of order switches at the bottom of an 8 ms linear duck.
 * Libraries: CMSIS-DSP (FIR interpolate/decimate, biquad), DaisySP (DcBlock). */
#include "os_dsp.h"
#include "os_math.h"
#include "arm_math.h"
#include "Utility/dcblock.h"
#include "nam_a2.h"
#include "nam_light.h"
#include "ir_conv.h"
#include "os_fx.h"
#include "fx_types.h"
#include "fx_engine.h"
#include "fx_host.h"
#include "../sdk/os/osfx_abi.h"
#include <new>

namespace {

constexpr int OS = 4;
constexpr int TAPS = 160;
constexpr float PI_F = 3.14159265358979f;

float fs_ = 48000.0f;

/* --- safety peak limiter: unity below the threshold, instant attack, ~100 ms release -------- */
struct PeakLimiter {
    float g = 1.0f, rel = 1.0f / 4800.0f, thr = 0.891f;     /* -1 dBFS */
    void init(float fs) { g = 1.0f; rel = 1.0f / (0.1f * fs); }
    void process(float *x, int n) {
        for (int i = 0; i < n; i++) {
            float a = x[i] < 0 ? -x[i] : x[i], t = a > thr ? thr / a : 1.0f;
            g = t < g ? t : g + (t - g) * rel;
            x[i] *= g;
        }
    }
    void process2(float *x, float *y, int n) {             /* stereo, linked: the louder side sets the gain */
        for (int i = 0; i < n; i++) {
            float a = x[i] < 0 ? -x[i] : x[i], b = y[i] < 0 ? -y[i] : y[i];
            a = b > a ? b : a;
            float t = a > thr ? thr / a : 1.0f;
            g = t < g ? t : g + (t - g) * rel;
            x[i] *= g;
            y[i] *= g;
        }
    }
};

/* --- gate: peak follower, open at the threshold, close 6 dB below, smoothed gain ------------- */
struct Gate {
    float env = 0, g = 1, open = 1;
    float k_env_rel = 0, k_att = 0, k_rel = 0;
    void init(float fs) {
        env = 0; g = 1; open = 1;
        k_env_rel = 1.0f / (0.050f * fs);                 /* envelope release 50 ms */
        k_att = 1.0f / (0.001f * fs);                     /* gain opens in ~1 ms */
        k_rel = 1.0f / (0.080f * fs);                     /* closes in ~80 ms */
    }
    inline float gain(float x, float thr_open, float thr_close) {   /* (stereo: detect on the mix, gain for both) */
        float a = x < 0 ? -x : x;
        env = a > env ? a : env + (a - env) * k_env_rel;
        if (env > thr_open) open = 1;
        else if (env < thr_close) open = 0;
        g += (open - g) * (open > g ? k_att : k_rel);
        return g;
    }
    inline float tick(float x, float thr_open, float thr_close) { return x * gain(x, thr_open, thr_close); }
};

daisysp::DcBlock dc;
Gate gate;
PeakLimiter limiter, tap_limiter;

/* smoothed controls (per block, linear ramps inside the block) */
float s_level = 0.0f;
float s_vol = 1.0f;                       /* build 92: the preset's volume (dsp_params vol_db), as a gain */
float s_gate_on = 1.0f;
/* each Amp's (build 139: two, NAM engines 0 and 1) */
struct AmpS {
    float on, in, out;
    float light;                          /* v73: 0 Native .. 1 Light (the crossfade between them) */
    volatile bool light_jump;             /* issue #49: the next change of Engine is a jump, not a crossfade */
};
AmpS amps[NAM_ENGINES];
/* Learn Normalize (#98): while on, Amp e's input (after its Input gain) and output (before its Output gain), both
 * K-weighted (ITU-R BS.1770, 48 kHz: a high shelf, then a high-pass), summed as energy over the blocks whose input is
 * above -50 dBFS (pauses don't count). The main loop starts it, reads it, stops it (dsp_amp_learn*). */
struct Kw {
    float s[2][2];                                         /* (direct form II transposed: the two stages' state) */
    float run(float x) {
        float y = 1.53512486f * x + s[0][0];
        s[0][0] = -2.69169619f * x + 1.69065929f * y + s[0][1];
        s[0][1] = 1.19839281f * x - 0.73248077f * y;
        float z = y + s[1][0];
        s[1][0] = -2.0f * y + 1.99004745f * z + s[1][1];
        s[1][1] = y - 0.99007225f * z;
        return z;
    }
};
struct AmpLearn {
    volatile bool on;
    Kw ki, ko;
    volatile float e_in, e_out;                            /* energy summed over the counted blocks */
    volatile uint32_t n;                                   /* samples counted */
};
AmpLearn learn[NAM_ENGINES];
/* the K-weighted energy of x[0..n) through k */
__attribute__((noinline)) float kw_energy(Kw &k, const float *x, int n)
{
    float e = 0.0f;
    for (int i = 0; i < n; i++) { float y = k.run(x[i]); e += y * y; }
    return e;
}
float pre[DSP_MAX_BLOCK], ampbuf[DSP_MAX_BLOCK], lightbuf[DSP_MAX_BLOCK];
/* build 77, stereo (dsp_params.out_stereo): st, the chain is stereo at this point of this block: pre the left, preR the
 * right. Mono blocks take the mix (to_mono); a stereo engine where the chain is still mono copies pre (to_stereo). */
float preR[DSP_MAX_BLOCK], side[DSP_MAX_BLOCK];
bool st, stereo_out;                                       /* stereo_out: the setting in use (switched in the duck) */
bool fresh;                                                /* nothing played since dsp_init: no duck to switch it */
inline void to_mono(int n) { for (int i = 0; i < n; i++) pre[i] = 0.5f * (pre[i] + preR[i]); st = false; }
inline void to_stereo(int n) { for (int i = 0; i < n; i++) preR[i] = pre[i]; st = true; }
struct CabS { float on, level; };                         /* each Cab's (build 139: two, IR engines 0 and 1) */
CabS cabs[IR_ENGINES];
osfx::Eq eq, geq;                                         /* the EQ block, the global EQ */
osfx::Eq cab_cut;                                         /* the cab's low / high cut (Parametric, cuts only) */

constexpr float DUCK_S = 0.008f;
/* the order in use; a new one takes effect at the bottom of a short duck (8 ms out, 8 ms back) of both the
 * chain's input and its output: every block's input glides to near silence before it is moved */
int8_t chain[DSP_CHAIN] = {0, 1, 2, 3, 4, 5, 6, 7};
int chain_len = DSP_BLOCKS;
uint32_t present = 0xFFu;                                  /* v58: the instances in the chain (bit = id) */
float s_duck = 1.0f, s_duck_out = 1.0f;                   /* input and output fades */
int duck_hold = 0;                                         /* blocks the output stays shut after a switch */
constexpr int DUCK_HOLD = 2;                               /* 64 samples: more than any block's latency (~40) */

/* v58: the extra EQs, in the tuner's cached SDRAM (DTCM is full; .tuner is NOLOAD: built in dsp_init by placement new).
 * (The extra OD/FX, Mod, Delay and Reverb instances are engine slots: fx_host.h.) */
struct XMem {
    osfx::Eq eq[2];
    osfx::Eq eq_r, geq_r, xeq_r[2];                        /* build 77: the right sides (stereo) of the EQ, the global
                                                              EQ, the extra EQs */
    float s_in[DSP_MAX_BLOCK], s_a[DSP_MAX_BLOCK];         /* build 83: the Split's input, row A's output */
    osfx::Eq cab2_cut;                                     /* build 139: the second Cab's cuts */
};
/* each EQ's right side ran last block (else it is the left's copy when it starts: up to there both were the same) */
bool r_live[4];                                            /* 0 the EQ, 1 the global EQ, 2..3 the extra EQs */
alignas(8) __attribute__((section(".tuner.dsp"))) unsigned char xraw[sizeof(XMem)];
XMem *X;

/* the OD/FX, Mod, Delay and Reverb instances: each an engine slot (fx_host.h). A type change fades the old engine
 * out (8 ms), then asks for the new one; the host makes it (on the pedal: the main loop loads its module, the block
 * dry meanwhile) and it comes in by itself. An instance that leaves the chain gives its engine up: back, it starts
 * from scratch (empty lines, as before). */
struct FxSlot { int kind; int32_t want; float g; bool out; float w; };   /* w: stereo, the width through it (1 both
                                                              sides as they are, 0 their mix: a mono engine) */
FxSlot fxs[FXH_SLOTS];
float fx_dry[DSP_MAX_BLOCK], fx_dry_r[DSP_MAX_BLOCK];
unsigned fx_flags;                                         /* this block's (fx_engine.h F_CUT) */
unsigned fx_flags_tail;                                    /* build 88: the delays' and reverbs' (dsp_params tails) */
inline unsigned flags_of(const FxSlot &f) { return f.kind == fxe::K_DLY || f.kind == fxe::K_REV ? fx_flags_tail : fx_flags; }

/* build 83: the Split (DSP_SPLIT): each chain entry's row (0 main, 1 A, 2 B: only right after the Split), the rows
 * running (their engines mono), and the Split's on and the Merge's four gains (smoothed: A left, A right, B left,
 * B right) */
int8_t chrow[DSP_CHAIN];
bool in_row;
float split_w0;                                            /* (the Split's on, at this block's start) */
float s_split_on = 0.0f, s_merge[4] = {1.0f, 0.0f, 0.0f, 1.0f};

inline float glide(float cur, float target, float k) { return cur + (target - cur) * k; }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
inline float onoff(float v) { return v > 0.5f ? 1.0f : 0.0f; }
/* build 92: level meters (dsp_params meter): the peak of x[0..n) and m; the chain's signal here (both sides) */
inline float peak(const float *x, int n, float m)
{
    for (int i = 0; i < n; i++) m = __builtin_fmaxf(m, __builtin_fabsf(x[i]));
    return m;
}
inline float sig_peak(int n) { float m = peak(pre, n, 0.0f); return st ? peak(preR, n, m) : m; }
inline void mtr_up(float *mt, int i, float v) { if (v > mt[i]) mt[i] = v; }

/* v60e: the Wah block (kind 8, extra instance 9): a resonant band-pass (TPT state-variable filter) swept by the pedal
 * (k[0], 0 heel .. 1 toe) from the model's heel to its toe frequency, its Q from the heel's to the toe's (real wahs
 * get less peaky as they open), plus a little of the input (the model's leak: the low end and body a real wah lets
 * through, ~-20 dB). k[1] mix with the dry signal, k[2] level (dB). Switched on / off over ~10 ms; off: no cost.
 * The models are rough targets read off published response curves, named by what they sound like:
 *   Classic: the common US wah (~420 Hz .. 2.1 kHz, Q ~5.5 .. 3.5); Vintage: the 60s British one (narrower sweep,
 *   softer peak); Vocal: a boutique high-Q inductor wah (throaty); Wide: a long sweep; Bass: low range, more body. */
inline int wah_model(float t) { int v = (int)(t + 0.5f); return v < 0 || v >= DSP_WAH_MODELS ? 0 : v; }
struct WahModel { float f0, f1, q0, q1, leak, gain; };
const WahModel wah_models[DSP_WAH_MODELS] = {
    {420.0f, 2100.0f, 5.5f, 3.5f, 0.10f, 2.0f},            /* Classic */
    {480.0f, 1600.0f, 3.5f, 2.6f, 0.16f, 1.8f},            /* Vintage */
    {380.0f, 2000.0f, 8.0f, 5.5f, 0.07f, 2.2f},            /* Vocal */
    {280.0f, 3000.0f, 5.0f, 3.0f, 0.10f, 2.0f},            /* Wide */
    {180.0f, 1200.0f, 4.0f, 3.0f, 0.30f, 1.8f},            /* Bass */
};
struct Wah {
    float ic1, ic2, pos, mix, lvl;
    void init() { ic1 = ic2 = pos = mix = 0.0f; lvl = 1.0f; }
    void run(float *x, int n, const dsp_params::dsp_x &px, float k, float inv)
    {
        float want = onoff(px.on);
        if (want == 0.0f && mix == 0.0f) return;
        const WahModel &m = wah_models[wah_model(px.type)];
        float t = clampf(px.k[0], 0.0f, 1.0f);
        float l1 = osm::exp2(clampf(px.k[2], -24.0f, 12.0f) * 0.16609640f);   /* dB -> gain */
        if (mix == 0.0f) { pos = t; ic1 = ic2 = 0.0f; lvl = l1; }
        pos = glide(pos, t, k);
        float m0 = mix, m1 = glide(mix, want, k), l0 = lvl;
        lvl = glide(lvl, l1, k);
        if (m1 < 1e-4f && want == 0.0f) m1 = 0.0f;
        if (m1 > 0.9999f && want == 1.0f) m1 = 1.0f;
        float fc = clampf(m.f0 * osm::exp2(osm::log2(m.f1 / m.f0) * pos), 40.0f, 0.42f * fs_);
        float g = fxt::tanf_(3.14159265f * fc / fs_), kq = 1.0f / (m.q0 + (m.q1 - m.q0) * pos);
        float a1 = 1.0f / (1.0f + g * (g + kq)), a2 = g * a1, a3 = g * a2;
        float wet = clampf(px.k[1], 0.0f, 1.0f), bp = m.gain * kq;
        for (int i = 0; i < n; i++) {
            float v3 = x[i] - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
            float f = (float)(i + 1) * inv, mm = m0 + (m1 - m0) * f, lv = l0 + (lvl - l0) * f;
            float y = x[i] + wet * (bp * v1 + m.leak * x[i] - x[i]);
            x[i] += mm * (y * lv - x[i]);
        }
        mix = m1;
        if (mix == 0.0f) ic1 = ic2 = 0.0f;
    }
};
Wah wah;

} // namespace

extern "C" __attribute__((cold)) void dsp_init(float fs)
{
    fs_ = fs;
    dc.Init(fs);
    wah.init();                                            /* v60e: the Wah block */
    gate.init(fs);
    limiter.init(fs);
    tap_limiter.init(fs);
    eq.init(fs);
    geq.init(fs);
    cab_cut.init(fs);
    X = new (xraw) XMem;
    X->cab2_cut.init(fs);
    for (int i = 0; i < 2; i++) X->eq[i].init(fs);
    fxh_init(fs);
    static const int kinds[FXH_SLOTS] = {fxe::K_OD, fxe::K_OD, fxe::K_OD, fxe::K_MOD, fxe::K_MOD, fxe::K_MOD,
                                         fxe::K_DLY, fxe::K_DLY, fxe::K_DLY, fxe::K_REV, fxe::K_REV};
    for (int i = 0; i < FXH_SLOTS; i++) fxs[i] = {kinds[i], -1, 1.0f, false, 0.0f};
    fx_flags = 0;
    X->eq_r.init(fs); X->geq_r.init(fs);
    for (int i = 0; i < 2; i++) X->xeq_r[i].init(fs);
    for (bool &l : r_live) l = false;
    st = false;
    stereo_out = false;
    fresh = true;
    /* the smoothed controls start where they do at power-on, so a second dsp_init gives the same output */
    s_level = 0.0f;
    s_vol = 1.0f;
    s_gate_on = 1.0f;
    for (AmpS &a : amps) { a.on = 0.0f; a.in = 1.0f; a.out = 1.0f; a.light = 0.0f; }
    for (CabS &c : cabs) { c.on = 0.0f; c.level = 1.0f; }
    for (int k = 0; k < DSP_BLOCKS; k++) chain[k] = (int8_t)k;
    for (int8_t &r : chrow) r = 0;
    chain_len = DSP_BLOCKS;
    in_row = false;
    s_split_on = 0.0f;
    s_merge[0] = s_merge[3] = 1.0f; s_merge[1] = s_merge[2] = 0.0f;
    present = 0xFFu;
    s_duck = s_duck_out = 1.0f;
    duck_hold = 0;
}

extern "C" void dsp_reset(void)
{
    int8_t keep[DSP_CHAIN], keep_row[DSP_CHAIN];
    int n = chain_len;
    bool keep_st = stereo_out;
    for (int k = 0; k < n; k++) { keep[k] = chain[k]; keep_row[k] = chrow[k]; }
    dsp_init(fs_);
    stereo_out = keep_st;                                  /* (as the chain: no duck to switch it again) */
    present = 0;
    for (int k = 0; k < n; k++) { chain[k] = keep[k]; chrow[k] = keep_row[k]; present |= 1u << keep[k]; }   /* (no duck: the level fades in
                                                                                         from 0 anyway) */
    chain_len = n;                                         /* (every engine slot is empty again: they start afresh) */
    for (int a = 0; a < NAM_ENGINES; a++) { nam_reset_at(a); light_reset_at(a); }
}

extern "C" float dsp_amp_light_at(int a) { return amps[a].light; }
extern "C" void dsp_amp_light_jump_at(int a) { amps[a].light_jump = true; }
/* (#98: the main loop's, in flash as its UI_COLD code: ui.h) */
#if defined(__arm__) && !defined(OS_SIM)
#define DSP_COLD __attribute__((section(".res.code"), noinline))
#else
#define DSP_COLD
#endif
extern "C" DSP_COLD void dsp_amp_learn(int a, int on)
{
    AmpLearn &L = learn[a];
    L.on = false;
    if (!on) return;
    L.ki = Kw{}; L.ko = Kw{};
    L.e_in = 0.0f; L.e_out = 0.0f; L.n = 0;
    L.on = true;
}
extern "C" DSP_COLD uint32_t dsp_amp_learn_read(int a, float *e_in, float *e_out)
{
    AmpLearn &L = learn[a];
    uint32_t n;
    do { n = L.n; *e_in = L.e_in; *e_out = L.e_out; } while (n != L.n);   /* (the audio interrupt may add a block) */
    return n;
}
extern "C" float dsp_amp_light(void) { return dsp_amp_light_at(0); }
extern "C" void dsp_amp_light_jump(void) { dsp_amp_light_jump_at(0); }

namespace {

/* ---- the eight blocks: each works in place on pre[] ------------------------------------------- */
struct Ctx { const dsp_params *p; int n; float inv, k_ctl, k_byp; };

void st_gate(const Ctx &c)
{
    const dsp_params *p = c.p;
    float t_gate = onoff(p->gate_on);
    float thr_open = osm::pow10(clampf(p->gate_thresh_db, -90.0f, 0.0f) * 0.05f);
    float thr_close = thr_open * 0.5f;
    float go0 = s_gate_on, go1 = glide(go0, t_gate, c.k_ctl);
    if (t_gate == 0.0f && go1 < 1e-4f) go1 = 0.0f;
    if (go0 == 0.0f && go1 == 0.0f) return;                /* v59h: off (faded out): nothing to run */
    if (st) {                                              /* stereo: detects on the mix, both sides alike */
        for (int i = 0; i < c.n; i++) {
            float x = pre[i], xr = preR[i], g = gate.gain(0.5f * (x + xr), thr_open, thr_close);
            float go = go0 + (go1 - go0) * (float)(i + 1) * c.inv;
            pre[i] = x * g * go + x * (1.0f - go);
            preR[i] = xr * g * go + xr * (1.0f - go);
        }
        s_gate_on = go1;
        return;
    }
    for (int i = 0; i < c.n; i++) {
        float x = pre[i];
        float go = go0 + (go1 - go0) * (float)(i + 1) * c.inv;
        pre[i] = gate.tick(x, thr_open, thr_close) * go + x * (1.0f - go);
    }
    s_gate_on = go1;
}

inline int tidx(float t, int n) { int v = (int)(t + 0.5f); return v < 0 || v >= n ? 0 : v; }
/* an engine block's type: a factory type (0 .. n - 1, as tidx), or an installed module's number as it is (exact in the
 * float: osfx_abi.h OSFX_NUM_BASE ..) */
inline int32_t tval(float t, int n) { return t >= (float)OSFX_NUM_BASE ? (int32_t)t : tidx(t, n); }
inline bool is_mod(int32_t t) { return t >= (int32_t)OSFX_NUM_BASE; }

int slot_of(int inst)                                      /* an instance's engine slot (fx_host.h), or -1 */
{
    switch (inst) {
    case 1: return 0;
    case DSP_X0 + 0: return 1;
    case DSP_X0 + 1: return 2;
    case 5: return 3;
    case DSP_X0 + 4: return 4;
    case DSP_X0 + 5: return 5;
    case 6: return 6;
    case DSP_X0 + 6: return 7;
    case DSP_X0 + 7: return 8;
    case 7: return 9;
    case DSP_X0 + 8: return 10;
    default: return -1;
    }
}

void fx_run2(int s, FxSlot &f, int32_t t, bool on, const float *k, const Ctx &c, int state, bool mono);

/* a type change: the old engine (y: its right side, or none) fades out over 8 ms, then the new one is asked for */
void fx_switch(int s, FxSlot &f, int32_t t, bool on, const float *k, const Ctx &c, float *y)
{
    const int n = c.n;
    if (!f.out) { f.out = true; f.g = 1.0f; }
    for (int i = 0; i < n; i++) fx_dry[i] = pre[i];
    if (y) for (int i = 0; i < n; i++) fx_dry_r[i] = preR[i];
    if (!fxh_process(s, pre, y, n, on, k, c.k_ctl, flags_of(f))) {
        for (int i = 0; i < n; i++) pre[i] = fx_dry[i];
        if (y) for (int i = 0; i < n; i++) preR[i] = fx_dry_r[i];
    }
    float g0 = f.g, g1 = g0 - (float)n / (0.008f * fs_);
    if (g1 < 0.0f) g1 = 0.0f;
    for (int i = 0; i < n; i++) {
        float g = g0 + (g1 - g0) * (float)(i + 1) * c.inv;
        pre[i] = fx_dry[i] + (pre[i] - fx_dry[i]) * g;
        if (y) preR[i] = fx_dry_r[i] + (preR[i] - fx_dry_r[i]) * g;
    }
    f.g = g1;
    if (g1 <= 0.0f) { f.out = false; fxh_want(s, f.kind, t); f.want = t; }
}

/* an engine instance, in place on pre[]: type t (as the params give it), its knobs k */
void fx_run(int inst, bool on, float type, const float *k, const Ctx &c)
{
    int s = slot_of(inst);
    if (s < 0) return;
    FxSlot &f = fxs[s];
    int32_t t = tval(type, fxe::types_of(f.kind));
    int st = fxh_state(s);
    if (f.want < 0 || (st != FXH_READY && t != f.want)) {  /* none yet, or loading / failed another type: this one */
        fxh_want(s, f.kind, t);
        f.want = t; f.out = false;
        st = fxh_state(s);
    }
    /* (build 83: in a row of the Split, or switched to Mono, a stereo engine plays mono) */
    if (stereo_out) { fx_run2(s, f, t, on, k, c, st, in_row || c.p->st_mono[inst] != 0); return; }
    if (st != FXH_READY) return;                           /* loading, or it failed: dry */
    if (t == f.want && !f.out) fxh_process(s, pre, nullptr, c.n, on, k, c.k_ctl, flags_of(f));
    else fx_switch(s, f, t, on, k, c, nullptr);
}
/* fx_run with the stereo output: a stereo engine plays both sides (the chain turns stereo here if it wasn't), a mono
 * one (or none: loading, failed) the mix, to both sides, the chain mono after it. Where that changes while the chain
 * is stereo, the width through the slot (f.w) glides: what is left of the sides passes around it. */
void fx_run2(int s, FxSlot &f, int32_t t, bool on, const float *k, const Ctx &c, int state, bool mono)
{
    const int n = c.n;
    const bool ready = state == FXH_READY, two = ready && fxh_stereo(s) && !mono;
    float w0 = f.w, wt = two ? 1.0f : 0.0f, ws = (float)n / (0.010f * fs_);
    float w1 = w0 < wt ? (w0 + ws > wt ? wt : w0 + ws) : (w0 - ws < wt ? wt : w0 - ws);
    bool around = false;                                   /* the sides passing around a mono engine (gliding) */
    if (!st) {                                             /* the chain is mono here: nothing to glide */
        w1 = wt;
        if (two) to_stereo(n);
    } else if (two) {
        if (w0 < 1.0f || w1 < 1.0f)                        /* (narrowed: widening again) */
            for (int i = 0; i < n; i++) {
                float m = 0.5f * (pre[i] + preR[i]), d = 0.5f * (pre[i] - preR[i]) * (w0 + (w1 - w0) * (float)(i + 1) * c.inv);
                pre[i] = m + d; preR[i] = m - d;
            }
    } else {
        around = w0 > 0.0f || w1 > 0.0f;
        if (around) for (int i = 0; i < n; i++) side[i] = 0.5f * (pre[i] - preR[i]);
        to_mono(n);
    }
    f.w = w1;
    float *y = two ? preR : nullptr;
    if (ready) {
        if (t == f.want && !f.out) fxh_process(s, pre, y, n, on, k, c.k_ctl, flags_of(f));
        else fx_switch(s, f, t, on, k, c, y);
    }
    if (around) {                                          /* the sides around it, narrowing */
        for (int i = 0; i < n; i++) {
            float d = side[i] * (w0 + (w1 - w0) * (float)(i + 1) * c.inv);
            preR[i] = pre[i] - d;
            pre[i] += d;
        }
        st = true;
    }
}
void fx_drop(int inst)                                     /* it left the chain */
{
    int s = slot_of(inst);
    if (s < 0) return;
    fxh_drop(s);
    fxs[s].want = -1; fxs[s].out = false; fxs[s].w = 0.0f;
}
/* the knobs for what plays in a main block's slot (fading out: the old type's): an installed module's own (mk) */
inline const float *knobs_for(int s, float type, int n, const float *own, const float *mk)
{
    int32_t playing = fxs[s].want >= 0 ? fxs[s].want : tval(type, n);
    return is_mod(playing) ? mk : own;
}

void st_drive(const Ctx &c)
{
    const dsp_params *p = c.p;
    /* type 0, the original drive, takes its own three; the others od_k (whichever is playing: fading out, the old) */
    const float dk[4] = {p->drive, p->tone, p->mix, 0.0f};
    int32_t playing = fxs[0].want >= 0 ? fxs[0].want : tval(p->od_type, fxe::TYPES_OD);
    fx_run(1, p->drive_on > 0.5f, p->od_type, playing == 0 ? dk : is_mod(playing) ? p->mk[0] : p->od_k, c);
}

/* amp: NAM on the whole block, input/output gain ramped, crossfaded with the dry path. Build 139: Amp e (NAM engine e)
 * with its on, input and output dB, and engine (0 Native, 1 Light). */
void amp_run(int e, float on, float in_db, float out_db, float light, const Ctx &c)
{
    if (st) to_mono(c.n);                                  /* (a mono block) */
    AmpS &A = amps[e];
    const int n = c.n;
    const float inv = c.inv;
    float ao0 = A.on, ao1 = glide(ao0, onoff(on), c.k_ctl);
    float ai0 = A.in, ai1 = glide(ai0, osm::pow10(clampf(in_db, -24.0f, 24.0f) * 0.05f), c.k_ctl);
    /* (#98: the Output knob is -36..+12 dB; with a model's level match added, the sum may go past it: a quiet capture
     * needs up to about +30 dB) */
    float aq0 = A.out, aq1 = glide(aq0, osm::pow10(clampf(out_db, -60.0f, 40.0f) * 0.05f), c.k_ctl);
    /* v73: Native / Light, crossfaded over 20 ms; each runs only while it is heard, Light from silence when it starts
     * (Native's history is the app's: it prewarms it before asking for Native again, dsp_amp_light) */
    float lt = light > 0.5f ? 1.0f : 0.0f, l0 = A.light, st = (float)n / (fs_ * 0.02f);
    if (A.light_jump && lt != l0) {                        /* issue #49: overload protection, out of its silence */
        A.light_jump = false;
        if (lt > 0.0f) light_reset_at(e);                  /* (Light from silence, as when it starts) */
        l0 = lt;
    }
    float l1 = l0 < lt ? (l0 + st < lt ? l0 + st : lt) : (l0 - st > lt ? l0 - st : lt);
    if (ao0 > 1e-4f || ao1 > 1e-4f) {
        for (int i = 0; i < n; i++) ampbuf[i] = pre[i] * (ai0 + (ai1 - ai0) * (float)(i + 1) * inv);
        AmpLearn &L = learn[e];
        const bool lrn = L.on && ao1 > 0.999f;               /* (#98: Learn Normalize, on the Amp fully in) */
        const float lein = lrn ? kw_energy(L.ki, ampbuf, n) : 0.0f;
        const bool lig = l0 > 0.0f || l1 > 0.0f, nat = l0 < 1.0f || l1 < 1.0f;
        if (lig) {
            if (l0 <= 0.0f) light_reset_at(e);
            light_process_at(e, ampbuf, lightbuf, n);
        }
        if (nat) nam_process_at(e, ampbuf, ampbuf, n);
        if (lig && nat)
            for (int i = 0; i < n; i++) {
                float l = l0 + (l1 - l0) * (float)(i + 1) * inv;
                ampbuf[i] += (lightbuf[i] - ampbuf[i]) * l;
            }
        else if (lig)
            for (int i = 0; i < n; i++) ampbuf[i] = lightbuf[i];
        if (lrn) {
            float eo = kw_energy(L.ko, ampbuf, n);
            if (lein > 1e-5f * (float)n) { L.e_in = L.e_in + lein; L.e_out = L.e_out + eo; L.n = L.n + (uint32_t)n; }
        }
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv, a = ao0 + (ao1 - ao0) * f, g = aq0 + (aq1 - aq0) * f;
            pre[i] = pre[i] * (1.0f - a) + ampbuf[i] * g * a;
        }
    }
    A.on = ao1; A.in = ai1; A.out = aq1; A.light = l1;
}
void st_amp(const Ctx &c)
{
    const dsp_params *p = c.p;
    amp_run(0, p->amp_on, p->amp_in_db, p->amp_out_db, p->amp_light, c);
}

/* cab: IR convolution (block multiple of 32), its low / high cut, level ramped, crossfaded with its input. Build 139:
 * Cab e (IR engine e) */
void cab_run(int e, float on, float level_db, float lcut, float hcut, const Ctx &c)
{
    if (st) to_mono(c.n);
    CabS &C = cabs[e];
    osfx::Eq &cut = e ? X->cab2_cut : cab_cut;
    const int n = c.n;
    const float inv = c.inv;
    float co0 = C.on, co1 = glide(co0, onoff(on), c.k_ctl);
    float cl0 = C.level, cl1 = glide(cl0, osm::pow10(clampf(level_db, -24.0f, 12.0f) * 0.05f), c.k_ctl);
    if ((co0 > 1e-4f || co1 > 1e-4f) && n % IR_BLOCK == 0) {   /* the cab needs whole 32-sample blocks */
        if (co0 <= 1e-4f) { ir_reset_at(e); cut.init(fs_); }   /* coming on: no stale history */
        ir_process_at(e, pre, ampbuf, n);
        /* the cuts: the Parametric EQ with every other band flat (skipped) */
        float hc = hcut > 0.0f ? hcut : 20000.0f;
        const float ck[EQ_K] = {lcut, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, hc, 0};
        cut.process(ampbuf, n, true, EQT_PARAM, ck, c.k_ctl);
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv, a = co0 + (co1 - co0) * f, g = cl0 + (cl1 - cl0) * f;
            pre[i] = pre[i] * (1.0f - a) + ampbuf[i] * g * a;
        }
    }
    C.on = co1; C.level = cl1;
}
void st_cab(const Ctx &c)
{
    const dsp_params *p = c.p;
    cab_run(0, p->cab_on, p->cab_level_db, p->cab_lcut, p->cab_hcut, c);
}

/* an EQ on both sides while the chain is stereo: the right its own state, from the left's where it starts */
void copy_eq(osfx::Eq &d, const osfx::Eq &s)
{
    d = s;
    d.bq.pState = d.state; d.bq.pCoeffs = d.coef;           /* (its own, not the copied pointers) */
    for (int j = 0; j < 2; j++) { d.cut_f[j].bq.pState = d.cut_f[j].state; d.cut_f[j].bq.pCoeffs = d.cut_f[j].coef; }
}
void eq_run(osfx::Eq &l, osfx::Eq &r, int live, float *x, float *xr, int n, bool on, int t, const float *k, float kc)
{
    bool two = xr != nullptr;
    if (two && !r_live[live]) copy_eq(r, l);
    l.process(x, n, on, t, k, kc);
    if (two) r.process(xr, n, on, t, k, kc);
    r_live[live] = two;
}
/* (st is never set with the mono output: then eq_run is the left side alone, as before stereo) */
void st_eq(const Ctx &c)
{
    const dsp_params *p = c.p;
    eq_run(eq, X->eq_r, 0, pre, st ? preR : nullptr, c.n, p->eq_on > 0.5f, tidx(p->eq_type, EQ_TYPES), p->eq_k, c.k_ctl);
}

void st_mod(const Ctx &c)
{
    const dsp_params *p = c.p;
    fx_run(5, p->mod_on > 0.5f, p->mod_type, knobs_for(3, p->mod_type, fxe::TYPES_MOD, p->mod_k, p->mk[1]), c);
}

/* delay: off stops feeding it, so the echoes ring out; time glides */
void st_delay(const Ctx &c)
{
    const dsp_params *p = c.p;
    const float dk[fxe::MAX_NK] = {p->delay_k[0], p->delay_k[1], p->delay_k[2], p->delay_k[3], p->delay_ms};
    fx_run(6, p->delay_on > 0.5f, p->delay_type, knobs_for(6, p->delay_type, fxe::TYPES_DLY, dk, p->mk[2]), c);
}

void st_rev(const Ctx &c)
{
    const dsp_params *p = c.p;
    fx_run(7, p->rev_on > 0.5f, p->rev_type, knobs_for(9, p->rev_type, fxe::TYPES_REV, p->rev_k, p->mk[3]), c);
}

void (*const stage[DSP_BLOCKS])(const Ctx &) = {st_gate, st_drive, st_amp, st_cab, st_eq, st_mod, st_delay, st_rev};

/* v58: a chain instance: one of the eight, or extra instance i with its own params (p->x[i]) and state */

void run_inst(int inst, const Ctx &c)
{
    if (inst < DSP_BLOCKS) { stage[inst](c); return; }
    int i = inst - DSP_X0;
    const dsp_params::dsp_x &x = c.p->x[i];
    bool on = x.on > 0.5f;
    switch (DSP_XKIND(i)) {
    case 4: eq_run(X->eq[i - 2], X->xeq_r[i - 2], i, pre, st ? preR : nullptr, c.n, on, tidx(x.type, EQ_TYPES), x.k, c.k_ctl); break;
    case 8: if (st) to_mono(c.n); wah.run(pre, c.n, x, c.k_ctl, c.inv); break;   /* v60e (mono) */
    case 2: amp_run(1, x.on, x.k[0], x.k[1], x.k[2], c); break;                  /* build 139: the second Amp, Cab */
    case 3: cab_run(1, x.on, x.k[0], x.k[1], x.k[2], c); break;
    default: fx_run(inst, on, x.type, x.k, c); break;      /* OD/FX, Mod, Delay (k[4]: its time), Reverb */
    }
}
/* build 83: the Split at chain[k] (dsp_process runs its rows between these): split_begin returns the end of its rows
 * (the Merge's index), or 0 when it is off (the signal passes, the rows wait); split_row(2) before row B; split_end
 * is the Merge. */
int split_begin(int k, const Ctx &c)
{
    const dsp_params::dsp_x &x = c.p->x[DSP_SPLIT];
    int e = k + 1;
    while (e < chain_len && chrow[e]) e++;
    float so0 = s_split_on, so1 = glide(so0, onoff(x.on), c.k_ctl);
    if (x.on <= 0.5f && so1 < 1e-4f) so1 = 0.0f;
    split_w0 = so0; s_split_on = so1;
    if (so0 == 0.0f && so1 == 0.0f) return -e;             /* off */
    if (st) to_mono(c.n);                                  /* (the rows start from one signal) */
    for (int i = 0; i < c.n; i++) X->s_in[i] = pre[i];
    in_row = true;
    return e;
}
void split_row_b(const Ctx &c)
{
    for (int i = 0; i < c.n; i++) { X->s_a[i] = pre[i]; pre[i] = X->s_in[i]; }
    st = false;
}
void split_end(const Ctx &c)
{
    const dsp_params::dsp_x &x = c.p->x[DSP_SPLIT];
    const int n = c.n;
    in_row = false;
    if (st) to_mono(n);                                    /* (a row is mono; to be sure) */
    float la = osm::pow10(clampf(x.k[0], -60.0f, 12.0f) * 0.05f), lb = osm::pow10(clampf(x.k[1], -60.0f, 12.0f) * 0.05f);
    float pa = clampf(x.k[2], -1.0f, 1.0f), pb = clampf(x.k[3], -1.0f, 1.0f);
    const float tg[4] = {la * (pa <= 0.0f ? 1.0f : 1.0f - pa), la * (pa >= 0.0f ? 1.0f : 1.0f + pa),
                         lb * (pb <= 0.0f ? 1.0f : 1.0f - pb), lb * (pb >= 0.0f ? 1.0f : 1.0f + pb)};
    float g0[4], g1[4];
    for (int q = 0; q < 4; q++) { g0[q] = s_merge[q]; g1[q] = s_merge[q] = glide(g0[q], tg[q], c.k_ctl); }
    const float *in = X->s_in, *a = X->s_a, *b = pre;      /* (row B's output is in pre) */
    const float so0 = split_w0, so1 = s_split_on;
    for (int i = 0; i < n; i++) {
        float f = (float)(i + 1) * c.inv, w = so0 + (so1 - so0) * f;
        float al = g0[0] + (g1[0] - g0[0]) * f, ar = g0[1] + (g1[1] - g0[1]) * f;
        float bl = g0[2] + (g1[2] - g0[2]) * f, br = g0[3] + (g1[3] - g0[3]) * f;
        float l = a[i] * al + b[i] * bl, r = a[i] * ar + b[i] * br;
        l = in[i] + (l - in[i]) * w;
        r = in[i] + (r - in[i]) * w;
        if (stereo_out) { pre[i] = l; preR[i] = r; }
        else pre[i] = 0.5f * (l + r);
    }
    st = stereo_out;
}

/* the chain now holds want[0..n), its rows rows[0..n) */
void chain_set(const int8_t *want, const int8_t *rows, int n)
{
    uint32_t now = 0;
    for (int k = 0; k < n; k++) { chain[k] = want[k]; chrow[k] = rows[k]; now |= 1u << want[k]; }
    chain_len = n;
    uint32_t out = present & ~now;
    for (int b = 0; b < DSP_INST; b++) if (out >> b & 1u) fx_drop(b);
    present = now;
}
bool valid_order(const int8_t *o)
{
    unsigned seen = 0;
    for (int k = 0; k < DSP_BLOCKS; k++) {
        if (o[k] < 0 || o[k] >= DSP_BLOCKS || (seen >> o[k] & 1u)) return false;
        seen |= 1u << o[k];
    }
    return true;
}

} // namespace

/* v59e: a profile: each instance's cycles in the dearest block (dsp_prof; USB 'prof') */
#if defined(__arm__)
static inline uint32_t cyc_now(void) { return *(volatile uint32_t *)0xE0001004u; }   /* DWT_CYCCNT */
#else
static inline uint32_t cyc_now(void) { return 0; }
#endif
static uint32_t prof_cur[DSP_INST], prof_worst[DSP_INST + 1], prof_worst_total;
extern "C" uint32_t dsp_prof(uint32_t *each, int reset)
{
    uint32_t t = prof_worst_total;
    for (int i = 0; i <= DSP_INST; i++) each[i] = prof_worst[i];
    if (reset) prof_worst_total = 0;
    return t;
}
static void dsp_process_(const float *in, float *out, int n, const struct dsp_params *p);
static void stereo_end(float *out, int n, const dsp_params *p, const Ctx &c, float d1, float o0, float o1, float v0,
                       float v1);
extern "C" void dsp_process(const float *in, float *out, int n, const struct dsp_params *p)
{
    uint32_t t0 = cyc_now();
    for (int i = 0; i < DSP_INST; i++) prof_cur[i] = 0;
    dsp_process_(in, out, n, p);
    uint32_t t = cyc_now() - t0;
    if (t > prof_worst_total) {
        uint32_t sum = 0;
        for (int i = 0; i < DSP_INST; i++) { prof_worst[i] = prof_cur[i]; sum += prof_cur[i]; }
        prof_worst[DSP_INST] = t - sum;                    /* the rest: duck, DC, level, global EQ, limiter, clearing */
        prof_worst_total = t;
    }
}
static void cut_off(const dsp_params *p)                   /* v59e: (a preset change, silent) off blocks: off at once */
{
    if (p->gate_on <= 0.5f) s_gate_on = 0.0f;
    if (p->amp_on <= 0.5f) amps[0].on = 0.0f;
    amps[0].light = p->amp_light > 0.5f ? 1.0f : 0.0f;       /* v73: (the app prewarmed Native if it was idle) */
    if (p->cab_on <= 0.5f) cabs[0].on = 0.0f;
    const dsp_params::dsp_x &a2 = p->x[DSP_AMP2], &c2 = p->x[DSP_CAB2];   /* build 139 */
    if (a2.on <= 0.5f) amps[1].on = 0.0f;
    amps[1].light = a2.k[2] > 0.5f ? 1.0f : 0.0f;
    if (c2.on <= 0.5f) cabs[1].on = 0.0f;
    fx_flags = fxe::F_CUT;                                 /* (the engines: off now, this block) */
    fx_flags_tail = p->tails == 2 ? fxe::F_CUT : 0;        /* build 88 (#1): delays and reverbs ring out, or as before */
    if (p->tails == 1)                                     /* Cut: every delay and reverb starts over from silence */
        for (int b = 0; b < DSP_INST; b++) {
            int s = slot_of(b);
            if (s >= 0 && (fxs[s].kind == fxe::K_DLY || fxs[s].kind == fxe::K_REV)) fx_drop(b);
        }
    for (int i = 0; i < DSP_NX; i++) {
        if (p->x[i].on > 0.5f) continue;
        switch (DSP_XKIND(i)) {
        case 8: wah.mix = 0.0f; break;                     /* v60e */
        case 9: s_split_on = 0.0f; break;                  /* build 83 */
        default: break;
        }
    }
}
/* the chain p asks for: *want (the free chain, a valid order or the default), each entry's row; returns its length */
static inline __attribute__((always_inline)) int wanted_chain(const dsp_params *p, const int8_t **want, int8_t *row)
{
    static const int8_t def[DSP_BLOCKS] = {0, 1, 2, 3, 4, 5, 6, 7};
    const int8_t *w = valid_order(p->order) ? p->order : def;
    int n = DSP_BLOCKS;
    if (p->chain_n > 0 && p->chain_n <= DSP_CHAIN) {        /* v58: the free chain (instances, each once) */
        uint32_t seen = 0;
        bool ok = true;
        for (int k = 0; k < p->chain_n; k++) {
            int b = p->chain[k];
            if (b < 0 || b >= DSP_INST || (seen >> b & 1u)) { ok = false; break; }
            seen |= 1u << b;
        }
        if (ok) { w = p->chain; n = p->chain_n; }
    } else if (p->chain_n < 0) n = 0;                       /* (an empty free chain) */
    /* build 83: each entry's row: only the entries right after the Split (free chains) */
    for (int k = 0, in = 0; k < n && k < DSP_CHAIN; k++) {
        int b = w[k], r = w != p->chain || b == DSP_X0 + DSP_SPLIT ? 0 : p->row[b];
        if (b == DSP_X0 + DSP_SPLIT) in = 1;
        else if (r != 1 && r != 2) in = 0;
        row[k] = (int8_t)(in && (r == 1 || r == 2) ? r : 0);
    }
    *want = w;
    return n;
}
/* the chain in use, on pre[] (and preR[]); mt: the meters (NULL: none), pk: the signal's peak coming in. Returns the
 * peak going out. */
static inline __attribute__((always_inline)) float run_chain(const Ctx &c, float *mt, float pk)
{
    const int n = c.n;
    for (int k = 0; k < chain_len; k++) {
        if (chain[k] == DSP_X0 + DSP_SPLIT) {              /* build 83: its rows, then the Merge */
            uint32_t t = cyc_now();
            int e = split_begin(k, c), sb = chain[k];
            prof_cur[sb] += cyc_now() - t;
            if (mt) mtr_up(mt, DSP_MTR_IN(sb), pk);
            if (e > 0) {
                float ps = mt ? peak(pre, n, 0.0f) : 0.0f;  /* (each row starts from the Split's input) */
                for (int r = 1; r <= 2; r++) {
                    if (r == 2) split_row_b(c);
                    pk = ps;
                    for (int j = k + 1; j < e; j++) {
                        if (chrow[j] != r) continue;
                        t = cyc_now(); run_inst(chain[j], c); prof_cur[chain[j]] += cyc_now() - t;
                        if (mt) { mtr_up(mt, DSP_MTR_IN(chain[j]), pk); pk = sig_peak(n); mtr_up(mt, DSP_MTR_OUT(chain[j]), pk); }
                    }
                }
                t = cyc_now(); split_end(c); prof_cur[sb] += cyc_now() - t;
                if (mt) pk = sig_peak(n);
            }
            if (mt) mtr_up(mt, DSP_MTR_OUT(sb), pk);
            k = (e > 0 ? e : -e) - 1;
            continue;
        }
        uint32_t t = cyc_now(); run_inst(chain[k], c); prof_cur[chain[k]] += cyc_now() - t;
        if (mt) { mtr_up(mt, DSP_MTR_IN(chain[k]), pk); pk = sig_peak(n); mtr_up(mt, DSP_MTR_OUT(chain[k]), pk); }
    }
    return pk;
}
static void dsp_process_(const float *in, float *out, int n, const struct dsp_params *p)
{
    if (n > DSP_MAX_BLOCK) n = DSP_MAX_BLOCK;
    fxh_tick();                                            /* (engines asked for: made, where the host does it here) */
    float blk = (float)n / fs_;
    Ctx c = {p, n, 1.0f / (float)n, blk / (blk + 0.010f), blk / (blk + 0.008f)};   /* ~10 ms / 8 ms per block */

    /* chain order: duck, switch while silent, come back */
    const int8_t *want;
    int8_t want_row[DSP_CHAIN];
    int want_n = wanted_chain(p, &want, want_row);
    bool change = want_n != chain_len;
    for (int k = 0; k < want_n && k < chain_len; k++) change |= want[k] != chain[k] || want_row[k] != chrow[k];
    const bool want_st = p->out_stereo > 0.5f;
    if (fresh) { stereo_out = want_st; fresh = false; }
    change |= want_st != stereo_out;                       /* build 77: the output (Mono / Stereo), switched as an order */
    float step = blk / DUCK_S;                             /* linear: to exactly 0, then back */
    if (p->cut) { s_duck = s_duck_out = 0.0f; cut_off(p); }   /* v59e: after a silent pause: from silence; blocks
                                                              the new preset has off are off now (no fade-out run) */
    float d0 = s_duck, o0 = s_duck_out;
    if (change && d0 <= 0.0f && o0 <= 0.0f) {              /* silent: switch here, ramp up from 0 */
        chain_set(want, want_row, want_n);
        if (want_st != stereo_out) {                       /* (the sides start over: each EQ's right from its left) */
            stereo_out = want_st;
            for (bool &l : r_live) l = false;
            for (FxSlot &f : fxs) f.w = 0.0f;
        }
        change = false;
        duck_hold = DUCK_HOLD;
    }
    float d1 = change ? d0 - step : d0 + step;
    d1 = d1 < 0.0f ? 0.0f : d1 > 1.0f ? 1.0f : d1;
    float o1;                                              /* the output follows, opening DUCK_HOLD blocks later */
    if (change) o1 = o0 - step;
    else if (duck_hold > 0) { o1 = 0.0f; duck_hold--; }
    else o1 = o0 + step;
    o1 = o1 < 0.0f ? 0.0f : o1 > 1.0f ? 1.0f : o1;

    for (int i = 0; i < n; i++) pre[i] = dc.Process(in[i]);
    st = false;                                            /* (the chain starts mono: the input) */
    if (d0 != 1.0f || d1 != 1.0f)                                           /* fade the chain's input too, so every block's */
        for (int i = 0; i < n; i++) pre[i] *= d0 + (d1 - d0) * (float)(i + 1) * c.inv;   /* input glides */
    /* build 92: the meters (p->meter): pk follows the signal; an instance's input is what the one before it left */
    float *mt = p->meter, pk = run_chain(c, mt, mt ? sig_peak(n) : 0.0f);
    fx_flags = fx_flags_tail = 0;
    /* build 92: the preset's volume (1 exactly at 0 dB: the output as before, sample for sample) */
    float v0 = s_vol, v1 = glide(v0, p->vol_db == 0.0f ? 1.0f : osm::pow10(clampf(p->vol_db, -60.0f, 24.0f) * 0.05f), c.k_ctl);
    s_vol = v1;
    if (mt) mtr_up(mt, DSP_MTR_CHAIN, pk * v1);
    if (st) { stereo_end(out, n, p, c, d1, o0, o1, v0, v1); return; }

    if (p->tap) {                                          /* before the level, with the output's duck */
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * c.inv;
            p->tap[i] = pre[i] * (o0 + (o1 - o0) * f) * (v0 + (v1 - v0) * f);
        }
        tap_limiter.process(p->tap, n);
        if (p->tap_r) for (int i = 0; i < n; i++) p->tap_r[i] = p->tap[i];
    }
    float t_level = p->level < 0 ? 0 : p->level > 1 ? 1 : p->level;
    float l0 = s_level, l1 = glide(l0, t_level, c.k_ctl);
    for (int i = 0; i < n; i++) {
        float f = (float)(i + 1) * c.inv;
        out[i] = pre[i] * (l0 + (l1 - l0) * f) * (v0 + (v1 - v0) * f);
    }
    if (o0 != 1.0f || o1 != 1.0f)
        for (int i = 0; i < n; i++) out[i] *= o0 + (o1 - o0) * (float)(i + 1) * c.inv;
    s_level = l1;
    s_duck = d1; s_duck_out = o1;
    if (stereo_out) r_live[1] = false;                     /* (the global EQ's right side: not this block) */
    geq.process(out, n, p->geq_on > 0.5f, EQT_PARAM, p->geq_k, c.k_ctl);   /* the outputs only (not the tap) */
    limiter.process(out, n);
    if (p->out_r) for (int i = 0; i < n; i++) p->out_r[i] = out[i];
}
/* the chain ended stereo: the tap, the level, the duck, the global EQ on both sides; the limiters linked */
static void stereo_end(float *out, int n, const dsp_params *p, const Ctx &c, float d1, float o0, float o1, float v0,
                       float v1)
{
    if (p->tap) {
        float *tr = p->tap_r ? p->tap_r : side;            /* (no right tap: limited as a pair anyway, then dropped) */
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * c.inv, g = (o0 + (o1 - o0) * f) * (v0 + (v1 - v0) * f);   /* (build 92: the volume) */
            p->tap[i] = pre[i] * g;
            tr[i] = preR[i] * g;
        }
        tap_limiter.process2(p->tap, tr, n);
    }
    float *outr = p->out_r ? p->out_r : side;
    float t_level = p->level < 0 ? 0 : p->level > 1 ? 1 : p->level;
    float l0 = s_level, l1 = glide(l0, t_level, c.k_ctl);
    for (int i = 0; i < n; i++) {
        float f = (float)(i + 1) * c.inv, g = (l0 + (l1 - l0) * f) * (v0 + (v1 - v0) * f);
        out[i] = pre[i] * g;
        outr[i] = preR[i] * g;
    }
    if (o0 != 1.0f || o1 != 1.0f)
        for (int i = 0; i < n; i++) { float g = o0 + (o1 - o0) * (float)(i + 1) * c.inv; out[i] *= g; outr[i] *= g; }
    s_level = l1;
    s_duck = d1; s_duck_out = o1;
    eq_run(geq, X->geq_r, 1, out, outr, n, p->geq_on > 0.5f, EQT_PARAM, p->geq_k, c.k_ctl);
    limiter.process2(out, outr, n);
}
