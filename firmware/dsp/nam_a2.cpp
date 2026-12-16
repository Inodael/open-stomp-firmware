#include "nam_a2.h"

namespace {

constexpr int MAX_LAYERS = 32;
constexpr int MAX_C = 8;
constexpr int MAX_WEIGHTS = 4096;      /* A2-Lite (C=3): 1,870 */
constexpr int RING_POOL = 24576;       /* floats: A2-Lite (C=3) with 32-frame blocks needs 21,282 */
/* v73: one arena for the weights, then the history, then (nam_spare) what the model leaves: the Light amp's state
 * (nam_light.cpp). Before v73 the weights and the history were two arrays of the same total size. */
constexpr int ARENA = MAX_WEIGHTS + RING_POOL;
constexpr int MAX_HEAD_K = 32;

struct Layer {
    int k, d;
    float slope;
    const float *conv_w, *conv_b, *mix_w, *l1_w, *l1_b;
    float *ring;                       /* size frames x C: look-back + one block */
    uint32_t size;
    uint32_t wp;                       /* frame index where the next sample is written */
};

struct Model {
    int C = 0, L = 0, head_k = 0;
    float head_scale = 0, sample_rate = 0;
    char name[32] = {};
    const float *rech_w = nullptr, *head_w = nullptr;
    float head_b = 0;
    Layer layers[MAX_LAYERS];
    uint32_t t = 0;                    /* sample counter (ring write position) */
    float hring[MAX_HEAD_K * MAX_C];   /* head input history, head_k frames (power of two) */
    uint32_t hmask = 0;
    uint32_t ring_used = 0;
    int loaded = 0;
};

/* build 139: an engine per Amp (NAM_ENGINES): engine 0 in DTCM (as before), engine 1 (the second Amp) in OCRAM */
constexpr int MAXB = 32;               /* frames per internal block (ring headroom) */
struct Eng {
    Model M;
    float *arena;                      /* ARENA floats: the weights, then the history, then (nam_spare) the rest */
    float *ring_pool;                  /* moved to just after the model's weights by nam_load */
    uint32_t n_weights;
    float A_[MAXB * MAX_C], Z_[MAXB * MAX_C], HS_[MAXB * MAX_C];   /* each its own: a main-loop prewarm of one engine
                                                                    may be interrupted by the audio running another */
};
float arena0[ARENA];
__attribute__((section(".ocram.nam1"), aligned(8))) float arena1[ARENA];
Eng eng0;                              /* (zero-initialized, so not in .data: E() points them at their arenas) */
__attribute__((section(".ocram.nam1"))) Eng eng1;
Eng &E(int e)
{
    Eng &g = e == 1 ? eng1 : eng0;
    if (!g.arena) { g.arena = e == 1 ? arena1 : arena0; g.ring_pool = g.arena + MAX_WEIGHTS; }
    return g;
}

uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
float rdf(const uint8_t *p) { uint32_t u = rd32(p); float f; __builtin_memcpy(&f, &u, 4); return f; }
uint32_t pow2_at_least(uint32_t n) { uint32_t p = 1; while (p < n) p <<= 1; return p; }

/* Block version, layer by layer. Same arithmetic per output as the per-sample form (bias + mixin,
 * then taps in order, inputs in order), so results are bit-identical; but within a layer four
 * samples share each tap's weights (kept in registers) and read consecutive history frames. */

inline uint32_t wrapped(const Layer &ly, uint32_t pos, uint32_t back)
{
    /* pos < size, back <= size: (pos - back) mod size */
    return pos >= back ? pos - back : pos + ly.size - back;
}

template <int C>
inline void taps4(const Layer &ly, uint32_t p0 /* frame of the first of the 4 samples */, float *z /* 4*C */)
{
    float acc[4][C];
    for (int u = 0; u < 4; u++)
        for (int o = 0; o < C; o++) acc[u][o] = z[u * C + o];
    const float *w = ly.conv_w;
    for (int j = 0; j < ly.k; j++, w += C * C) {
        float wl[C * C];
        for (int q = 0; q < C * C; q++) wl[q] = w[q];
        uint32_t i0 = wrapped(ly, p0, (uint32_t)((ly.k - 1 - j) * ly.d));
        const float *h[4];
        if (i0 + 3 < ly.size) {
            const float *b = ly.ring + i0 * C;
            h[0] = b; h[1] = b + C; h[2] = b + 2 * C; h[3] = b + 3 * C;
        } else {
            for (int u = 0; u < 4; u++) {
                uint32_t i = i0 + (uint32_t)u;
                h[u] = ly.ring + (i >= ly.size ? i - ly.size : i) * C;
            }
        }
        for (int u = 0; u < 4; u++)
            for (int o = 0; o < C; o++) {
                float a = acc[u][o];
                for (int i = 0; i < C; i++) a += wl[o * C + i] * h[u][i];
                acc[u][o] = a;
            }
    }
    for (int u = 0; u < 4; u++)
        for (int o = 0; o < C; o++) z[u * C + o] = acc[u][o];
}

template <int C>
inline void taps1(const Layer &ly, uint32_t p, float *z)
{
    const float *w = ly.conv_w;
    for (int j = 0; j < ly.k; j++, w += C * C) {
        const float *h = ly.ring + wrapped(ly, p, (uint32_t)((ly.k - 1 - j) * ly.d)) * C;
        for (int o = 0; o < C; o++) {
            float a = z[o];
            for (int i = 0; i < C; i++) a += w[o * C + i] * h[i];
            z[o] = a;
        }
    }
}

template <int C>
void run_block(Eng &e, const float *in, float *out, int n)
{
    Model &m = e.M;
    const uint32_t t = m.t;
    float *A = e.A_, *Z = e.Z_, *HS = e.HS_;
    for (int s = 0; s < n; s++)
        for (int c = 0; c < C; c++) { A[s * C + c] = m.rech_w[c] * in[s]; HS[s * C + c] = 0.0f; }
    for (int l = 0; l < m.L; l++) {
        Layer &ly = m.layers[l];
        for (int s = 0; s < n; s++) {
            uint32_t i = ly.wp + (uint32_t)s;
            float *cur = ly.ring + (i >= ly.size ? i - ly.size : i) * C;
            for (int c = 0; c < C; c++) cur[c] = A[s * C + c];
        }
        for (int s = 0; s < n; s++)
            for (int o = 0; o < C; o++) Z[s * C + o] = ly.conv_b[o] + ly.mix_w[o] * in[s];
        int s = 0;
        for (; s + 4 <= n; s += 4) {
            uint32_t p = ly.wp + (uint32_t)s;
            taps4<C>(ly, p >= ly.size ? p - ly.size : p, Z + s * C);
        }
        for (; s < n; s++) {
            uint32_t p = ly.wp + (uint32_t)s;
            taps1<C>(ly, p >= ly.size ? p - ly.size : p, Z + s * C);
        }
        ly.wp += (uint32_t)n;
        if (ly.wp >= ly.size) ly.wp -= ly.size;
        float l1w[C * C], l1b[C];
        for (int q = 0; q < C * C; q++) l1w[q] = ly.l1_w[q];
        for (int c = 0; c < C; c++) l1b[c] = ly.l1_b[c];
        const float slope = ly.slope;
        for (int s2 = 0; s2 < n; s2++) {
            float act[C];
            for (int c = 0; c < C; c++) {
                float v = Z[s2 * C + c];
                v = v > 0.0f ? v : slope * v;
                act[c] = v;
                HS[s2 * C + c] += v;
            }
            for (int o = 0; o < C; o++) {
                float acc = A[s2 * C + o] + l1b[o];
                for (int i = 0; i < C; i++) acc += l1w[o * C + i] * act[i];
                A[s2 * C + o] = acc;
            }
        }
    }
    for (int s = 0; s < n; s++) {
        const uint32_t ts = t + (uint32_t)s;
        float *hcur = m.hring + (ts & m.hmask) * C;
        for (int c = 0; c < C; c++) hcur[c] = HS[s * C + c];
        float y = m.head_b;
        const float *hw = m.head_w;
        for (int j = 0; j < m.head_k; j++, hw += C) {
            const float *h = m.hring + ((ts - (uint32_t)(m.head_k - 1 - j)) & m.hmask) * C;
            for (int i = 0; i < C; i++) y += hw[i] * h[i];
        }
        out[s] = m.head_scale * y;
    }
    m.t = t + (uint32_t)n;
}

template <int C>
void run(Eng &e, const float *in, float *out, int n)
{
    while (n > 0) {
        int b = n > MAXB ? MAXB : n;
        run_block<C>(e, in, out, b);
        in += b; out += b; n -= b;
    }
}

} // namespace

