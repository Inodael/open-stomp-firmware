/* Chain: DC block (DaisySP) -> gate -> [drive: 4x oversampled asymmetric soft clipper -> tone
 *        (RBJ low-pass) -> dry/driven blend, crossfaded by drive on/off] -> amp (NAM A2-Lite, crossfaded)
 *        -> cab (partitioned IR convolution) -> EQ -> mod -> delay (gliding time, trails) -> reverb -> level
 *        -> global EQ -> peak limiter (transparent below -1 dBFS). EQ: os_fx.h; mod, delay and reverb types:
 *        fx_types.h (the delay line in SDRAM, the mod buffer and the reverb arena in OCRAM). The eight blocks between the DC block and the level run in dsp_params.order
 *        (default as listed); a change of order switches at the bottom of an 8 ms linear duck.
 * Libraries: CMSIS-DSP (FIR interpolate/decimate, biquad), DaisySP (DcBlock). */
#include "os_dsp.h"
#include "os_math.h"
#include "arm_math.h"
#include "Utility/dcblock.h"
#include "os4_fir.h"
#include "nam_a2.h"
#include "nam_light.h"
#include "ir_conv.h"
#include "os_fx.h"
#include "od_fx.h"
#include "fx_types.h"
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
};

/* --- 4x oversampler (CMSIS-DSP polyphase FIR) ------------------------------------------------ */
struct Oversampler {
    arm_fir_interpolate_instance_f32 up;
    arm_fir_decimate_instance_f32 down;
    float up_coef[TAPS];                                   /* x OS: zero-stuffing loses OS x gain */
    float up_state[TAPS / OS + DSP_MAX_BLOCK - 1];
    float down_state[TAPS + OS * DSP_MAX_BLOCK - 1];
    void init(int block) {
        for (int i = 0; i < TAPS; i++) up_coef[i] = os4_fir[i] * OS;
        arm_fir_interpolate_init_f32(&up, OS, TAPS, up_coef, up_state, block);
        arm_fir_decimate_init_f32(&down, TAPS, OS, os4_fir, down_state, OS * block);
    }
};

