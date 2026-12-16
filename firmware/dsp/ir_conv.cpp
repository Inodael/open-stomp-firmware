/* The Cab's IR convolution (see ir_conv.h) and the partitioned convolution engine (pconv.h). */
#include "ir_conv.h"
#include "pconv.h"

namespace {

constexpr int N = 2 * IR_BLOCK;          /* FFT size */
constexpr int PMAX = IR_MAX / IR_BLOCK;  /* 128 partitions; a power of two (ring index masking) */
static_assert((PMAX & (PMAX - 1)) == 0, "PMAX must be a power of two");

const float tw_re[32] = {1.0f, 0.995184727f, 0.98078528f, 0.956940336f, 0.923879533f, 0.881921264f,
    0.831469612f, 0.773010453f, 0.707106781f, 0.634393284f, 0.555570233f, 0.471396737f, 0.382683432f,
    0.290284677f, 0.195090322f, 0.0980171403f, 0.0f, -0.0980171403f, -0.195090322f, -0.290284677f,
    -0.382683432f, -0.471396737f, -0.555570233f, -0.634393284f, -0.707106781f, -0.773010453f,
    -0.831469612f, -0.881921264f, -0.923879533f, -0.956940336f, -0.98078528f, -0.995184727f};
const float tw_im[32] = {0.0f, -0.0980171403f, -0.195090322f, -0.290284677f, -0.382683432f, -0.471396737f,
    -0.555570233f, -0.634393284f, -0.707106781f, -0.773010453f, -0.831469612f, -0.881921264f,
    -0.923879533f, -0.956940336f, -0.98078528f, -0.995184727f, -1.0f, -0.995184727f, -0.98078528f,
    -0.956940336f, -0.923879533f, -0.881921264f, -0.831469612f, -0.773010453f, -0.707106781f,
    -0.634393284f, -0.555570233f, -0.471396737f, -0.382683432f, -0.290284677f, -0.195090322f,
    -0.0980171403f};

/* the Cab: P = PMAX, in DTCM; build 139: the second Cab's (engine 1) in OCRAM */
float Hr[PC_BINS][PMAX], Hi[PC_BINS][PMAX];
float Xr[PC_BINS][PMAX], Xi[PC_BINS][PMAX];
float frame[N];
__attribute__((section(".ocram.cab1"), aligned(8))) float mem1[4 * PC_BINS * PMAX + N];
struct CabE {
    PConv cab;
    int loaded;
    uint32_t length, skip;                   /* skip: leading silence dropped at load */
    /* v73: the Cab's Length (ir_set_len): the last partition in use is faded out over its 32 samples (a half cosine),
     * its own samples kept in bk to undo it (faded: its index, -1 none) */
    uint32_t want_len;
    int faded;
    float bk[IR_BLOCK];
};
CabE ce_[IR_ENGINES];                    /* (zero-initialized, not in .data: C() gives each its memory) */
CabE &C(int e)
{
    CabE &c = ce_[e];
    if (!c.cab.Hr) {
        float *m = mem1;
        if (e) c.cab = {m, m + PC_BINS * PMAX, m + 2 * PC_BINS * PMAX, m + 3 * PC_BINS * PMAX, m + 4 * PC_BINS * PMAX, PMAX, 0, 0, 0, 0};
        else c.cab = {&Hr[0][0], &Hi[0][0], &Xr[0][0], &Xi[0][0], frame, PMAX, 0, 0, 0, 0};
        c.faded = -1;
    }
    return c;
}

inline unsigned rev6(unsigned i)
{
    return ((i & 1) << 5) | ((i & 2) << 3) | ((i & 4) << 1) | ((i & 8) >> 1) | ((i & 16) >> 3) | ((i & 32) >> 5);
}
uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
float rdf(const uint8_t *p) { uint32_t v = rd32(p); float f; __builtin_memcpy(&f, &v, 4); return f; }

}  // namespace