extern "C" int nam_validate(const void *blob, size_t len)
{
    const uint8_t *p = (const uint8_t *)blob;
    if (len < 60 || p[0] != 'O' || p[1] != 'S' || p[2] != 'N' || p[3] != 'M' || rd32(p + 4) != 1) return -1;
    uint32_t C = rd32(p + 8), L = rd32(p + 12), hk = rd32(p + 16);
    if (C < 1 || C > MAX_C || L < 1 || L > MAX_LAYERS || hk < 1 || hk > MAX_HEAD_K) return -2;
    if (len < 60 + (size_t)L * 12) return -4;
    uint32_t nw = C, pool = 0;
    for (uint32_t l = 0; l < L; l++) {
        uint32_t k = rd32(p + 60 + l * 12), d = rd32(p + 64 + l * 12);
        if (k < 1 || k > 64 || d < 1 || d > 4096) return -3;
        nw += k * C * C + C + C + C * C + C;
        pool += ((k - 1) * d + MAXB) * C;
    }
    nw += hk * C + 1;
    if (nw > (uint32_t)MAX_WEIGHTS || 60 + (size_t)L * 12 + nw * 4 != len) return -4;
    if (((nw + 1u) & ~1u) + pool > (uint32_t)ARENA) return -5;
    return 0;
}