/* --- soft clipper: rational tanh approximation, slight bias for even harmonics ------------- */
inline float softclip(float x)
{
    if (x > 3.0f) x = 3.0f;
    if (x < -3.0f) x = -3.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
constexpr float BIAS = 0.12f;
const float bias_out = 0.12f * (27.0f + 0.0144f) / (27.0f + 9.0f * 0.0144f);   /* softclip(BIAS) */

/* --- RBJ low-pass through CMSIS biquad (coefficients b0 b1 b2 -a1 -a2, normalised by a0) --- */
struct Tone {
    arm_biquad_cascade_df2T_instance_f32 bq;
    float coef[5], state[2];
    float cur = -1;
    void set(float t) {
        if (t - cur < 0.002f && cur - t < 0.002f) return;
        cur = t;
        float fc = 800.0f * osm::exp2(t * 4.3219f);      /* 800 Hz .. 16 kHz */
        if (fc > 0.45f * fs_) fc = 0.45f * fs_;
        float w = 2.0f * PI_F * fc / fs_, cw = osm::cos(w), sw = osm::sin(w);
        float alpha = sw / (2.0f * 0.7071f), a0 = 1.0f + alpha;
        coef[0] = (1.0f - cw) * 0.5f / a0;
        coef[1] = (1.0f - cw) / a0;
        coef[2] = coef[0];
        coef[3] = 2.0f * cw / a0;                          /* -a1/a0 */
        coef[4] = -(1.0f - alpha) / a0;                    /* -a2/a0 */
    }
    void init() { state[0] = state[1] = 0; cur = -1; set(1.0f); arm_biquad_cascade_df2T_init_f32(&bq, 1, coef, state); }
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
    inline float tick(float x, float thr_open, float thr_close) {
        float a = x < 0 ? -x : x;
        env = a > env ? a : env + (a - env) * k_env_rel;
        if (env > thr_open) open = 1;
        else if (env < thr_close) open = 0;
        g += (open - g) * (open > g ? k_att : k_rel);
        return x * g;
    }
};

/* --- mod, delay, reverb (fx_types.h) ---------------------------------------------------------------- */
__attribute__((section(".sdram"))) float delay_mem[fxt::Delay::LEN];   /* 1 MB */
__attribute__((section(".ocram"))) float mod_mem[fxt::Mod::LEN];       /* 8 KB */
__attribute__((section(".ocram"))) float rev_mem[fxt::ARENA];          /* 184 KB */
fxt::Mod modfx;
fxt::Delay dly;
fxt::Rev rev;

daisysp::DcBlock dc;
Gate gate;
PeakLimiter limiter, tap_limiter;

/* OD/FX: its state (v58: a struct, so the extra instances have their own) */
struct DriveSt {
    Oversampler ovs;
    Tone tone;
    odfx::OdFx od;
    float s_drive_gain, s_comp, s_mix, s_bypass, s_tone;
    int s_od_active;                                      /* OD/FX type playing; a new one comes in after a fade */
    float s_od_fade;                                      /* 1 = that type fully, 0 = the clean signal */
    void init()
    {
        ovs.init(DSP_MAX_BLOCK);
        tone.init();
        od.init(fs_);
        s_od_active = 0; s_od_fade = 1.0f;
        s_drive_gain = 1.0f; s_comp = 1.0f; s_mix = 1.0f; s_bypass = 0.0f; s_tone = 1.0f;
    }
};
DriveSt drv0;

/* smoothed controls (per block, linear ramps inside the block) */
float s_level = 0.0f;
float s_gate_on = 1.0f;
float s_amp_on = 0.0f, s_amp_in = 1.0f, s_amp_out = 1.0f;
float s_light = 0.0f;                     /* v73: 0 Native .. 1 Light (the crossfade between them) */
float pre[DSP_MAX_BLOCK], ampbuf[DSP_MAX_BLOCK], lightbuf[DSP_MAX_BLOCK];
float s_cab_on = 0.0f, s_cab_level = 1.0f;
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
float wet[DSP_MAX_BLOCK], dry[DSP_MAX_BLOCK], od_buf[DSP_MAX_BLOCK];
float up_buf[OS * DSP_MAX_BLOCK];

/* v58: the extra instances (DSP_NX: 2 OD/FX, 2 EQ, 2 Mod, 2 Delay, 1 Reverb), in the tuner's cached SDRAM (DTCM and
 * OCRAM are full; .tuner is NOLOAD: built in dsp_init by placement new); their delay lines (2 x 1 MB) in .looper,
 * taken from the looper (main.c LOOP_CAP) */
struct XMem {
    DriveSt drv[2];
    osfx::Eq eq[2];
    fxt::Mod mod[2];
    fxt::Delay dly[2];
    fxt::Rev rev[1];
    float mod_mem[2][fxt::Mod::LEN];
    float rev_mem[fxt::ARENA];
};
alignas(8) __attribute__((section(".tuner.dsp"))) unsigned char xraw[sizeof(XMem)];
XMem *X;
__attribute__((section(".looper.dly"))) float xdly_mem[2][fxt::Delay::LEN];
/* a delay line or reverb arena that left the chain: cleared a slice per block while it is out, so it comes back
 * silent (0: delay, 1, 2: the extra delays, 3: reverb, 4: the extra reverb) */
constexpr uint32_t CLR_SLICE = 2048;                       /* floats a block (8 KB: ~85 ms for a 1 MB line) */
struct Clr { int inst; float *mem; uint32_t len, pos; bool dirty; };
Clr clr[5];

inline float glide(float cur, float target, float k) { return cur + (target - cur) * k; }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
inline float onoff(float v) { return v > 0.5f ? 1.0f : 0.0f; }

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
    dly.init(delay_mem, fs);
    drv0.init();
    limiter.init(fs);
    tap_limiter.init(fs);
    eq.init(fs);
    geq.init(fs);
    cab_cut.init(fs);
    modfx.init(mod_mem, fs);
    rev.init(rev_mem, fs);
    X = new (xraw) XMem;                                  /* (default-initialised: the buffers are cleared below) */
    for (int i = 0; i < 2; i++) {
        X->drv[i].init();
        X->eq[i].init(fs);
        X->mod[i].init(X->mod_mem[i], fs);
        fxt::Delay &d = X->dly[i];                         /* (its line: cleared by clear_absent, not here) */
        d.fs = fs; d.r.b = xdly_mem[i]; d.r.mask = fxt::Delay::LEN - 1; d.r.w = 0;
        d.type = -1; d.amt = 0; d.send = d.mix = d.fb = 0; d.d = -1;
    }
    X->rev[0].init(X->rev_mem, fs);
    clr[0] = {6, delay_mem, fxt::Delay::LEN, 0, false};
    clr[1] = {DSP_X0 + 6, xdly_mem[0], fxt::Delay::LEN, 0, true};   /* (SDRAM holds anything at power-on) */
    clr[2] = {DSP_X0 + 7, xdly_mem[1], fxt::Delay::LEN, 0, true};
    clr[3] = {7, rev_mem, (uint32_t)fxt::ARENA, 0, false};
    clr[4] = {DSP_X0 + 8, X->rev_mem, (uint32_t)fxt::ARENA, 0, false};
    /* the smoothed controls start where they do at power-on, so a second dsp_init gives the same output */
    s_level = 0.0f;
    s_gate_on = 1.0f;
    s_amp_on = 0.0f; s_amp_in = 1.0f; s_amp_out = 1.0f; s_cab_on = 0.0f; s_cab_level = 1.0f;
    s_light = 0.0f;
    for (int k = 0; k < DSP_BLOCKS; k++) chain[k] = (int8_t)k;
    chain_len = DSP_BLOCKS;
    present = 0xFFu;
    s_duck = s_duck_out = 1.0f;
    duck_hold = 0;
}

