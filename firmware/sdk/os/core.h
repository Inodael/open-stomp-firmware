/* Open Stomp effect SDK: the core. An effect is one struct:
 *
 *   struct Tremolo : os::Effect<Tremolo> {
 *       static constexpr os::Info info{"Tremolo", os::Kind::Mod};
 *       os::Knob rate{"Rate", 0.5f, 15, 5, os::Unit::Hz, os::Taper::Log};
 *       os::Knob depth{"Depth", 0, 1, 0.6f, os::Unit::Percent};
 *       os::Lfo lfo;
 *       void block() { lfo.block(rate, n(), fs()); }               // optional: each block, after the knobs glide
 *       float sample(float x) { return x * (1 - depth * (0.5f + 0.5f * lfo.next())); }
 *   };
 *   OS_EFFECT(Tremolo)
 *
 * What the author may write (all optional except one of sample / run):
 *   void init(os::Host &h)      once, before the first block: take memory (h.alloc), set fixed filters
 *   void reset()                when switched on again: back to silence (clear lines and states), keeping what
 *                               init() worked out. Without it the host makes the effect afresh, init() included,
 *                               inside the audio: write reset() when init() does heavy work (tables)
 *   void knobs_changed()        at a block's start, when a knob has moved more than 0.2 % of its range since the
 *                               last call (and before the first block): work out coefficients here
 *   void block()                at every block's start, after knobs_changed
 *   float sample(float x)       one sample in, one out; or
 *   void run(const float *x, float *y, int n)   a whole block (n <= 64; y may be x)
 *
 * Knobs are members, declared in the order the pedal shows them (at most 8). They arrive in natural units (Hz, ms,
 * 0..1), clamped to their range, and glide once per block toward where the knob is (Glide::None: they jump).
 * `knob` (or knob.value()) is the glided value for this block; ramp(knob) slides from the last block's value to this
 * one's across the samples, for gains that must not step.
 *
 * Speed: inside sample(), take ramps and other per-sample values before writing a delay line: after a write the
 * compiler re-reads the effect's members from memory (it can't tell the line from them). For the hottest loops,
 * write run() with block constants in locals, as the firmware's own blocks do.
 *
 * Rules (the build enforces most): no heap, no exceptions, no RTTI, no static constructors with side effects, floats
 * only (no double), no libm: use os/math.h. Memory beyond the struct itself comes from Host::alloc (SDRAM on the
 * pedal). Everything is header-only; the same source builds into the firmware, a desktop tool and the browser. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <new>
#include <type_traits>

namespace os {

enum class Kind : uint8_t { Drive, Mod, Delay, Reverb, Other };
enum class Io : uint8_t { Mono, MonoToStereo, Stereo };          /* (the pedal's chain is mono: Mono for now) */
/* None: the effect's output is the block's output; Off fades to the dry signal.
 * RingOut: the effect returns only its wet part, which the host adds to the dry signal; Off stops feeding it and
 * lets what it holds ring out (delays, reverbs). */
enum class Tail : uint8_t { None, RingOut };
enum class Unit : uint8_t { None, Percent, dB, Hz, ms, Cents, Semitones, Ratio, List };
enum class Taper : uint8_t { Linear, Log };                       /* Log: the knob moves in ratios (Hz, ms) */
enum class Glide : uint8_t { Smooth, None };

/* static constexpr os::Info info = os::Info{"Name", os::Kind::Delay}.ring_out();   (the options chain) */
struct Info {
    const char *name;
    Kind kind;
    Io io_ = Io::Mono;
    Tail tail = Tail::None;
    uint16_t warm_ms = 0;              /* Tail::None: run silently this long after a restart (lines filling) */
    uint16_t quiet_ms = 0;             /* Tail::RingOut: silent this long once off, it stops running (0: 6 s) */
    constexpr Info ring_out(uint16_t quiet = 0) const { Info i = *this; i.tail = Tail::RingOut; i.quiet_ms = quiet; return i; }
    constexpr Info warm(uint16_t ms) const { Info i = *this; i.warm_ms = ms; return i; }
    constexpr Info io(Io v) const { Info i = *this; i.io_ = v; return i; }
};