void os_fft64(float *re, float *im)
{
    for (unsigned i = 0; i < (unsigned)N; i++) {
        unsigned j = rev6(i);
        if (j > i) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int size = 2; size <= N; size *= 2) {
        int half = size / 2, step = N / size;
        for (int start = 0; start < N; start += size)
            for (int k = 0; k < half; k++) {
                float wr = tw_re[k * step], wi = tw_im[k * step];
                int a = start + k, b = a + half;
                float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
    }
}

/* ---- PConv ---------------------------------------------------------------------------------- */
void PConv::init(float *mem, int P_)
{
    P = P_;
    Hr = mem; Hi = Hr + PC_BINS * P; Xr = Hi + PC_BINS * P; Xi = Xr + PC_BINS * P; frame = Xi + PC_BINS * P;
    parts = lim = 0;
    reset();
}

__attribute__((cold)) void PConv::set_part(int k, const float *x)
{
    float re[N], im[N];
    for (int i = 0; i < N; i++) { re[i] = i < IR_BLOCK ? x[i] * (1.0f / N) : 0.0f; im[i] = 0.0f; }
    os_fft64(re, im);
    for (int j = 0; j < PC_BINS; j++) { Hr[j * P + k] = re[j]; Hi[j * P + k] = im[j]; }
}

/* real(FFT(conj H)) of the Hermitian spectrum, as process's inverse (the 1/64 is in H) */
__attribute__((cold)) void PConv::get_part(int k, float *x) const
{
    float re[N], im[N];
    for (int j = 0; j < PC_BINS; j++) { re[j] = Hr[j * P + k]; im[j] = -Hi[j * P + k]; }
    for (int j = 1; j < N / 2; j++) { re[N - j] = Hr[j * P + k]; im[N - j] = Hi[j * P + k]; }
    os_fft64(re, im);
    for (int i = 0; i < IR_BLOCK; i++) x[i] = re[i];
}

void PConv::reset()
{
    for (int i = 0; i < N; i++) frame[i] = 0.0f;
    head = 0;
    fill = 0;
}

void PConv::process(const float *in, float *out, int n)
{
    const int mask = P - 1;
    for (int b = 0; b < n; b += IR_BLOCK) {
        float re[N], im[N];
        for (int i = 0; i < IR_BLOCK; i++) { frame[i] = frame[i + IR_BLOCK]; frame[i + IR_BLOCK] = in[b + i]; }
        for (int i = 0; i < N; i++) { re[i] = frame[i]; im[i] = 0.0f; }
        os_fft64(re, im);
        for (int j = 0; j < PC_BINS; j++) { Xr[j * P + head] = re[j]; Xi[j * P + head] = im[j]; }
        if (fill < P) fill++;

        /* Y_j = sum over k < used of H_j[k] * X_j[head - k]: X runs backwards from head, then wraps to the
         * end of the ring */
        int used = lim < fill ? lim : fill;
        const int n1 = used < head + 1 ? used : head + 1, n2 = used - n1;
        float yr[PC_BINS], yi[PC_BINS];
        for (int j = 0; j < PC_BINS; j++) {
            const float *hr = Hr + j * P, *hi = Hi + j * P;
            const float *xr = Xr + j * P + head, *xi = Xi + j * P + head;
            float ar = 0.0f, ai = 0.0f;
            for (int k = 0; k < n1; k++) {
                const float a = hr[k], bb = hi[k], c = xr[-k], d = xi[-k];
                ar += a * c - bb * d;
                ai += a * d + bb * c;
            }
            const float *hr2 = hr + n1, *hi2 = hi + n1;
            const float *xr2 = Xr + j * P + mask, *xi2 = Xi + j * P + mask;
            for (int k = 0; k < n2; k++) {
                const float a = hr2[k], bb = hi2[k], c = xr2[-k], d = xi2[-k];
                ar += a * c - bb * d;
                ai += a * d + bb * c;
            }
            yr[j] = ar; yi[j] = ai;
        }
        /* inverse: real(FFT(conj(Y))) of the Hermitian spectrum (1/64 is in H) */
        for (int j = 0; j < PC_BINS; j++) { re[j] = yr[j]; im[j] = -yi[j]; }
        for (int j = 1; j < N / 2; j++) { re[N - j] = yr[j]; im[N - j] = yi[j]; }
        os_fft64(re, im);
        for (int i = 0; i < IR_BLOCK; i++) out[b + i] = re[IR_BLOCK + i];
        head = (head + 1) & mask;
    }
}

/* ---- the Cab -------------------------------------------------------------------------------- */
namespace {
void unfade(CabE &c)
{
    if (c.faded < 0) return;
    c.cab.set_part(c.faded, c.bk);
    c.faded = -1;
}
void fade(CabE &c, int k)                                /* partition k fades out over its 32 samples (its own in bk) */
{
    float x[IR_BLOCK];
    c.cab.get_part(k, c.bk);
    for (int i = 0; i < IR_BLOCK; i++) x[i] = c.bk[i] * (0.5f + 0.5f * tw_re[i]);   /* cos(pi i / 32) */
    c.cab.set_part(k, x);
    c.faded = k;
}
/* the Length: partitions in use, the last faded out (main loop; the audio meanwhile may use a half-changed partition
 * for a block: the IR's tail, not heard) */
void apply_len(CabE &c)
{
    PConv &cab = c.cab;
    int lp = c.want_len ? (int)((c.want_len + IR_BLOCK - 1) / IR_BLOCK) : cab.parts;
    if (lp > cab.parts) lp = cab.parts;
    if (lp < 1) lp = 1;
    if (lp == cab.lim && (lp == cab.parts) == (c.faded < 0)) return;
    if (lp < cab.lim) {                                  /* shorter: fade the new last one, then stop using the rest */
        unfade(c);
        if (lp < cab.parts) fade(c, lp - 1);
        cab.lim = lp;
    } else {                                             /* longer: use them, then fade the new last one */
        cab.lim = lp;
        unfade(c);
        if (lp < cab.parts) fade(c, lp - 1);
    }
}
}  // namespace

extern "C" int ir_validate(const void *blob, size_t len)
{
    const uint8_t *p = (const uint8_t *)blob;
    if (!p || len < 20 || p[0] != 'O' || p[1] != 'S' || p[2] != 'I' || p[3] != 'R' || rd32(p + 4) != 1) return -1;
    uint32_t n = rd32(p + 8);
    if (n < 1 || n > IR_MAX || len != 16 + (size_t)n * 4) return -2;
    float sr = rdf(p + 12);
    if (!(sr > 47999.0f && sr < 48001.0f)) return -3;
    for (uint32_t i = 0; i < n; i++) {
        float v = rdf(p + 16 + 4 * i);
        if (!(v > -64.0f && v < 64.0f)) return -4;           /* NaN, inf or absurd */
    }
    return 0;
}

extern "C" int ir_load_at(int en, const void *blob, size_t len)
{
    int e = ir_validate(blob, len);
    if (e) return e;
    if (en < 0 || en >= IR_ENGINES) return -5;
    CabE &c = C(en);
    PConv &cab = c.cab;
    const uint8_t *p = (const uint8_t *)blob;
    c.loaded = 0;
    uint32_t length = rd32(p + 8), skip;
    /* Silence before the impulse (mic distance left in, padding) only delays the sound: start 2 samples before the
     * first one within 40 dB of the peak (v38; tools/ir2os.py trims new files the same way) */
    auto mag = [p](uint32_t i) { float v = rdf(p + 16 + 4 * i); return v < 0 ? -v : v; };
    float peak = 0.0f;
    for (uint32_t i = 0; i < length; i++) if (mag(i) > peak) peak = mag(i);
    uint32_t on = 0;
    while (on < length && mag(on) < peak * 0.01f) on++;
    skip = on > 2 ? on - 2 : 0;
    length -= skip;
    c.skip = skip; c.length = length;
    p += 4 * skip;                                       /* (sample s is now at p + 16 + 4 s) */
    cab.parts = (int)((length + IR_BLOCK - 1) / IR_BLOCK);
    float x[IR_BLOCK];
    for (int k = 0; k < cab.parts; k++) {
        for (int i = 0; i < IR_BLOCK; i++) {
            uint32_t sm = (uint32_t)(k * IR_BLOCK + i);
            x[i] = sm < length ? rdf(p + 16 + 4 * sm) : 0.0f;
        }
        cab.set_part(k, x);
    }
    cab.lim = cab.parts;
    c.faded = -1;
    apply_len(c);
    cab.reset();
    c.loaded = 1;
    return 0;
}

/* Cheap enough for the audio interrupt: the ring is not cleared, only entries written since are used. */
extern "C" void ir_reset_at(int en) { C(en).cab.reset(); }
extern "C" void ir_unload_at(int en) { C(en).loaded = 0; }
extern "C" int ir_loaded_at(int en) { return C(en).loaded; }
extern "C" uint32_t ir_length_at(int en) { return C(en).loaded ? C(en).length : 0; }
extern "C" uint32_t ir_skipped_at(int en) { return C(en).loaded ? C(en).skip : 0; }
extern "C" void ir_set_len_at(int en, uint32_t n) { CabE &c = C(en); c.want_len = n; if (c.loaded) apply_len(c); }
extern "C" uint32_t ir_used_at(int en) { return C(en).loaded ? (uint32_t)C(en).cab.lim * IR_BLOCK : 0; }

extern "C" void ir_process_at(int en, const float *in, float *out, int n)
{
    CabE &c = C(en);
    if (!c.loaded) {
        if (out != in) for (int i = 0; i < n; i++) out[i] = in[i];
        return;
    }
    c.cab.process(in, out, n);
}

/* engine 0: the first Cab (the API before build 139) */
extern "C" int ir_load(const void *blob, size_t len) { return ir_load_at(0, blob, len); }
extern "C" void ir_reset(void) { ir_reset_at(0); }
extern "C" void ir_unload(void) { ir_unload_at(0); }
extern "C" int ir_loaded(void) { return ir_loaded_at(0); }
extern "C" uint32_t ir_length(void) { return ir_length_at(0); }
extern "C" uint32_t ir_skipped(void) { return ir_skipped_at(0); }
extern "C" void ir_set_len(uint32_t n) { ir_set_len_at(0, n); }
extern "C" uint32_t ir_used(void) { return ir_used_at(0); }
extern "C" void ir_process(const float *in, float *out, int n) { ir_process_at(0, in, out, n); }
