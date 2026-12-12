/* Open Stomp effect SDK: 4x oversampling around a non-linear stage, with the firmware's own anti-alias filter
 * (dsp/os4_fir.h: 160 taps, passband to 18 kHz, -97 dB from 28 kHz) and CMSIS-DSP's polyphase FIR.
 *
 *   os::Oversample4 up;                          // a member; up.init() in init()
 *   up.run(w, n, [](float s) { return os::knee_clip(s, 0.1f); });   // w: n samples, in place
 *
 * It is most of a drive's cost: the whole of Red Drive (effects/red_drive.h) is about 30,000 instructions a
 * 32-sample block, a tenth of the pedal's budget (tests/sdk_cost.py). */
#pragma once
#include "core.h"
#include "arm_math.h"
#include "../../dsp/os4_fir.h"

namespace os {

namespace detail {
inline float os4_up[160];                                          /* the FIR x 4 (zero-stuffing loses 4 x) */
inline bool os4_made = false;
}

class Oversample4 {
public:
    static constexpr int R = 4, TAPS = 160;
    void init()
    {
        if (!detail::os4_made) { for (int i = 0; i < TAPS; i++) detail::os4_up[i] = os4_fir[i] * (float)R; detail::os4_made = true; }
        arm_fir_interpolate_init_f32(&up_, R, TAPS, detail::os4_up, up_state_, MAX_BLOCK);
        arm_fir_decimate_init_f32(&down_, TAPS, R, os4_fir, down_state_, R * MAX_BLOCK);
    }
    void reset() { init(); }                                       /* (CMSIS's init clears the filters' history) */
    template <class F> void run(float *w, int n, F f)
    {
        if (n < 1) return;
        arm_fir_interpolate_f32(&up_, w, u_, (uint32_t)n);
        for (int i = 0; i < R * n; i++) u_[i] = f(u_[i]);
        arm_fir_decimate_f32(&down_, u_, w, (uint32_t)(R * n));
    }
private:
    arm_fir_interpolate_instance_f32 up_;
    arm_fir_decimate_instance_f32 down_;
    float up_state_[TAPS / R + MAX_BLOCK - 1];
    float down_state_[TAPS + R * MAX_BLOCK - 1];
    float u_[R * MAX_BLOCK];
};

} // namespace os
