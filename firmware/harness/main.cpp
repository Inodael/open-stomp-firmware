/* Desktop harness: run the firmware DSP chain on a WAV file.
 *   harness in.wav out.wav [key=value ...] [block=32]
 *   keys: gate gate_thresh drive_on drive tone mix delay delay_ms delay_fb delay_mix level
 *         amp amp_in amp_out model=<file.osnam>   cab cab_level ir=<file.osir>
 *         light=<file.oslt> amp_light (v73: the Light amp, tools/namlight.py)   cab_len (v73: samples, 0 all)
 *         bypass (= drive_on 0)
 *         od_type (0 drive, 1..9 od_fx.h types) k0 k1 k2 k3 (that type's knobs, 0..1)
 * Reads PCM 16/24/32-bit or float32 WAV (first channel), writes float32 mono WAV at the same rate,
 * and reports peak levels. Uses exactly the same dsp.cpp, CMSIS-DSP and DaisySP code as the pedal. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "os_dsp.h"
#include "nam_a2.h"
#include "ir_conv.h"
#include "nam_light.h"

static bool read_wav(const char *path, std::vector<float> &out, uint32_t &rate)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    std::vector<uint8_t> b;
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
    fclose(f);
    if (b.size() < 12 || memcmp(&b[0], "RIFF", 4) || memcmp(&b[8], "WAVE", 4)) return false;
    uint16_t fmt = 0, ch = 0, bits = 0;
    size_t p = 12;
    while (p + 8 <= b.size()) {
        uint32_t len; memcpy(&len, &b[p + 4], 4);
        if (!memcmp(&b[p], "fmt ", 4)) {
            memcpy(&fmt, &b[p + 8], 2); memcpy(&ch, &b[p + 10], 2);
            memcpy(&rate, &b[p + 12], 4); memcpy(&bits, &b[p + 22], 2);
            if (fmt == 0xFFFE) memcpy(&fmt, &b[p + 32], 2);     /* WAVE_FORMAT_EXTENSIBLE */
        } else if (!memcmp(&b[p], "data", 4)) {
            size_t bps = bits / 8, frames = len / (bps * ch);
            out.resize(frames);
            for (size_t i = 0; i < frames; i++) {
                const uint8_t *s = &b[p + 8 + i * bps * ch];
                float v = 0;
                if (fmt == 3 && bits == 32) memcpy(&v, s, 4);
                else if (bits == 16) { int16_t x; memcpy(&x, s, 2); v = x / 32768.0f; }
                else if (bits == 24) { int32_t x = (s[0] << 8) | (s[1] << 16) | (s[2] << 24); v = x / 2147483648.0f; }
                else if (bits == 32) { int32_t x; memcpy(&x, s, 4); v = x / 2147483648.0f; }
                out[i] = v;
            }
            return true;
        }
        p += 8 + len + (len & 1);
    }
    return false;
}

static void write_wav(const char *path, const std::vector<float> &x, uint32_t rate)
{
    FILE *f = fopen(path, "wb");
    uint32_t data = (uint32_t)(x.size() * 4), riff = 36 + data, fmtlen = 16, br = rate * 4;
    uint16_t fmt = 3, ch = 1, align = 4, bits = 32;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmtlen, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f);
    fwrite(&br, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f); fwrite(x.data(), 4, x.size(), f);
    fclose(f);
}

