/* Open Stomp effect SDK: parts that behave like circuit parts, for effects scripted from a schematic. Signals in
 * volts: 1.0 = 1 V (a guitar's pickups give roughly 0.1 to 1 V peaks).
 *
 *   Diode          a diode's model: saturation current and ideality (Si 1N914 / 1N4148, Ge, red LED)
 *   DiodeClipper   a resistor into a pair of diodes to ground, solved exactly (the diode equation, worked out
 *                  once into a table at set(): per sample it costs a table read). Asymmetric pairs too.
 *   Curve<N>       any memoryless curve, tabulated at set-up and read with linear interpolation
 *   Slew           an op-amp's slew rate: the output moves at most so many volts per second
 *
 * Run the clipping parts inside Oversample4: they make harmonics far above the input's. */
#pragma once
#include "math.h"

namespace os {

struct Diode {
    float is, n;                                                   /* saturation current (A), ideality */
    static constexpr float VT = 0.02585f;                          /* thermal voltage at 27 C */
};
namespace diode {
constexpr Diode Si{2.52e-9f, 1.752f};                              /* 1N914 / 1N4148 (their SPICE models) */
constexpr Diode Ge{1.0e-6f, 1.5f};                                 /* germanium, approximate: ~0.25 V at 1 mA */
constexpr Diode LedRed{5.0e-18f, 2.0f};                            /* a red LED, approximate: ~1.7 V at 1 mA */
}

template <int N = 512>
struct Curve {
    float lo = -1.0f, hi = 1.0f, k = 0.0f;
    float t[N + 1] = {};
    template <class F> void set(float from, float to, F f)
    {
        lo = from; hi = to; k = (float)N / (to - from);
        for (int i = 0; i <= N; i++) t[i] = f(from + (to - from) * (float)i / (float)N);
    }
    float operator()(float x) const                                /* (outside lo..hi: the end values) */
    {
        float u = (x - lo) * k;
        if (!(u > 0.0f)) return t[0];
        if (u >= (float)N) return t[N];
        int i = (int)u;
        return t[i] + (t[i + 1] - t[i]) * (u - (float)i);
    }
};

/* the voltage across a diode pair (up: conducts for positive v; down: for negative) fed by vin through r ohms:
 * (vin - v) / r = i_up(v) - i_down(-v). Newton's method from guess, kept inside a bracket (bisection when a step
 * would leave it): a few iterations from a neighbouring answer. */
inline float diode_pair_solve(float vin, float r, Diode up, Diode down, float guess = 0.0f)
{
    const float nu = up.n * Diode::VT, nd = down.n * Diode::VT;
    float a = vin < 0.0f ? vin : 0.0f, b = vin < 0.0f ? 0.0f : vin, v = clamp(guess, a, b);
    for (int it = 0; it < 80; it++) {
        float eu = exp2(clamp(v / nu, -80.0f, 80.0f) * 1.44269504f), ed = exp2(clamp(-v / nd, -80.0f, 80.0f) * 1.44269504f);
        float f = (vin - v) / r - (up.is * (eu - 1.0f) - down.is * (ed - 1.0f));
        if (f > 0.0f) a = v; else b = v;                            /* (f falls as v rises: the root is in a..b) */
        float df = -1.0f / r - up.is / nu * eu - down.is / nd * ed;
        float nv = v - f / df;
        if (!(nv > a && nv < b) || it % 3 == 2) nv = 0.5f * (a + b);   /* (and every third step: far from the root,
                                                                       Newton creeps a few tens of mV a step) */
        if (abs(nv - v) < 1e-7f) return nv;
        v = nv;
    }
    return v;
}

struct DiodeClipper {
    Curve<1024> c;
    /* r: the series resistor (ohms); range: the largest input (volts) it must handle exactly */
    void set(float r, Diode up, Diode down, float range = 12.0f)  /* (in init(): ~1,000 solves; see core.h on reset) */
    {
        float last = 0.0f;
        c.set(-range, range, [&](float v) { return last = diode_pair_solve(v, r, up, down, last); });
    }
    void set(float r, Diode d, float range = 12.0f) { set(r, d, d, range); }
    float tick(float vin) const { return c(vin); }
};

struct Slew {
    float y = 0.0f, max_step = 1.0f;
    /* volts per microsecond (a datasheet's slew rate), at the rate it runs (4x: fs * 4) */
    void set(float v_per_us, float rate) { max_step = v_per_us * 1.0e6f / rate; }
    float tick(float x) { float d = clamp(x - y, -max_step, max_step); y += d; return y; }
    void reset() { y = 0.0f; }
};

} // namespace os