extern "C" void dsp_reset(void)
{
    int8_t keep[DSP_CHAIN];
    int n = chain_len;
    for (int k = 0; k < n; k++) keep[k] = chain[k];
    dsp_init(fs_);
    present = 0;
    for (int k = 0; k < n; k++) { chain[k] = keep[k]; present |= 1u << keep[k]; }   /* (no duck: the level fades in
                                                                                         from 0 anyway) */
    chain_len = n;
    for (Clr &k : clr)                                      /* a copy's line in the chain: clear now (out: later) */
        if (k.dirty && (present >> k.inst & 1u)) { for (uint32_t j = 0; j < k.len; j++) k.mem[j] = 0.0f; k.dirty = false; }
    nam_reset();
    light_reset();
}

extern "C" float dsp_amp_light(void) { return s_light; }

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
    for (int i = 0; i < c.n; i++) {
        float x = pre[i];
        float go = go0 + (go1 - go0) * (float)(i + 1) * c.inv;
        pre[i] = gate.tick(x, thr_open, thr_close) * go + x * (1.0f - go);
    }
    s_gate_on = go1;
}

void drive_run(DriveSt &d, float on, float drv, float tn, float mx, float type, const float *od_k, const Ctx &c)
{
    const int n = c.n;
    const float inv = c.inv;
    float drive = drv < 0 ? 0 : drv > 1 ? 1 : drv;
    float t_gain = osm::pow10(2.0f * drive);               /* 0..40 dB */
    float t_comp = osm::pow10(-0.8f * drive);              /* = t_gain^-0.4: rough loudness compensation */
    float t_mix = mx < 0 ? 0 : mx > 1 ? 1 : mx;
    float t_byp = 1.0f - onoff(on);
    d.s_tone = glide(d.s_tone, tn, c.k_ctl);
    d.tone.set(d.s_tone);
    float g0 = d.s_drive_gain, g1 = glide(g0, t_gain, c.k_ctl);
    float c0 = d.s_comp, c1 = glide(c0, t_comp, c.k_ctl);
    float m0 = d.s_mix, m1 = glide(m0, t_mix, c.k_ctl);
    float b0 = d.s_bypass, b1 = glide(b0, t_byp, c.k_byp);
    if (t_byp >= 1.0f && b0 >= 0.9999f) {                  /* v59e: off (and faded out): the signal as it is, nothing
                                                              to run (an off OD/FX cost its full ~10 % before) */
        d.s_drive_gain = g1; d.s_comp = c1; d.s_mix = m1; d.s_bypass = 1.0f;
        return;
    }
    for (int i = 0; i < n; i++) {
        float x = pre[i];
        dry[i] = x;
        float g = g0 + (g1 - g0) * (float)(i + 1) * inv;
        wet[i] = x * g;
    }
    /* type: a new one fades in from the clean signal after the old one has faded out (8 ms each) */
    int want = (int)(type + 0.5f);
    if (want < 0 || want >= odfx::T_COUNT) want = 0;
    float step = (float)n / fs_ / 0.008f, f0 = d.s_od_fade, f1;
    if (want != d.s_od_active) {
        f1 = f0 - step;
        if (f1 <= 0.0f) { f1 = 0.0f; d.s_od_active = want; }
    } else {
        f1 = f0 + step > 1.0f ? 1.0f : f0 + step;
    }
    if (d.s_od_active == odfx::T_DRIVE) {
        /* drive at 4x */
        arm_fir_interpolate_f32(&d.ovs.up, wet, up_buf, (uint32_t)n);
        for (int i = 0; i < OS * n; i++) up_buf[i] = softclip(up_buf[i] + BIAS) - bias_out;
        arm_fir_decimate_f32(&d.ovs.down, up_buf, wet, (uint32_t)(OS * n));
        /* tone */
        arm_biquad_cascade_df2T_f32(&d.tone.bq, wet, wet, (uint32_t)n);
        /* blend */
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv;
            float cc = c0 + (c1 - c0) * f, m = m0 + (m1 - m0) * f;
            od_buf[i] = dry[i] * (1.0f - m) + wet[i] * cc * m;
        }
    } else {
        d.od.process(d.s_od_active, od_k, dry, od_buf, n, c.k_ctl, &d.ovs.up, &d.ovs.down, up_buf);
    }
    /* type fade, drive on/off */
    bool fading = f0 != 1.0f || f1 != 1.0f;
    for (int i = 0; i < n; i++) {
        float f = (float)(i + 1) * inv, b = b0 + (b1 - b0) * f;
        float processed = od_buf[i];
        if (fading) processed = dry[i] + (processed - dry[i]) * (f0 + (f1 - f0) * f);
        pre[i] = processed * (1.0f - b) + dry[i] * b;
    }
    d.s_drive_gain = g1; d.s_comp = c1; d.s_mix = m1; d.s_bypass = b1;
    d.s_od_fade = f1;
}
void st_drive(const Ctx &c)
{
    const dsp_params *p = c.p;
    drive_run(drv0, p->drive_on, p->drive, p->tone, p->mix, p->od_type, p->od_k, c);
}

