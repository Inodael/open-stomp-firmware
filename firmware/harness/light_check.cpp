/* v73: the Light amp (dsp/nam_light.cpp) and its place in the chain (os_dsp.cpp st_amp), without a model:
 *   - light_process = G1 -> f(u + b) - f(b) -> G2, computed directly in double precision (int16 taps, 64 segments)
 *   - the blob is refused when made for another model, or malformed
 *   - in the chain (Native passes through without a model; Light = x 0.5 here): amp_light 1 / 0 crossfades over
 *     20 ms, monotonically, and settles exactly; a preset change (cut) jumps */
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include "os_dsp.h"
#include "nam_light.h"

static uint32_t rng = 777;
static float rnd() { rng = rng * 1664525u + 1013904223u; return (float)((rng >> 8) & 0xFFFF) / 32768.0f - 1.0f; }
static int fails;
static void check(const char *what, bool ok, double v) { printf("%s %s (%g)\n", ok ? "PASS" : "FAIL", what, v); fails += !ok; }

static void put32(std::vector<uint8_t> &b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> 8 * i)); }
static void putf(std::vector<uint8_t> &b, float f) { uint32_t v; memcpy(&v, &f, 4); put32(b, v); }

struct Light { std::vector<int16_t> q1, q2; float s1, s2, R, b; std::vector<float> v; };
static std::vector<uint8_t> blob(const Light &L, uint32_t model_crc)
{
    std::vector<uint8_t> b = {'O', 'S', 'L', 'T'};
    put32(b, 1); put32(b, 0); put32(b, 0);                  /* (len and crc: below; the app checks the crc) */
    put32(b, model_crc);
    b.push_back((uint8_t)L.q1.size()); b.push_back((uint8_t)(L.q1.size() >> 8));
    b.push_back((uint8_t)L.q2.size()); b.push_back((uint8_t)(L.q2.size() >> 8));
    putf(b, L.s1); putf(b, L.s2); putf(b, L.R); putf(b, L.b); put32(b, (uint32_t)L.v.size() - 1);
    for (float f : L.v) putf(b, f);
    for (int16_t q : L.q1) { b.push_back((uint8_t)q); b.push_back((uint8_t)(q >> 8)); }
    for (int16_t q : L.q2) { b.push_back((uint8_t)q); b.push_back((uint8_t)(q >> 8)); }
    uint32_t n = (uint32_t)b.size();
    for (int i = 0; i < 4; i++) b[8 + i] = (uint8_t)(n >> 8 * i);
    return b;
}

static double curve(const Light &L, double u)
{
    int K = (int)L.v.size() - 1;
    double t = (u + L.R) * K / (2 * L.R);
    if (t <= 0) return L.v[0];
    if (t >= K) return L.v[K];
    int i = (int)t;
    return L.v[i] + (L.v[i + 1] - L.v[i]) * (t - i);
}