extern "C" int nam_load_at(int en, const void *blob, size_t len)
{
    int e = nam_validate(blob, len);                             /* (everything below may rely on its checks) */
    if (e) return e;
    Eng &g = E(en);
    Model &M = g.M;
    float *const weights = g.arena;
    const uint8_t *p = (const uint8_t *)blob;
    M.loaded = 0;
    int C = (int)rd32(p + 8), L = (int)rd32(p + 12), hk = (int)rd32(p + 16);
    M.C = C; M.L = L; M.head_k = hk;
    M.head_scale = rdf(p + 20); M.sample_rate = rdf(p + 24);
    for (int i = 0; i < 31; i++) M.name[i] = (char)p[28 + i];
    M.name[31] = 0;
    size_t off = 60 + (size_t)L * 12;
    uint32_t nw = (uint32_t)(len - off) / 4;                     /* (the rest is exactly the weights) */
    for (uint32_t i = 0; i < nw; i++) weights[i] = rdf(p + off + 4 * i);
    g.n_weights = (nw + 1u) & ~1u;                               /* (8-byte aligned history) */
    g.ring_pool = g.arena + g.n_weights;
    const float *w = weights;
    M.rech_w = w; w += C;
    uint32_t pool = 0;
    for (int l = 0; l < L; l++) {
        Layer &ly = M.layers[l];
        ly.k = (int)rd32(p + 60 + l * 12);
        ly.d = (int)rd32(p + 64 + l * 12);
        ly.slope = rdf(p + 68 + l * 12);
        ly.conv_w = w; w += ly.k * C * C;
        ly.conv_b = w; w += C;
        ly.mix_w = w; w += C;
        ly.l1_w = w; w += C * C;
        ly.l1_b = w; w += C;
        uint32_t frames = (uint32_t)((ly.k - 1) * ly.d + MAXB);
        ly.ring = g.ring_pool + pool;
        ly.size = frames;
        ly.wp = 0;
        pool += frames * C;
    }
    M.head_w = w; w += hk * C;
    M.head_b = *w;
    M.hmask = pow2_at_least((uint32_t)hk) - 1;
    M.ring_used = pool;
    M.loaded = 1;
    nam_reset_at(en);
    return 0;
}