/* amp: NAM on the whole block, input/output gain ramped, crossfaded with the dry path */
void st_amp(const Ctx &c)
{
    const dsp_params *p = c.p;
    const int n = c.n;
    const float inv = c.inv;
    float ao0 = s_amp_on, ao1 = glide(ao0, onoff(p->amp_on), c.k_ctl);
    float ai0 = s_amp_in, ai1 = glide(ai0, osm::pow10(clampf(p->amp_in_db, -24.0f, 24.0f) * 0.05f), c.k_ctl);
    float aq0 = s_amp_out, aq1 = glide(aq0, osm::pow10(clampf(p->amp_out_db, -36.0f, 12.0f) * 0.05f), c.k_ctl);
    /* v73: Native / Light, crossfaded over 20 ms; each runs only while it is heard, Light from silence when it starts
     * (Native's history is the app's: it prewarms it before asking for Native again, dsp_amp_light) */
    float lt = p->amp_light > 0.5f ? 1.0f : 0.0f, l0 = s_light, st = (float)n / (fs_ * 0.02f);
    float l1 = l0 < lt ? (l0 + st < lt ? l0 + st : lt) : (l0 - st > lt ? l0 - st : lt);
    if (ao0 > 1e-4f || ao1 > 1e-4f) {
        for (int i = 0; i < n; i++) ampbuf[i] = pre[i] * (ai0 + (ai1 - ai0) * (float)(i + 1) * inv);
        const bool lig = l0 > 0.0f || l1 > 0.0f, nat = l0 < 1.0f || l1 < 1.0f;
        if (lig) {
            if (l0 <= 0.0f) light_reset();
            light_process(ampbuf, lightbuf, n);
        }
        if (nat) nam_process(ampbuf, ampbuf, n);
        if (lig && nat)
            for (int i = 0; i < n; i++) {
                float l = l0 + (l1 - l0) * (float)(i + 1) * inv;
                ampbuf[i] += (lightbuf[i] - ampbuf[i]) * l;
            }
        else if (lig)
            for (int i = 0; i < n; i++) ampbuf[i] = lightbuf[i];
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv, a = ao0 + (ao1 - ao0) * f, g = aq0 + (aq1 - aq0) * f;
            pre[i] = pre[i] * (1.0f - a) + ampbuf[i] * g * a;
        }
    }
    s_amp_on = ao1; s_amp_in = ai1; s_amp_out = aq1; s_light = l1;
}