constexpr int MAX_KNOBS = 8;
constexpr int MAX_BLOCK = 64;

class Knob;
namespace detail { class Base; inline Base *building = nullptr; }

/* ---- Knob ------------------------------------------------------------------------------------------------- */
class Knob {
public:
    Knob(const char *name, float lo, float hi, float def, Unit unit = Unit::None, Taper taper = Taper::Linear,
         Glide glide = Glide::Smooth)
        : name_(name), lo_(lo), hi_(hi), def_(def), unit_(unit), taper_(taper), glide_(glide) { enlist(); }
    /* a list: labels[0..n-1], the value is the index (never glides) */
    Knob(const char *name, const char *const *labels, int n, int def)
        : name_(name), lo_(0), hi_((float)(n - 1)), def_((float)def), labels_(labels), unit_(Unit::List),
          taper_(Taper::Linear), glide_(Glide::None) { enlist(); }
    Knob(const Knob &) = delete;
    Knob &operator=(const Knob &) = delete;

    operator float() const { return cur_; }
    float value() const { return cur_; }
    float previous() const { return prev_; }                       /* the last block's value */
    int index() const { return (int)(cur_ + 0.5f); }               /* a list knob's choice */

    const char *name() const { return name_; }
    float lo() const { return lo_; }
    float hi() const { return hi_; }
    float def() const { return def_; }
    Unit unit() const { return unit_; }
    Taper taper() const { return taper_; }
    Glide glide() const { return glide_; }
    const char *label(int i) const { return labels_ && i >= 0 && i <= (int)hi_ ? labels_[i] : nullptr; }

private:
    friend class detail::Base;
    inline void enlist();
    float clamp(float v) const { return !(v >= lo_) ? lo_ : v > hi_ ? hi_ : v; }
    const char *name_;
    float lo_, hi_, def_;
    const char *const *labels_ = nullptr;
    Unit unit_;
    Taper taper_;
    Glide glide_;
    float cur_ = 0, prev_ = 0, step_ = 0, made_ = 0;      /* step_: cur_ - prev_ */
};

/* ---- Host: what the pedal (or the desktop tool) gives an effect ------------------------------------------ */
struct Host {
    float fs = 48000.0f;                       /* sample rate */
    int max_block = 32;                        /* the most samples a block can have */
    /* memory: zeroed floats from the effect's arena (SDRAM on the pedal); nullptr and failed() when it is used up */
    float *alloc(uint32_t n)
    {
        n = (n + 7u) & ~7u;                                         /* 32-byte steps: cache lines */
        if (n > size - used) { short_ = true; return nullptr; }
        float *p = mem + used;
        used += n;
        for (uint32_t i = 0; i < n; i++) p[i] = 0.0f;
        return p;
    }
    bool failed() const { return short_; }
    uint32_t used_floats() const { return used; }

    float *mem = nullptr;                      /* (set by whoever runs the effect) */
    uint32_t size = 0, used = 0;
    bool short_ = false;
};

/* ---- what a host calls: one virtual call per block --------------------------------------------------------- */
/* What the host tells the effect about a block besides the knobs (os::Slot fills it). The block's output is made
 * from the effect's, ramped across the block from a0 to a1:
 *   Tail::None     y = dry + (effect - dry) * a      (a: the On / Off crossfade; 1: the effect alone)
 *   Tail::RingOut  y = dry + effect(dry * a)         (a: what is fed in; the wet part is always added)
 * peak: also measure the effect's own output (|wet| or |effect|) into peak_out. */
struct Frame {
    float a0 = 1.0f, a1 = 1.0f;
    bool peak = false;
    float peak_out = 0.0f;
    float bpm = 120.0f;                        /* the tempo now (tap / MIDI clock) */
};

