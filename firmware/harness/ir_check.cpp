/* Partitioned IR convolution vs direct convolution (double precision), several IR lengths. */
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include "ir_conv.h"

static uint32_t rng = 12345;
static float rnd() { rng = rng * 1664525u + 1013904223u; return (float)((rng >> 8) & 0xFFFF) / 32768.0f - 1.0f; }

int main()
{
    int fails = 0;
    const int lens[] = {1, 31, 32, 33, 100, 1000, 2048, 4095, 4096};
    for (int n : lens) {
        std::vector<float> h(n);
        for (int i = 0; i < n; i++) h[i] = rnd() * expf(-(float)i / 600.0f);
        std::vector<uint8_t> blob(16 + 4 * n);
        uint32_t v = 1; float sr = 48000.0f;
        memcpy(&blob[0], "OSIR", 4); memcpy(&blob[4], &v, 4); v = (uint32_t)n; memcpy(&blob[8], &v, 4);
        memcpy(&blob[12], &sr, 4); memcpy(&blob[16], h.data(), 4 * n);
        if (ir_load(blob.data(), blob.size())) { printf("FAIL load n=%d\n", n); fails++; continue; }
        const int T = 48000;
        std::vector<float> x(T), y(T);
        for (int i = 0; i < T; i++) x[i] = rnd() * 0.5f;
        for (int i = 0; i < T; i += 32) ir_process(&x[i], &y[i], 32);
        double maxerr = 0, ref_peak = 0;
        for (int i = 0; i < T; i++) {
            double acc = 0;
            for (int k = 0; k < n && k <= i; k++) acc += (double)h[k] * x[i - k];
            maxerr = fmax(maxerr, fabs(acc - y[i]));
            ref_peak = fmax(ref_peak, fabs(acc));
        }
        double db = 20 * log10(maxerr / ref_peak + 1e-30);
        bool ok = db < -100;
        printf("%s IR %4d: max error %.2e (%.0f dB re peak)\n", ok ? "PASS" : "FAIL", n, maxerr, db);
        fails += !ok;
    }
    /* ir_reset mid-stream (stale ring left in place) must equal a fresh start */
    {
        const int n = 4096, T = 16000;
        std::vector<float> h(n), x(T), y(T);
        for (int i = 0; i < n; i++) h[i] = rnd() * expf(-(float)i / 900.0f);
        std::vector<uint8_t> blob(16 + 4 * n);
        uint32_t v = 1; float sr = 48000.0f;
        memcpy(&blob[0], "OSIR", 4); memcpy(&blob[4], &v, 4); v = (uint32_t)n; memcpy(&blob[8], &v, 4);
        memcpy(&blob[12], &sr, 4); memcpy(&blob[16], h.data(), 4 * n);
        ir_load(blob.data(), blob.size());
        for (int i = 0; i < T; i++) x[i] = rnd();
        for (int i = 0; i < T; i += 32) ir_process(&x[i], &y[i], 32);      /* fill the ring with junk */
        for (int i = 0; i < T; i++) x[i] = rnd() * 0.5f;
        ir_reset();
        for (int i = 0; i < T; i += 32) ir_process(&x[i], &y[i], 32);
        double maxerr = 0;
        for (int i = 0; i < T; i++) {
            double acc = 0;
            for (int k = 0; k < n && k <= i; k++) acc += (double)h[k] * x[i - k];
            maxerr = fmax(maxerr, fabs(acc - y[i]));
        }
        bool ok = maxerr < 1e-4;
        printf("%s reset mid-stream = fresh start (max error %.2e)\n", ok ? "PASS" : "FAIL", maxerr); fails += !ok;
    }
    /* v73: the Length: the first L samples (whole 32-sample partitions), the last 32 faded out (half cosine); any
     * order of lengths, and back to full, gives exactly that IR; kept across a load */
    {
        const int n = 4096, T = 12000;
        std::vector<float> h(n), x(T), y(T);
        for (int i = 0; i < n; i++) h[i] = i ? rnd() * expf(-(float)i / 900.0f) : 1.0f;
        std::vector<uint8_t> blob(16 + 4 * n);
        uint32_t v = 1; float sr = 48000.0f;
        memcpy(&blob[0], "OSIR", 4); memcpy(&blob[4], &v, 4); v = (uint32_t)n; memcpy(&blob[8], &v, 4);
        memcpy(&blob[12], &sr, 4); memcpy(&blob[16], h.data(), 4 * n);
        ir_set_len(0);
        ir_load(blob.data(), blob.size());
        for (int i = 0; i < T; i++) x[i] = rnd() * 0.5f;
        const int seq[] = {1024, 256, 0, 2048, 512, 2048, 100, 1, 0, 5000};
        for (int L : seq) {
            ir_set_len((uint32_t)L);
            ir_reset();
            for (int i = 0; i < T; i += 32) ir_process(&x[i], &y[i], 32);
            int lp = L ? (L + 31) / 32 * 32 : n;
            if (lp > n) lp = n;
            std::vector<double> g(lp);
            for (int k = 0; k < lp; k++) g[k] = h[k] * (lp < n && k >= lp - 32 ? 0.5 + 0.5 * cos(M_PI * (k - (lp - 32)) / 32.0) : 1.0);
            double maxerr = 0, peak = 0;
            for (int i = 0; i < T; i++) {
                double acc = 0;
                for (int k = 0; k < lp && k <= i; k++) acc += g[k] * x[i - k];
                maxerr = fmax(maxerr, fabs(acc - y[i])); peak = fmax(peak, fabs(acc));
            }
            bool ok = 20 * log10(maxerr / peak + 1e-30) < -100 && ir_used() == (uint32_t)lp;
            printf("%s Length %d: plays %u samples%s (max error %.2e)\n", ok ? "PASS" : "FAIL", L, ir_used(), lp < n ? ", the last 32 faded" : "", maxerr);
            fails += !ok;
        }
        ir_set_len(512);
        ir_load(blob.data(), blob.size());
        bool kept = ir_used() == 512;
        printf("%s the Length is kept across a load\n", kept ? "PASS" : "FAIL"); fails += !kept;
        ir_set_len(0);
    }
    /* in-place processing and unloaded passthrough */
    std::vector<float> a(64), b(64);
    for (int i = 0; i < 64; i++) a[i] = b[i] = rnd();
    ir_unload();
    ir_process(a.data(), a.data(), 64);
    bool pt = memcmp(a.data(), b.data(), 64 * 4) == 0;
    printf("%s unloaded = passthrough\n", pt ? "PASS" : "FAIL"); fails += !pt;
    uint8_t bad[20] = {'O', 'S', 'I', 'R', 1, 0, 0, 0, 1, 0, 0, 0};
    float s44 = 44100.0f; memcpy(bad + 12, &s44, 4);
    bool r = ir_validate(bad, 20) != 0 && ir_validate(bad, 19) != 0;
    printf("%s refuses a wrong sample rate / length\n", r ? "PASS" : "FAIL"); fails += !r;
    printf("%s\n", fails ? "FAILED" : "ALL PASS");
    return fails != 0;
}