/* cab: IR convolution (block multiple of 32), its low / high cut, level ramped, crossfaded with its input */
void st_cab(const Ctx &c)
{
    const dsp_params *p = c.p;
    const int n = c.n;
    const float inv = c.inv;
    float co0 = s_cab_on, co1 = glide(co0, onoff(p->cab_on), c.k_ctl);
    float cl0 = s_cab_level, cl1 = glide(cl0, osm::pow10(clampf(p->cab_level_db, -24.0f, 12.0f) * 0.05f), c.k_ctl);
    if ((co0 > 1e-4f || co1 > 1e-4f) && n % IR_BLOCK == 0) {   /* the cab needs whole 32-sample blocks */
        if (co0 <= 1e-4f) { ir_reset(); cab_cut.init(fs_); }   /* coming on: no stale history */
        ir_process(pre, ampbuf, n);
        /* the cuts: the Parametric EQ with every other band flat (skipped) */
        float hc = p->cab_hcut > 0.0f ? p->cab_hcut : 20000.0f;
        const float ck[EQ_K] = {p->cab_lcut, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, hc, 0};
        cab_cut.process(ampbuf, n, true, EQT_PARAM, ck, c.k_ctl);
        for (int i = 0; i < n; i++) {
            float f = (float)(i + 1) * inv, a = co0 + (co1 - co0) * f, g = cl0 + (cl1 - cl0) * f;
            pre[i] = pre[i] * (1.0f - a) + ampbuf[i] * g * a;
        }
    }
    s_cab_on = co1; s_cab_level = cl1;
}

void st_eq(const Ctx &c)
{
    const dsp_params *p = c.p;
    int t = (int)(p->eq_type + 0.5f);
    eq.process(pre, c.n, p->eq_on > 0.5f, t >= 0 && t < EQ_TYPES ? t : EQT_PARAM, p->eq_k, c.k_ctl);
}

void st_mod(const Ctx &c)
{
    const dsp_params *p = c.p;
    modfx.process(pre, c.n, p->mod_on > 0.5f, (int)(p->mod_type + 0.5f), p->mod_k, c.k_ctl);
}

/* delay: off stops feeding it, so the echoes ring out; time glides */
void st_delay(const Ctx &c)
{
    const dsp_params *p = c.p;
    dly.process(pre, c.n, p->delay_on > 0.5f, (int)(p->delay_type + 0.5f), p->delay_ms, p->delay_k, c.k_ctl);
}

void st_rev(const Ctx &c)
{
    const dsp_params *p = c.p;
    rev.process(pre, c.n, p->rev_on > 0.5f, (int)(p->rev_type + 0.5f), p->rev_k, c.k_ctl);
}

void (*const stage[DSP_BLOCKS])(const Ctx &) = {st_gate, st_drive, st_amp, st_cab, st_eq, st_mod, st_delay, st_rev};

/* v58: a chain instance: one of the eight, or extra instance i with its own params (p->x[i]) and state */
inline int tidx(float t, int n) { int v = (int)(t + 0.5f); return v < 0 || v >= n ? 0 : v; }

