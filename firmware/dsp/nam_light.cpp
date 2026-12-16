/* The Light amp (see nam_light.h). */
#include "nam_light.h"
#include "nam_a2.h"
#include "pconv.h"

namespace {

constexpr int P = LIGHT_TAPS / PC_BLOCK;     /* 16 partitions each */
constexpr int KMAX = 64;

struct Light {                                /* build 139: one per NAM engine (its memory in that engine's arena) */
    PConv g1, g2;
    float *cv;                                /* K + 1 curve values (arena) */
    float *tmp;                               /* PC_BLOCK (arena) */
    float lo, kscale, bias, fb;               /* knot 0, segments per unit, b, f(b) */
    int K, loaded;
};
Light lt[NAM_ENGINES];

uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
float rdf(const uint8_t *p) { uint32_t v = rd32(p); float f; __builtin_memcpy(&f, &v, 4); return f; }
int rd16s(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }
bool finite(float f) { return f == f && f > -1e30f && f < 1e30f; }

inline float curve(const Light &L, float u)
{
    float t = (u - L.lo) * L.kscale;
    if (!(t > 0.0f)) return L.cv[0];
    if (t >= (float)L.K) return L.cv[L.K];
    int i = (int)t;
    float fr = t - (float)i;
    return L.cv[i] + (L.cv[i + 1] - L.cv[i]) * fr;
}

void load_filter(PConv &c, const uint8_t *q, int n, float s)
{
    float x[PC_BLOCK];
    c.parts = c.lim = (n + PC_BLOCK - 1) / PC_BLOCK;
    for (int k = 0; k < c.parts; k++) {
        for (int i = 0; i < PC_BLOCK; i++) {
            int t = k * PC_BLOCK + i;
            x[i] = t < n ? (float)rd16s(q + 2 * t) * s : 0.0f;
        }
        c.set_part(k, x);
    }
    c.reset();
}

}  // namespace

extern "C" int light_validate(const void *blob, size_t len, uint32_t model_crc)
{
    const uint8_t *p = (const uint8_t *)blob;
    if (!p || len < 48 || p[0] != 'O' || p[1] != 'S' || p[2] != 'L' || p[3] != 'T' || rd32(p + 4) != 1) return -1;
    uint32_t n = rd32(p + 8);
    if (n > len || n > LIGHT_MAX) return -2;
    if (rd32(p + 16) != model_crc) return -3;
    int n1 = (int)(p[20] | p[21] << 8), n2 = (int)(p[22] | p[23] << 8), k = (int)rd32(p + 40);
    if (n1 < 1 || n1 > LIGHT_TAPS || n2 < 1 || n2 > LIGHT_TAPS || k < 1 || k > KMAX) return -4;
    if (44u + 4u * (uint32_t)(k + 1) + 2u * (uint32_t)(n1 + n2) != n) return -5;
    float s1 = rdf(p + 24), s2 = rdf(p + 28), r = rdf(p + 32), b = rdf(p + 36);
    if (!finite(s1) || !finite(s2) || !finite(b) || !(r > 1e-6f && r < 1e6f)) return -6;
    for (int i = 0; i <= k; i++) if (!finite(rdf(p + 44 + 4 * i))) return -6;
    return 0;
}

extern "C" int light_load_at(int en, const void *blob, size_t len, uint32_t model_crc)
{
    if (en < 0 || en >= NAM_ENGINES) return -8;
    Light &L = lt[en];
    L.loaded = 0;
    int e = light_validate(blob, len, model_crc);
    if (e) return e;
    uint32_t room;
    float *m = nam_spare_at(en, &room);
    if (room < 2 * PConv::floats(P) + KMAX + 1 + PC_BLOCK) return -7;
    const uint8_t *p = (const uint8_t *)blob;
    L.g1.init(m, P); m += PConv::floats(P);
    L.g2.init(m, P); m += PConv::floats(P);
    L.cv = m; m += KMAX + 1;
    L.tmp = m;
    int n1 = p[20] | p[21] << 8, n2 = p[22] | p[23] << 8;
    float r = rdf(p + 32);
    L.K = (int)rd32(p + 40);
    L.lo = -r; L.kscale = (float)L.K / (2.0f * r); L.bias = rdf(p + 36);
    for (int i = 0; i <= L.K; i++) L.cv[i] = rdf(p + 44 + 4 * i);
    L.fb = 0.0f; L.fb = curve(L, L.bias);
    const uint8_t *q = p + 44 + 4 * (L.K + 1);
    load_filter(L.g1, q, n1, rdf(p + 24));
    load_filter(L.g2, q + 2 * n1, n2, rdf(p + 28));
    L.loaded = 1;
    return 0;
}

extern "C" void light_unload_at(int en) { lt[en].loaded = 0; }
extern "C" int light_loaded_at(int en) { return lt[en].loaded; }
extern "C" void light_reset_at(int en) { Light &L = lt[en]; if (L.loaded) { L.g1.reset(); L.g2.reset(); } }

extern "C" void light_process_at(int en, const float *in, float *out, int n)
{
    Light &L = lt[en];
    if (!L.loaded) {
        if (out != in) for (int i = 0; i < n; i++) out[i] = in[i];
        return;
    }
    for (int b = 0; b < n; b += PC_BLOCK) {
        L.g1.process(in + b, L.tmp, PC_BLOCK);
        for (int i = 0; i < PC_BLOCK; i++) L.tmp[i] = curve(L, L.tmp[i] + L.bias) - L.fb;
        L.g2.process(L.tmp, out + b, PC_BLOCK);
    }
}

/* engine 0 (the API before build 139) */
extern "C" int light_load(const void *blob, size_t len, uint32_t model_crc) { return light_load_at(0, blob, len, model_crc); }
extern "C" void light_unload(void) { light_unload_at(0); }
extern "C" int light_loaded(void) { return light_loaded_at(0); }
extern "C" void light_reset(void) { light_reset_at(0); }
extern "C" void light_process(const float *in, float *out, int n) { light_process_at(0, in, out, n); }
