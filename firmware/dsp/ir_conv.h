/* Cabinet IR: uniformly partitioned convolution (overlap-save, 32-sample partitions, 64-point FFT).
 * No latency beyond the 32-sample audio block. Cost grows with the IR length: about 7 % of the core
 * at the full 4096 samples (85 ms at 48 kHz).
 *
 * Blob (tools/ir2os.py), little-endian:
 *   0  "OSIR"   magic
 *   4  u32 version = 1
 *   8  u32 n     samples (1..IR_MAX)
 *   12 f32 sample_rate (48000)
 *   16 f32 samples[n]   (already level-matched by the tool) */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define IR_MAX   4096
#define IR_BLOCK 32

#ifdef __cplusplus
extern "C" {
#endif

int ir_validate(const void *blob, size_t len);   /* 0 = loadable */
int ir_load(const void *blob, size_t len);       /* call with the DSP paused; 0 = ok */
void ir_unload(void);                            /* no IR: ir_process passes audio through */
int ir_loaded(void);
uint32_t ir_length(void);
uint32_t ir_skipped(void);                       /* samples of leading silence dropped at load (v38) */
void ir_reset(void);                             /* clear the history (silence) */
/* v73: the Cab's Length: play the first n samples (rounded up to 32; 0: all), the last 32 faded out. Main loop; kept
 * across loads. ir_used: the samples played. */
void ir_set_len(uint32_t n);
uint32_t ir_used(void);
/* n must be a multiple of IR_BLOCK. in and out may be the same buffer. */
void ir_process(const float *in, float *out, int n);

/* build 139: an engine per Cab (the functions above are engine 0's). Engine 1, the second Cab, has its memory in OCRAM
 * (slower than engine 0's DTCM). */
#define IR_ENGINES 2
int ir_load_at(int e, const void *blob, size_t len);
void ir_unload_at(int e);
int ir_loaded_at(int e);
uint32_t ir_length_at(int e);
uint32_t ir_skipped_at(int e);
void ir_reset_at(int e);
void ir_set_len_at(int e, uint32_t n);
uint32_t ir_used_at(int e);
void ir_process_at(int e, const float *in, float *out, int n);

#ifdef __cplusplus
}
#endif