void run_inst(int inst, const Ctx &c)
{
    if (inst < DSP_BLOCKS) { stage[inst](c); return; }
    int i = inst - DSP_X0;
    const dsp_params::dsp_x &x = c.p->x[i];
    bool on = x.on > 0.5f;
    switch (DSP_XKIND(i)) {
    case 1: drive_run(X->drv[i], x.on, x.k[0], x.k[1], x.k[2], x.type, x.k, c); break;
    case 4: X->eq[i - 2].process(pre, c.n, on, tidx(x.type, EQ_TYPES), x.k, c.k_ctl); break;
    case 5: X->mod[i - 4].process(pre, c.n, on, tidx(x.type, fxt::MOD_TYPES), x.k, c.k_ctl); break;
    case 6: X->dly[i - 6].process(pre, c.n, on, tidx(x.type, fxt::DLY_TYPES), x.k[4], x.k, c.k_ctl); break;
    case 8: wah.run(pre, c.n, x, c.k_ctl, c.inv); break;   /* v60e */
    default: X->rev[0].process(pre, c.n, on, tidx(x.type, fxt::REV_TYPES), x.k, c.k_ctl); break;
    }
}
fxt::Delay *dly_of(int inst) { return inst == 6 ? &dly : &X->dly[inst - DSP_X0 - 6]; }
fxt::Rev *rev_of(int inst) { return inst == 7 ? &rev : &X->rev[0]; }
fxt::Mod *mod_of(int inst) { return inst == 5 ? &modfx : inst == DSP_X0 + 4 ? &X->mod[0] : inst == DSP_X0 + 5 ? &X->mod[1] : nullptr; }
/* an instance comes into the chain: a delay / reverb starts from scratch (a line not clear yet: it waits, bypassed,
 * v59d); a mod starts again (its own short line is cleared at once) */
