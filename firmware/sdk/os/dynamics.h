/* Open Stomp effect SDK: dynamics.
 *
 *   Compressor   a peak follower (attack, release) into a soft-knee gain computer in dB: gain(x) per sample
 *                gives the gain to multiply x by (make-up included). prime(level) starts it at a level instead
 *                of silence, so switching it on doesn't burst with make-up gain.
 *   Gate         below the threshold, fades to silence (with hysteresis and a release) */
#pragma once
#include "math.h"
#include "mod.h"

namespace os {

struct Compressor {
    Envelope env;
    float thr = 0.0f, slope = 0.0f, knee = 6.0f, makeup = 0.0f;
    /* thr_db: where it starts; ratio: 4 = 4:1; knee_db: the soft knee's width around thr */
    void set(float thr_db, float ratio, float knee_db, float attack_ms, float release_ms, float makeup_db, float fs)
    {
        thr = thr_db; slope = 1.0f / ratio - 1.0f; knee = knee_db > 0.01f ? knee_db : 0.01f; makeup = makeup_db;
        env.set(attack_ms, release_ms, fs);
    }
    void prime(float level) { env.env = level; }
    float reduction_db(float x)                                    /* (<= 0) */
    {
        env.tick(x);
        float over = osm::db(env.env + 1e-9f) - thr;
        float u = __builtin_fminf(__builtin_fmaxf(over + 0.5f * knee, 0.0f), knee);   /* (no branches) */
        return slope * (u * u * (0.5f / knee) + __builtin_fmaxf(over - 0.5f * knee, 0.0f));
    }
    float gain(float x) { return pow10((reduction_db(x) + makeup) * 0.05f); }
};

struct Gate {
    Envelope env;
    float open_lvl = 0.0f, close_lvl = 0.0f, g = 0.0f, kr = 0.0f, ka = 1.0f;
    void set(float thr_db, float release_ms, float fs)
    {
        open_lvl = db_to_gain(thr_db); close_lvl = db_to_gain(thr_db - 6.0f);   /* 6 dB of hysteresis */
        env.set(0.5f, 30.0f, fs);
        ka = 1.0f - exp2(-1.44269504f / (0.001f * fs));            /* opens in ~1 ms */
        kr = 1.0f - exp2(-1.44269504f / (release_ms * 0.001f * fs));
    }
    float gain(float x)
    {
        float e = env.tick(x);
        float t = e > open_lvl ? 1.0f : e < close_lvl ? 0.0f : (g > 0.5f ? 1.0f : 0.0f);
        g += (t - g) * (t > g ? ka : kr);
        return g;
    }
};

} // namespace os