static float peak_db(const std::vector<float> &x)
{
    float m = 0; for (float v : x) m = std::fmax(m, std::fabs(v));
    return m > 0 ? 20 * std::log10(m) : -999;
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: harness in.wav out.wav [key=value ...]\n"); return 2; }
    dsp_params p = {};
    p.gate_on = 0; p.gate_thresh_db = -60; p.drive_on = 1; p.drive = 0.5f; p.tone = 0.7f; p.mix = 1;
    p.amp_on = 0; p.amp_in_db = 0; p.amp_out_db = 0;
    p.delay_on = 0; p.delay_ms = 350; p.delay_k[0] = 0.35f; p.delay_k[1] = 0.35f; p.delay_k[2] = 0.5f; p.delay_k[3] = 0.5f;
    p.level = 1;
    {   /* EQ knobs: Parametric defaults (eq_design.h), flat; the global EQ the same */
        static const float par[16] = {20, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 0};
        for (int i = 0; i < 16; i++) p.eq_k[i] = p.geq_k[i] = par[i];
    }
    p.mod_k[0] = 0.8f; p.mod_k[1] = 0.5f; p.mod_k[2] = 0.5f;            /* type 0s: chorus, digital, room */
    p.rev_k[0] = 0.5f; p.rev_k[1] = 0.6f; p.rev_k[2] = 0.3f;
    int block = 32;
    std::vector<char> model, irblob, light;
    uint32_t cab_len = 0;
    for (int i = 3; i < argc; i++) {
        std::string a = argv[i]; size_t e = a.find('=');
        if (e == std::string::npos) continue;
        if (a.substr(0, e) == "model" || a.substr(0, e) == "ir" || a.substr(0, e) == "light") {
            std::vector<char> &dst = a.substr(0, e) == "model" ? model : a.substr(0, e) == "ir" ? irblob : light;
            FILE *mf = fopen(a.c_str() + e + 1, "rb");
            if (!mf) { perror(a.c_str() + e + 1); return 1; }
            char buf[4096]; size_t r;
            while ((r = fread(buf, 1, sizeof buf, mf)) > 0) dst.insert(dst.end(), buf, buf + r);
            fclose(mf);
            continue;
        }
        if (a.substr(0, e) == "order") {                   /* order=2,0,1,... (block ids in chain order) */
            const char *q = a.c_str() + e + 1;
            for (int k = 0; k < DSP_BLOCKS && *q; k++) { p.order[k] = (int8_t)std::atoi(q); while (*q && *q != ',') q++; if (*q) q++; }
            continue;
        }
        std::string k = a.substr(0, e); float v = std::atof(a.c_str() + e + 1);
        if (k == "drive") p.drive = v; else if (k == "tone") p.tone = v; else if (k == "level") p.level = v;
        else if (k == "mix") p.mix = v; else if (k == "bypass") p.drive_on = v ? 0.0f : 1.0f;
        else if (k == "drive_on") p.drive_on = v; else if (k == "gate") p.gate_on = v;
        else if (k == "gate_thresh") p.gate_thresh_db = v; else if (k == "delay") p.delay_on = v;
        else if (k == "delay_ms") p.delay_ms = v; else if (k == "delay_fb") p.delay_k[0] = v;
        else if (k == "delay_mix") p.delay_k[1] = v; else if (k == "block") block = (int)v;
        else if (k == "mod_type") p.mod_type = v; else if (k == "delay_type") p.delay_type = v; else if (k == "rev_type") p.rev_type = v;
        else if (k.size() == 3 && k[0] == 'm' && k[1] == 'k' && k[2] >= '0' && k[2] <= '4') p.mod_k[k[2] - '0'] = v;     /* mk0..mk4 */
        else if (k.size() == 3 && k[0] == 'd' && k[1] == 'k' && k[2] >= '0' && k[2] <= '3') p.delay_k[k[2] - '0'] = v;   /* dk0..dk3 */
        else if (k.size() == 3 && k[0] == 'r' && k[1] == 'k' && k[2] >= '0' && k[2] <= '3') p.rev_k[k[2] - '0'] = v;     /* rk0..rk3 */
        else if (k == "cab") p.cab_on = v; else if (k == "cab_level") p.cab_level_db = v;
        else if (k == "eq") p.eq_on = v; else if (k == "eq_bass") p.eq_k[1] = v; else if (k == "eq_mid") p.eq_k[6] = v;
        else if (k == "eq_mid_hz") p.eq_k[7] = v; else if (k == "eq_treble") p.eq_k[12] = v;
        else if (k == "eq_type") p.eq_type = v; else if (k == "geq") p.geq_on = v;
        else if (k.rfind("eq", 0) == 0 && k.size() > 2 && k[2] >= '0' && k[2] <= '9' && std::atoi(k.c_str() + 2) < 16)
            p.eq_k[std::atoi(k.c_str() + 2)] = v;                                              /* eq0..eq15 */
        else if (k.rfind("geq", 0) == 0 && k.size() > 3 && k[3] >= '0' && k[3] <= '9' && std::atoi(k.c_str() + 3) < 16)
            p.geq_k[std::atoi(k.c_str() + 3)] = v;                                             /* geq0..geq15 */
        else if (k == "mod") p.mod_on = v; else if (k == "mod_rate") p.mod_k[0] = v; else if (k == "mod_depth") p.mod_k[1] = v;
        else if (k == "mod_mix") p.mod_k[2] = v;
        else if (k == "rev") p.rev_on = v; else if (k == "rev_decay") p.rev_k[0] = v; else if (k == "rev_tone") p.rev_k[1] = v;
        else if (k == "rev_mix") p.rev_k[2] = v;
        else if (k == "amp") p.amp_on = v; else if (k == "amp_in") p.amp_in_db = v; else if (k == "amp_out") p.amp_out_db = v;
        else if (k == "od_type") p.od_type = v;
        else if (k == "amp_light") p.amp_light = v; else if (k == "cab_len") cab_len = (uint32_t)v;
        else if (k.size() == 2 && k[0] == 'k' && k[1] >= '0' && k[1] <= '3') p.od_k[k[1] - '0'] = v;   /* k0..k3 */
        else { fprintf(stderr, "unknown key %s\n", k.c_str()); return 2; }
    }
    std::vector<float> in; uint32_t rate = 0;
    if (!read_wav(argv[1], in, rate)) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
    if (block < 1 || block > DSP_MAX_BLOCK) block = 32;
    dsp_init((float)rate);
    if (!model.empty() && nam_load(model.data(), model.size())) { fprintf(stderr, "bad model\n"); return 1; }
    if (!irblob.empty() && ir_load(irblob.data(), irblob.size())) { fprintf(stderr, "bad IR\n"); return 1; }
    ir_set_len(cab_len);
    if (!light.empty()) {                                  /* (its model: the payload's CRC, as the slot header has it) */
        uint32_t c = 0xFFFFFFFFu;
        for (char ch : model) { c ^= (uint8_t)ch; for (int b = 0; b < 8; b++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1u)); }
        if (light_load(light.data(), light.size(), ~c)) { fprintf(stderr, "bad light data\n"); return 1; }
    }
    std::vector<float> out(in.size());
    size_t i = 0;
    for (; i + block <= in.size(); i += block) dsp_process(&in[i], &out[i], block, &p);
    out.resize(i);
    write_wav(argv[2], out, rate);
    printf("%s: %zu frames @ %u Hz, in peak %.1f dBFS, out peak %.1f dBFS (gate %g drive %g/%.2f tone %.2f mix %.2f delay %g/%gms level %.2f, block %d)\n",
           argv[2], out.size(), rate, peak_db(in), peak_db(out), p.gate_on, p.drive_on, p.drive, p.tone, p.mix,
           p.delay_on, p.delay_ms, p.level, block);
    return 0;
}
