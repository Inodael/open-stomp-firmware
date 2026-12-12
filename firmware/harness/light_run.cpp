/* Run raw mono float32 (48 kHz, little-endian) through the firmware Light amp (dsp/nam_light.h), loaded after its
 * model as on the pedal (the model sets where its memory is; its payload CRC binds the light data).
 *   light_run model.osnam light.oslt in.f32 out.f32 [block=32] */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "nam_a2.h"
#include "nam_light.h"

static std::vector<char> slurp(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (!f) { perror(p); exit(1); }
    std::vector<char> b;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
    fclose(f);
    return b;
}

static uint32_t crc32(const char *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= (uint8_t)p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1u));
    }
    return ~c;
}

int main(int argc, char **argv)
{
    if (argc < 5) { fprintf(stderr, "usage: light_run model.osnam light.oslt in.f32 out.f32 [block]\n"); return 2; }
    auto model = slurp(argv[1]);
    int r = nam_load(model.data(), model.size());
    if (r) { fprintf(stderr, "nam_load failed: %d\n", r); return 1; }
    auto lt = slurp(argv[2]);
    if (lt.size() < 16 || crc32(lt.data() + 16, lt.size() - 16) != (uint32_t)((uint8_t)lt[12] | (uint8_t)lt[13] << 8 |
                                                                          (uint8_t)lt[14] << 16 | (uint32_t)(uint8_t)lt[15] << 24)) {
        fprintf(stderr, "light data: bad crc\n");
        return 1;
    }
    r = light_load(lt.data(), lt.size(), crc32(model.data(), model.size()));
    if (r) { fprintf(stderr, "light_load failed: %d\n", r); return 1; }
    auto raw = slurp(argv[3]);
    size_t n = raw.size() / 4;
    const float *x = reinterpret_cast<const float *>(raw.data());
    std::vector<float> y(n);
    int block = argc > 5 ? atoi(argv[5]) : 32;
    if (block % 32) { fprintf(stderr, "block: a multiple of 32\n"); return 2; }
    std::vector<float> in(block), out(block);
    for (size_t i = 0; i < n; i += block) {
        size_t m = n - i < (size_t)block ? n - i : block;
        for (size_t k = 0; k < (size_t)block; k++) in[k] = k < m ? x[i + k] : 0.0f;
        light_process(in.data(), out.data(), block);
        for (size_t k = 0; k < m; k++) y[i + k] = out[k];
    }
    FILE *f = fopen(argv[4], "wb");
    fwrite(y.data(), 4, n, f);
    fclose(f);
    uint32_t spare;
    nam_spare(&spare);
    printf("light: %zu samples, arena spare %u floats\n", n, spare);
    return 0;
}