class Instance {
public:
    /* n <= MAX_BLOCK samples from x to y (may be the same buffer): what the block outputs; kn: the knobs in natural
     * units, in order; k_ctl: this block's glide (0..1, the share of the way to the target) */
    virtual void render(const float *x, float *y, int n, const float *kn, float k_ctl, Frame &m) = 0;
    void render(const float *x, float *y, int n, const float *kn, float k_ctl) { Frame m; render(x, y, n, kn, k_ctl, m); }
    virtual int knob_count() const = 0;
    virtual const Knob *knob(int i) const = 0;
    virtual const Info &info() const = 0;
    /* switched on again: true when the effect reset itself (its reset()); false: the host makes it afresh */
    virtual bool restart() = 0;
protected:
    ~Instance() = default;
};

namespace detail {

template <class T, class = void> struct has_init : std::false_type {};
template <class T> struct has_init<T, std::void_t<decltype(std::declval<T &>().init(std::declval<Host &>()))>> : std::true_type {};
template <class T, class = void> struct has_reset : std::false_type {};
template <class T> struct has_reset<T, std::void_t<decltype(std::declval<T &>().reset())>> : std::true_type {};
template <class T, class = void> struct has_changed : std::false_type {};
template <class T> struct has_changed<T, std::void_t<decltype(std::declval<T &>().knobs_changed())>> : std::true_type {};
template <class T, class = void> struct has_block : std::false_type {};
template <class T> struct has_block<T, std::void_t<decltype(std::declval<T &>().block())>> : std::true_type {};
template <class T, class = void> struct has_sample : std::false_type {};
template <class T> struct has_sample<T, std::void_t<decltype(std::declval<T &>().sample(0.0f))>> : std::true_type {};
template <class T, class = void> struct has_run : std::false_type {};
template <class T> struct has_run<T, std::void_t<decltype(std::declval<T &>().run((const float *)0, (float *)0, 0))>> : std::true_type {};

class Base : public Instance {
public:
    Base() { building = this; }
    Base(const Base &) = delete;
    Base &operator=(const Base &) = delete;

    int knob_count() const override { return nk_; }
    const Knob *knob(int i) const override { return i >= 0 && i < nk_ ? knobs_[i] : nullptr; }

    /* for the effect */
    float fs() const { return fs_; }
    int n() const { return n_; }                                    /* this block's length */
    float glide_k() const { return k_; }                            /* this block's glide (for os::Smooth) */
    float bpm() const { return bpm_; }                              /* the tempo (tap / MIDI clock) */
    float frac() const { return f_; }                               /* (in sample()) this sample's share, 1/n .. 1 */
    float frac(int i) const { return (float)(i + 1) * inv_; }      /* sample i's share of the block, 1/n .. 1 */
    float ramp(const Knob &k) const { return k.prev_ + k.step_ * f_; }               /* (in sample()) */
    float ramp(const Knob &k, int i) const { return k.prev_ + k.step_ * frac(i); }    /* (in run()) */

protected:
    friend class os::Knob;
    void add(Knob *k) { if (nk_ < MAX_KNOBS) knobs_[nk_++] = k; else too_many_ = true; }
    void start(Host &h) { fs_ = h.fs; first_ = true; building = nullptr; if (too_many_) h.short_ = true; }
    /* glide the knobs; true when knobs_changed is due */
    bool knobs(const float *kn, float k)
    {
        k_ = k;
        bool due = first_;
        for (int i = 0; i < nk_; i++) {
            Knob &c = *knobs_[i];
            float t = c.clamp(kn[i]);
            c.prev_ = first_ ? t : c.cur_;
            c.cur_ = first_ || c.glide_ == Glide::None ? t : c.cur_ + (t - c.cur_) * k;
            c.step_ = c.cur_ - c.prev_;
            float d = c.cur_ - c.made_, tol = 0.002f * (c.hi_ - c.lo_);
            due |= d > tol || d < -tol;
        }
        if (due) for (int i = 0; i < nk_; i++) knobs_[i]->made_ = knobs_[i]->cur_;
        first_ = false;
        return due;
    }
    void begin(int n) { n_ = n; inv_ = 1.0f / (float)n; }
    static float peak(float p, float v, bool on) { float a = v < 0.0f ? -v : v; return on && a > p ? a : p; }
    float fs_ = 48000.0f, inv_ = 1.0f / 32.0f, k_ = 0.0f, f_ = 0.0f, bpm_ = 120.0f;
    int n_ = 32;
    Knob *knobs_[MAX_KNOBS] = {};
    int nk_ = 0;
    bool first_ = true, too_many_ = false;
};

} // namespace detail

