/* v73: the Light amp: a cheap stand-in for the loaded NAM model, fitted to it on a computer (tools/namlight.py):
 * a 512-tap filter, a curve, a 512-tap filter (G1 -> f(u + b) - f(b) -> G2). About a quarter of the model's DSP.
 * It lives in the NAM arena's spare memory (nam_spare), so it is loaded after the model, and again after every
 * model load.
 *
 * Blob ("light data", the NAM slot's last 4 KB sector, LIGHT_OFF), little-endian:
 *   0  "OSLT"   magic
 *   4  u32 version = 1
 *   8  u32 len       the whole blob's bytes (<= 4096)
 *   12 u32 crc32     of bytes [16, len) (the app checks it)
 *   16 u32 model_crc the NAM payload's CRC (the slot header's) it was fitted to: other models ignore it
 *   20 u16 n1, u16 n2      the filters' taps (1..512)
 *   24 f32 s1, f32 s2      tap = int16 * s
 *   32 f32 R, f32 b, u32 K the curve: K + 1 values at -R .. R evenly (K 1..64), flat outside; b its bias
 *   44 f32 v[K + 1]
 *   then i16 g1[n1], i16 g2[n2] */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define LIGHT_OFF   0x3000u     /* in a NAM slot */
#define LIGHT_MAX   4096u
#define LIGHT_TAPS  512

#ifdef __cplusplus
extern "C" {
#endif

int light_validate(const void *blob, size_t len, uint32_t model_crc);   /* 0 = loadable for that model */
int light_load(const void *blob, size_t len, uint32_t model_crc);       /* after nam_load, DSP paused; 0 = ok */
void light_unload(void);
int light_loaded(void);
void light_reset(void);                          /* silence (cheap: the audio interrupt) */
/* n: a multiple of 32; in may be out */
void light_process(const float *in, float *out, int n);
/* build 139: per NAM engine (nam_a2.h NAM_ENGINES; the functions above are engine 0's) */
int light_load_at(int e, const void *blob, size_t len, uint32_t model_crc);
void light_unload_at(int e);
int light_loaded_at(int e);
void light_reset_at(int e);
void light_process_at(int e, const float *in, float *out, int n);

#ifdef __cplusplus
}
#endif