extern "C" void nam_clear_at(int en)
{
    Eng &g = E(en);
    Model &M = g.M;
    if (!M.loaded) return;
    for (uint32_t i = 0; i < M.ring_used; i++) g.ring_pool[i] = 0.0f;
    for (int i = 0; i < MAX_HEAD_K * MAX_C; i++) M.hring[i] = 0.0f;
    for (int l = 0; l < M.L; l++) M.layers[l].wp = 0;
    M.t = 0;
}

extern "C" uint32_t nam_rf_at(int en)
{
    const Model &M = E(en).M;
    if (!M.loaded) return 0;
    uint32_t n = 1;
    for (int l = 0; l < M.L; l++) n += (uint32_t)((M.layers[l].k - 1) * M.layers[l].d);
    return n + (uint32_t)(M.head_k - 1);
}

extern "C" float *nam_spare_at(int en, uint32_t *n)
{
    Eng &g = E(en);
    uint32_t used = g.M.loaded ? ((g.n_weights + g.M.ring_used + 1u) & ~1u) : 0;
    *n = (uint32_t)ARENA - used;
    return g.arena + used;
}

extern "C" void nam_reset_at(int en)
{
    if (!E(en).M.loaded) return;
    nam_clear_at(en);
    /* prewarm: 1 + receptive field samples of silence, as NeuralAmpModelerCore does */
    uint32_t left = nam_rf_at(en);
    float zeros[64] = {}, sink[64];                              /* (build 139: on the stack: two engines) */
    while (left) {
        int n = left > 64 ? 64 : (int)left;
        nam_process_at(en, zeros, sink, n);
        left -= (uint32_t)n;
    }
}

extern "C" void nam_process_at(int en, const float *in, float *out, int n)
{
    Eng &g = E(en);
    if (!g.M.loaded) { for (int i = 0; i < n; i++) out[i] = in[i]; return; }
    switch (g.M.C) {
    case 3: run<3>(g, in, out, n); break;
    case 2: run<2>(g, in, out, n); break;
    case 4: run<4>(g, in, out, n); break;
    case 8: run<8>(g, in, out, n); break;
    default: for (int i = 0; i < n; i++) out[i] = 0.0f; break;
    }
}

extern "C" int nam_loaded_at(int en) { return E(en).M.loaded; }
extern "C" void nam_unload_at(int en) { E(en).M.loaded = 0; }

/* engine 0: the first Amp (the API before build 139) */
extern "C" int nam_load(const void *blob, size_t len) { return nam_load_at(0, blob, len); }
extern "C" void nam_clear(void) { nam_clear_at(0); }
extern "C" uint32_t nam_rf(void) { return nam_rf_at(0); }
extern "C" float *nam_spare(uint32_t *n) { return nam_spare_at(0, n); }
extern "C" void nam_reset(void) { nam_reset_at(0); }
extern "C" void nam_process(const float *in, float *out, int n) { nam_process_at(0, in, out, n); }
extern "C" const char *nam_name(void) { return eng0.M.name; }
extern "C" int nam_loaded(void) { return eng0.M.loaded; }
extern "C" void nam_unload(void) { eng0.M.loaded = 0; }
extern "C" int nam_channels(void) { return eng0.M.C; }
extern "C" int nam_layers(void) { return eng0.M.L; }
extern "C" uint32_t nam_ring_floats(void) { return eng0.M.ring_used; }
