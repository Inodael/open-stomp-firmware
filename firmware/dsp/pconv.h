/* Uniformly partitioned overlap-save convolution, the engine of the Cab (ir_conv.cpp) and, v73, of the Light amp's
 * two filters (nam_light.cpp). 32-sample partitions, 64-point FFT, no latency beyond the 32-sample block.
 *
 * Every 32 samples: FFT the last 64 input samples (previous block + this block) into the frequency-domain delay line
 * X, accumulate Y = sum_k H_k * X_(now-k) over the partitions in use, inverse FFT, output the last 32 samples. H_k is
 * the FFT of the filter's samples [32k, 32k+32) padded with 32 zeros, scaled by 1/64 so the inverse needs no scaling.
 * Real signals: only bins 0..32 are kept. The arrays are bin-major ([bin][partition]) so the inner loop over
 * partitions reads contiguous memory. C++ only. */
#pragma once
#include <stdint.h>

#define PC_BLOCK 32
#define PC_N     64
#define PC_BINS  33

void os_fft64(float *re, float *im);                       /* in place, radix-2 */

struct PConv {
    float *Hr, *Hi, *Xr, *Xi;     /* [PC_BINS][P] each */
    float *frame;                 /* PC_N: previous block | current block */
    int P;                        /* partitions room (a power of two: the ring's index mask) */
    int parts;                    /* partitions of the filter */
    int lim;                      /* partitions in use (<= parts) */
    int head, fill;               /* fill: ring entries written since the last reset */

    static uint32_t floats(int P) { return 4u * PC_BINS * (uint32_t)P + PC_N; }
    void init(float *mem, int P_);                         /* mem: floats(P_), no filter (parts 0) */
    void set_part(int k, const float *x);                  /* partition k from 32 samples */
    void get_part(int k, float *x) const;                  /* partition k's 32 samples back */
    void reset();                                          /* silence (cheap: the ring is not cleared) */
    void process(const float *in, float *out, int n);      /* n: a multiple of 32; in may be out */
};