int main()
{
    /* 1. the engine vs direct computation */
    Light L;
    for (int i = 0; i < 512; i++) L.q1.push_back((int16_t)(rnd() * 32767 * expf(-i / 60.0f)));
    for (int i = 0; i < 300; i++) L.q2.push_back((int16_t)(rnd() * 32767 * expf(-i / 40.0f)));
    L.s1 = 0.4f / 32767; L.s2 = 0.3f / 32767; L.R = 4; L.b = 0.37f;
    for (int i = 0; i <= 64; i++) L.v.push_back(tanhf(-4 + i / 8.0f) * 0.8f);
    auto bl = blob(L, 0x12345678u);
    check("a well-formed blob for its model loads", light_load(bl.data(), bl.size(), 0x12345678u) == 0 && light_loaded(), 0);
    const int T = 9600;
    std::vector<float> x(T), y(T);
    for (int i = 0; i < T; i++) x[i] = rnd() * 0.8f;
    for (int i = 0; i < T; i += 64) light_process(&x[i], &y[i], 64);
    std::vector<double> u(T), w(T);
    double fb = curve(L, L.b), err = 0, peak = 0;
    for (int i = 0; i < T; i++) {
        double a = 0;
        for (int k = 0; k < 512 && k <= i; k++) a += (double)L.q1[k] * L.s1 * x[i - k];
        u[i] = curve(L, a + L.b) - fb;
    }
    for (int i = 0; i < T; i++) {
        double a = 0;
        for (int k = 0; k < 300 && k <= i; k++) a += (double)L.q2[k] * L.s2 * u[i - k];
        err = fmax(err, fabs(a - y[i])); peak = fmax(peak, fabs(a));
    }
    check("light_process = G1 -> curve with its bias -> G2, computed directly (dB re peak)", 20 * log10(err / peak) < -90, 20 * log10(err / peak));
    light_reset();
    std::vector<float> y2(T);
    for (int i = 0; i < T; i += 32) light_process(&x[i], &y2[i], 32);
    check("after light_reset, 32-sample blocks give the same (from silence)", memcmp(y.data(), y2.data(), 4 * T) == 0, 0);

    /* 2. refused */
    check("made for another model: refused", light_validate(bl.data(), bl.size(), 0x12345679u) != 0, 0);
    auto b2 = bl; b2[8]++;
    check("a wrong length: refused", light_validate(b2.data(), b2.size(), 0x12345678u) != 0, 0);
    Light N = L; N.v[10] = NAN;
    auto b3 = blob(N, 1);
    check("a NaN in the curve: refused", light_validate(b3.data(), b3.size(), 1) != 0, 0);
    Light Z = L; Z.q1.resize(600, 0);
    auto b4 = blob(Z, 1);
    check("more than 512 taps: refused", light_validate(b4.data(), b4.size(), 1) != 0, 0);

    /* 3. in the chain: Native (no model: passes through) vs Light = 0.5 x (G1, G2 = a unit tap; f linear) */
    Light H;
    H.q1 = {32767}; H.q2 = {32767}; H.s1 = H.s2 = 1.0f / 32767; H.R = 1; H.b = 0;
    for (int i = 0; i <= 64; i++) H.v.push_back(0.5f * (-1 + i / 32.0f));
    auto hb = blob(H, 9);
    light_load(hb.data(), hb.size(), 9);
    dsp_init(48000.0f);
    dsp_params p = {};
    p.amp_on = 1; p.level = 1;
    const int S = 48000;
    std::vector<float> in(S), out(S);
    for (int i = 0; i < S; i++) in[i] = 0.2f * sinf(2 * (float)M_PI * 1000 * i / 48000.0f);
    const int on = 19200, off = 33600;                     /* 400 ms, 700 ms */
    float pos_mid = -1;
    for (int i = 0; i < S; i += 32) {
        p.amp_light = i >= on && i < off ? 1.0f : 0.0f;
        dsp_process(&in[i], &out[i], 32, &p);
        if (i == on + 480) pos_mid = dsp_amp_light();
    }
    auto ratio = [&](int a, int n) {                       /* RMS out / in */
        double so = 0, si = 0;
        for (int i = a; i < a + n; i++) { so += (double)out[i] * out[i]; si += (double)in[i] * in[i]; }
        return sqrt(so / si);
    };
    double r0 = ratio(on - 4800, 4800), r1 = ratio(on + 2400, 4800), r2 = ratio(off + 2400, 4800);
    check("Native (no model): the input as it is", fabs(r0 - 1) < 0.01, r0);
    check("Light: 0.5 x, settled 50 ms after the switch", fabs(r1 - 0.5) < 0.01, r1);
    check("back to Native: settled", fabs(r2 - 1) < 0.01, r2);
    check("halfway through the 20 ms crossfade after 10 ms", fabs(pos_mid - 0.5f) < 0.05f, pos_mid);
    bool mono = true;
    for (int k = 0; k < 4; k++) mono &= ratio(on + 240 * k, 240) > ratio(on + 240 * (k + 1), 240);
    check("the crossfade goes one way (5 ms windows)", mono, 0);
    p.cut = 1; p.amp_light = 1;
    dsp_process(&in[0], &out[0], 32, &p);
    check("a preset change (cut) jumps to Light", dsp_amp_light() == 1.0f, dsp_amp_light());

    printf("%s\n", fails ? "FAILED" : "ALL PASS");
    return fails != 0;
}
