/* Open Stomp effect SDK: the host's side. A Slot runs one effect in the chain the way the firmware's own blocks
 * run (dsp/fx_types.h), so an effect author never writes this:
 *
 *   Tail::None     On / Off crossfades with the dry signal over 10 ms. Once off and faded, the effect isn't run at
 *                  all (it costs nothing); turned on again it starts afresh (made again: its lines empty, its LFOs
 *                  at the start) and runs silently for Info::warm_ms before fading in, so its lines aren't heard
 *                  filling.
 *   Tail::RingOut  The effect returns its wet part; the slot adds it to the dry signal. Off glides what is fed to
 *                  it to nothing, so what it holds rings out. Once off with its output below -100 dB for
 *                  Info::quiet_ms (default 6 s: longer than any line can still bring back), it isn't run.
 *
 * The slot owns the effect's memory: mem (the object, aligned to 16) and the arena its Host hands out. */
#pragma once
#include "core.h"

namespace os {

class Slot {
public:
    /* d: the effect (its descriptor); obj: d.size bytes for the object; arena / n: its memory (floats) */
    bool start(const Descriptor &d, void *obj, float *arena, uint32_t n, float fs, int max_block)
    {
        d_ = &d; obj_ = obj; mem_ = arena; n_ = n; fs_ = fs; max_block_ = max_block;
        amt_ = 0.0f; send_ = 0.0f; quiet_ = 0; warm_ = 0;
        stale_ = true;                                             /* (switched on: made afresh, warmed, faded in) */
        return make();
    }
    bool ok() const { return e_ != nullptr; }
    Instance *effect() const { return e_; }

    /* in place: x[0..n) (n <= MAX_BLOCK); on: the block's switch; kn: its knobs; k_ctl: this block's glide */
    void process(float *x, int n, bool on, const float *kn, float k_ctl, float bpm = 120.0f)
    {
        process(x, nullptr, n, on, kn, k_ctl, bpm);
    }
    /* stereo: x left, y right, in place (a mono effect plays their mix, to both); y nullptr: mono, as above */
    void process(float *x, float *y, int n, bool on, const float *kn, float k_ctl, float bpm = 120.0f)
    {
        bpm_ = bpm;
        if (!e_ || n < 1) return;
        if (n > MAX_BLOCK) n = MAX_BLOCK;
        if (d_->info->tail == Tail::RingOut) ring(x, y, n, on, kn, k_ctl);
        else fade(x, y, n, on, kn, k_ctl);
    }

private:
    bool make()
    {
        Host h;
        h.fs = fs_; h.max_block = max_block_; h.mem = mem_; h.size = n_;
        e_ = d_->make(obj_, h);
        return e_ != nullptr;
    }
    void render(float *x, float *y, int n, const float *kn, float k_ctl, Frame &m)
    {
        if (y) e_->render2(x, y, x, y, n, kn, k_ctl, m);
        else e_->render(x, x, n, kn, k_ctl, m);
    }
    void fade(float *x, float *y, int n, bool on, const float *kn, float k_ctl)
    {
        float target = on ? 1.0f : 0.0f, step = (float)n / (0.010f * fs_);
        if (amt_ == 0.0f && target == 0.0f && warm_ == 0) { stale_ = true; return; }   /* off: nothing to run */
        if (stale_) {                                              /* on again: from the start */
            stale_ = false;
            if (!e_->restart() && !make()) return;               /* (its own reset(), else made afresh) */
            warm_ = (int)((float)d_->info->warm_ms * 0.001f * fs_ / (float)n + 0.999f);
        }
        if (warm_ > 0) { warm_--; target = 0.0f; }
        Frame m;
        m.bpm = bpm_;
        m.a0 = amt_;
        m.a1 = amt_ < target ? (amt_ + step > target ? target : amt_ + step) : (amt_ - step < target ? target : amt_ - step);
        render(x, y, n, kn, k_ctl, m);                            /* (a = 0 throughout: the dry signal, exactly) */
        amt_ = m.a1;
    }
    void ring(float *x, float *y, int n, bool on, const float *kn, float k_ctl)
    {
        Frame m;
        m.bpm = bpm_;
        m.a0 = send_;
        m.a1 = send_ + ((on ? 1.0f : 0.0f) - send_) * k_ctl;
        if (m.a1 < 1e-6f) m.a1 = 0.0f;
        send_ = m.a1;
        bool still = m.a0 == 0.0f && m.a1 == 0.0f;
        uint32_t hold = (uint32_t)((float)(d_->info->quiet_ms ? d_->info->quiet_ms : 6000) * 0.001f * fs_);
        if (still && quiet_ > hold) return;                        /* rung out: nothing to run */
        m.peak = still;
        render(x, y, n, kn, k_ctl, m);
        quiet_ = still && m.peak_out < 1e-5f ? quiet_ + (uint32_t)n : 0u;
    }

    const Descriptor *d_ = nullptr;
    Instance *e_ = nullptr;
    void *obj_ = nullptr;
    float *mem_ = nullptr;
    uint32_t n_ = 0, quiet_ = 0;
    float fs_ = 48000.0f, amt_ = 0.0f, send_ = 0.0f, bpm_ = 120.0f;
    int max_block_ = 32, warm_ = 0;
    bool stale_ = false;
};

} // namespace os