void came_in(int inst)
{
    for (Clr &k : clr) {
        if (k.inst != inst) continue;
        /* v59d: its line not clear yet (it left the chain not long ago, or since power-on): not all at once here (1 MB in
         * one block: the DSP overloaded and its relief switched the Amp off on a preset change); it sits out (bypassed)
         * while clear_absent finishes it, a few slices a block, ~60 ms for a delay line */
        if (inst == 6 || inst == DSP_X0 + 6 || inst == DSP_X0 + 7) {
            fxt::Delay *d = dly_of(inst);
            d->type = -1; d->amt = 0; d->send = d->mix = d->fb = 0; d->d = -1; d->r.w = 0;
        } else {
            fxt::Rev *r = rev_of(inst);
            r->type = -1; r->amt = 0; r->send = r->mix = 0; r->idle = 0; r->clr = -1;
        }
    }
    if (fxt::Mod *m = mod_of(inst)) { m->type = -1; m->amt = 0.0f; }
}
/* the chain now holds want[0..n) */
void chain_set(const int8_t *want, int n)
{
    uint32_t now = 0;
    for (int k = 0; k < n; k++) { chain[k] = want[k]; now |= 1u << want[k]; }
    chain_len = n;
    uint32_t in = now & ~present, out = present & ~now;
    for (int b = 0; b < DSP_INST; b++) if (in >> b & 1u) came_in(b);
    for (Clr &k : clr) if (out >> k.inst & 1u) { k.dirty = true; k.pos = 0; }
    present = now;
}
void clear_absent(void)                                    /* a slice of the first line not clear yet: one in the */
{                                                          /* chain waiting for it first (two slices), else one out */
    for (int pass = 0; pass < 2; pass++)
        for (Clr &k : clr) {
            bool in = present >> k.inst & 1u;
            if (!k.dirty || in != (pass == 0)) continue;
            uint32_t e = k.pos + CLR_SLICE * (in ? 2u : 1u);
            if (e > k.len) e = k.len;
            for (uint32_t j = k.pos; j < e; j++) k.mem[j] = 0.0f;
            k.pos = e;
            if (e >= k.len) k.dirty = false;
            return;                                        /* (one slice a block: ~1.5 % of it) */
        }
}
static bool waiting(int inst)                              /* v59d: in the chain, its line still being cleared */
{
    for (Clr &k : clr) if (k.inst == inst && k.dirty) return true;
    return false;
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
    if (p->drive_on <= 0.5f) drv0.s_bypass = 1.0f;
    if (p->amp_on <= 0.5f) s_amp_on = 0.0f;
    s_light = p->amp_light > 0.5f ? 1.0f : 0.0f;             /* v73: (the app prewarmed Native if it was idle) */
    if (p->cab_on <= 0.5f) s_cab_on = 0.0f;
    if (p->mod_on <= 0.5f) { modfx.amt = 0.0f; modfx.warm = 0; }
    if (p->rev_on <= 0.5f) { rev.send = 0.0f; rev.idle = 2000; }
    for (int i = 0; i < DSP_NX; i++) {
        if (p->x[i].on > 0.5f) continue;
        switch (DSP_XKIND(i)) {
        case 1: X->drv[i].s_bypass = 1.0f; break;
        case 5: X->mod[i - 4].amt = 0.0f; X->mod[i - 4].warm = 0; break;
        case 7: X->rev[0].send = 0.0f; X->rev[0].idle = 2000; break;
        case 8: wah.mix = 0.0f; break;                     /* v60e */
        default: break;
        }
    }
}
static void dsp_process_(const float *in, float *out, int n, const struct dsp_params *p)
{
    if (n > DSP_MAX_BLOCK) n = DSP_MAX_BLOCK;
    float blk = (float)n / fs_;
    Ctx c = {p, n, 1.0f / (float)n, blk / (blk + 0.010f), blk / (blk + 0.008f)};   /* ~10 ms / 8 ms per block */

    /* chain order: duck, switch while silent, come back */
    static const int8_t def[DSP_BLOCKS] = {0, 1, 2, 3, 4, 5, 6, 7};
    const int8_t *want = valid_order(p->order) ? p->order : def;
    int want_n = DSP_BLOCKS;
    if (p->chain_n > 0 && p->chain_n <= DSP_CHAIN) {        /* v58: the free chain (instances, each once) */
        uint32_t seen = 0;
        bool ok = true;
        for (int k = 0; k < p->chain_n; k++) {
            int b = p->chain[k];
            if (b < 0 || b >= DSP_INST || (seen >> b & 1u)) { ok = false; break; }
            seen |= 1u << b;
        }
        if (ok) { want = p->chain; want_n = p->chain_n; }
    } else if (p->chain_n < 0) want_n = 0;                  /* (an empty free chain) */
    bool change = want_n != chain_len;
    for (int k = 0; k < want_n && k < chain_len; k++) change |= want[k] != chain[k];
    float step = blk / DUCK_S;                             /* linear: to exactly 0, then back */
    if (p->cut) { s_duck = s_duck_out = 0.0f; cut_off(p); }   /* v59e: after a silent pause: from silence; blocks
                                                              the new preset has off are off now (no fade-out run) */
    float d0 = s_duck, o0 = s_duck_out;
    if (change && d0 <= 0.0f && o0 <= 0.0f) {              /* silent: switch here, ramp up from 0 */
        chain_set(want, want_n);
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
    if (d0 != 1.0f || d1 != 1.0f)                                           /* fade the chain's input too, so every block's */
        for (int i = 0; i < n; i++) pre[i] *= d0 + (d1 - d0) * (float)(i + 1) * c.inv;   /* input glides */
    for (int k = 0; k < chain_len; k++)                    /* (v59d: waiting: bypassed) */
        if (!waiting(chain[k])) { uint32_t t = cyc_now(); run_inst(chain[k], c); prof_cur[chain[k]] += cyc_now() - t; }
    clear_absent();

    if (p->tap) {                                          /* before the level, with the output's duck */
        for (int i = 0; i < n; i++) p->tap[i] = pre[i] * (o0 + (o1 - o0) * (float)(i + 1) * c.inv);
        tap_limiter.process(p->tap, n);
    }
    float t_level = p->level < 0 ? 0 : p->level > 1 ? 1 : p->level;
    float l0 = s_level, l1 = glide(l0, t_level, c.k_ctl);
    for (int i = 0; i < n; i++) out[i] = pre[i] * (l0 + (l1 - l0) * (float)(i + 1) * c.inv);
    if (o0 != 1.0f || o1 != 1.0f)
        for (int i = 0; i < n; i++) out[i] *= o0 + (o1 - o0) * (float)(i + 1) * c.inv;
    s_level = l1;
    s_duck = d1; s_duck_out = o1;
    geq.process(out, n, p->geq_on > 0.5f, EQT_PARAM, p->geq_k, c.k_ctl);   /* the outputs only (not the tap) */
    limiter.process(out, n);
}
