/* The Light amp (see nam_light.h). */
#include "nam_light.h"
#include "nam_a2.h"
#include "pconv.h"

namespace {

constexpr int P = LIGHT_TAPS / PC_BLOCK;     /* 16 partitions each */
constexpr int KMAX = 64;

PConv g1, g2;
float *cv;                                    /* K + 1 curve values (arena) */
float *tmp;                                   /* PC_BLOCK (arena) */
float lo, kscale, bias, fb;                   /* knot 0, segments per unit, b, f(b) */
int K, loaded;

uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
float rdf(const uint8_t *p) { uint32_t v = rd32(p); float f; __builtin_memcpy(&f, &v, 4); return f; }
int rd16s(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }
bool finite(float f) { return f == f && f > -1e30f && f < 1e30f; }

inline float curve(float u)
{
    float t = (u - lo) * kscale;
    if (!(t > 0.0f)) return cv[0];
    if (t >= (float)K) return cv[K];
    int i = (int)t;
    float fr = t - (float)i;
    return cv[i] + (cv[i + 1] - cv[i]) * fr;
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

extern "C" int light_load(const void *blob, size_t len, uint32_t model_crc)
{
    loaded = 0;
    int e = light_validate(blob, len, model_crc);
    if (e) return e;
    uint32_t room;
    float *m = nam_spare(&room);
    if (room < 2 * PConv::floats(P) + KMAX + 1 + PC_BLOCK) return -7;
    const uint8_t *p = (const uint8_t *)blob;
    g1.init(m, P); m += PConv::floats(P);
    g2.init(m, P); m += PConv::floats(P);
    cv = m; m += KMAX + 1;
    tmp = m;
    int n1 = p[20] | p[21] << 8, n2 = p[22] | p[23] << 8;
    float r = rdf(p + 32);
    K = (int)rd32(p + 40);
    lo = -r; kscale = (float)K / (2.0f * r); bias = rdf(p + 36);
    for (int i = 0; i <= K; i++) cv[i] = rdf(p + 44 + 4 * i);
    fb = 0.0f; fb = curve(bias);
    const uint8_t *q = p + 44 + 4 * (K + 1);
    load_filter(g1, q, n1, rdf(p + 24));
    load_filter(g2, q + 2 * n1, n2, rdf(p + 28));
    loaded = 1;
    return 0;
}

extern "C" void light_unload(void) { loaded = 0; }
extern "C" int light_loaded(void) { return loaded; }
extern "C" void light_reset(void) { if (loaded) { g1.reset(); g2.reset(); } }

extern "C" void light_process(const float *in, float *out, int n)
{
    if (!loaded) {
        if (out != in) for (int i = 0; i < n; i++) out[i] = in[i];
        return;
    }
    for (int b = 0; b < n; b += PC_BLOCK) {
        g1.process(in + b, tmp, PC_BLOCK);
        for (int i = 0; i < PC_BLOCK; i++) tmp[i] = curve(tmp[i] + bias) - fb;
        g2.process(tmp, out + b, PC_BLOCK);
    }
}