inline void Knob::enlist() { if (detail::building) detail::building->add(this); }

/* ---- Effect<T>: the base every effect derives from --------------------------------------------------------- */
template <class T>
class Effect : public detail::Base {
public:
    const Info &info() const override { return T::info; }
    bool restart() override
    {
        if constexpr (detail::has_reset<T>::value) { static_cast<T &>(*this).reset(); first_ = true; return true; }
        else return false;
    }
    using Instance::render;
    __attribute__((flatten)) void render(const float *x, float *y, int n, const float *kn, float k_ctl, Frame &m) override
    {
        static_assert(detail::has_sample<T>::value || detail::has_run<T>::value, "an effect needs sample() or run()");
        T &self = static_cast<T &>(*this);
        if (n < 1) return;
        if (n > MAX_BLOCK) n = MAX_BLOCK;
        begin(n);
        bpm_ = m.bpm;
        bool due = knobs(kn, k_ctl);
        if constexpr (detail::has_changed<T>::value) if (due) self.knobs_changed();
        (void)due;
        if constexpr (detail::has_block<T>::value) self.block();
        /* the host's mixing, fused into the effect's own loop (one pass, no copies) */
        const bool full = m.a0 == 1.0f && m.a1 == 1.0f;
        const float a0 = m.a0, da = m.a1 - m.a0, inv = inv_;    /* (locals: the effect's writes can't touch them) */
        float pk = 0.0f;
        if constexpr (detail::has_run<T>::value) {
            float w[MAX_BLOCK];
            if constexpr (T::info.tail == Tail::RingOut) {
                for (int i = 0; i < n; i++) w[i] = full ? x[i] : x[i] * (a0 + da * frac(i));
                self.run(w, w, n);
                for (int i = 0; i < n; i++) { pk = peak(pk, w[i], m.peak); y[i] = x[i] + w[i]; }
            } else {
                self.run(x, w, n);
                for (int i = 0; i < n; i++) {
                    pk = peak(pk, w[i], m.peak);
                    y[i] = full ? w[i] : x[i] + (w[i] - x[i]) * (a0 + da * (float)(i + 1) * inv);
                }
            }
        } else if constexpr (T::info.tail == Tail::RingOut) {
            if (full && !m.peak)
                for (int i = 0; i < n; i++) { f_ = (float)(i + 1) * inv; float d = x[i]; y[i] = d + self.sample(d); }
            else
                for (int i = 0; i < n; i++) {
                    f_ = (float)(i + 1) * inv;
                    float d = x[i], w = self.sample(d * (a0 + da * f_));
                    pk = peak(pk, w, m.peak);
                    y[i] = d + w;
                }
        } else {
            if (full && !m.peak)
                for (int i = 0; i < n; i++) { f_ = (float)(i + 1) * inv; y[i] = self.sample(x[i]); }
            else
                for (int i = 0; i < n; i++) {
                    f_ = (float)(i + 1) * inv;
                    float d = x[i], w = self.sample(d);
                    pk = peak(pk, w, m.peak);
                    y[i] = d + (w - d) * (a0 + da * (float)(i + 1) * inv);
                }
        }
        m.peak_out = pk;
    }
    /* construct in mem (sizeof(T) bytes, aligned), take memory, ready to run; nullptr when it doesn't fit */
    static Instance *make(void *mem, Host &h)
    {
        T *e = new (mem) T();
        e->start(h);
        if constexpr (detail::has_init<T>::value) e->init(h);
        return h.failed() ? nullptr : e;
    }
};

/* what OS_EFFECT publishes: enough for a host to list, size and start the effect */
struct Descriptor {
    const Info *info;
    uint32_t size, align;
    Instance *(*make)(void *mem, Host &h);
};
template <class T> constexpr Descriptor describe() { return {&T::info, sizeof(T), alignof(T), &T::make}; }

} // namespace os

/* names the effect for the host: os_effect_<T> */
#define OS_EFFECT(T) inline constexpr os::Descriptor os_effect_##T = os::describe<T>();
