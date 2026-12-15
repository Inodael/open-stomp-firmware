/* v60: the full Dual Stomp's expression pedal (docs/OTHER-PEDALS.md). Included by main.c after buttons.h; its
 * settings (s_exp_*) and rows (g_expr) are declared there.
 *
 * Which pedal: the unit config at flash 0x60010000 starts "BOOT JME=n" (1 the full Dual Stomp, 2 the Lite; the stock
 * apps read the same digit). Settings > Expression pedal: Auto uses the pedal only on model 1.
 * The pedal: ADC1 IN3 (GPIO_AD_B0_14, 12-bit, read at 100 Hz, smoothed), from its heel end (s_exp_lo) to its toe end
 * (s_exp_hi), both set by Calibrate (build 125: pedals.h, the ends reached), with 3 % dead at each end. The button: GPIO1_15 (GPIO_AD_B0_15), low while
 * pressed; on the Lite the same pin reads low all the time, so it is only read with the pedal in use.
 * Two slots, A and B, the button switching them (Pedal button: Switch A / B, as stock's Volume / Wah). Unmapped, A is
 * a volume pedal (the master volume curve, x the master knob) and B the Wah block's Position (v60e: the button then
 * switches the Wah block on / off, and its state is the slot: B while it is on). Either
 * may drive any control instead, as a MIDI CC does: in the CC maps (ccmap.h) they are CCs EXP_CC + 0 / 1, learnt by
 * moving the pedal (a quarter of its travel) while MIDI learn is on, or set over USB ("cc set g 128 <target>").
 * Build 89 (#14): Settings > Expression pedal maps them too: Slot A / Slot B (what it drives; a press: learn into that
 * slot, whichever is in use: select a control, move the pedal), and for a mapped slot its range (at heel / at toe, in
 * percent of the control's range: every entry of the slot's map in use) and Clear (both maps: Volume / Wah again).
 * Build 122 (#64): under each slot, a row per control its global map drives (a press: the CC editor: slot, at heel /
 * at toe, map, remove) and Add Control; a preset's own: the Preset page (settings.h).
 * Build 122 (#63): the Tiny Stomp's Exp / Ctrl jack (jack_poll below): an expression pedal or a footswitch.
 * Build 124 (#66): no slots: the pedal is one of the pedals (pedals.h: its states, buttons, controls; the full Dual
 * Stomp's comes set up as the slots were: two states, volume and the Wah, its button stepping through them). Here: the
 * readings, the position (ex.pos), the button and the jack's switches (pd_hw_press), calibration. */

#define EXP_DEAD 0.03f
static char *cc_pretty(char *o, int t, int max);         /* (settings.h) */
static void cced_open(int pre, int i);
static struct {
    int seeded, raw;
    float sm, pos, sent;                                   /* smoothed reading, position 0..1, last sent to a map */
    int btn, btn_cnt;                                      /* the button (debounced), its count of differing reads */
    uint32_t pre_ms;
    float learn_ref;
    int learn_was;
    int learn_slot;                                        /* build 89: 0, or 1 + the slot armed from Settings */
    uint32_t learn_ms;
} ex;

__attribute__((noipa)) static void model_read(void)   /* (noipa: tests) */
{
    const volatile char *p = FLASH_XIP(0x60010000u);         /* (flash, read in place) */
    static const char k[] = "BOOT JME=";
    hw_model = 0;
    for (int i = 0; i < 9; i++) if (p[i] != k[i]) return;
    char c = p[9];
    hw_model = c >= '0' && c <= '9' ? c - '0' : 0;
}
/* ---- build 122 (#63): the Tiny Stomp's Exp / Ctrl jack (measured 2026-12-15, docs/OTHER-PEDALS.md) ------------------
 * Tip: AD_B0_13 (ADC1 IN2), a weak pull-up (about 100 k: 4079 with nothing on it). Ring: AD_B0_12 (IN1), a strong one
 * (about 1 k): the expression pedal's supply. Plug: AD_B0_09 (GPIO1_09), the jack's switch, high with a plug in, low
 * without (build 124: nothing plugged in whenever it is low; the pins alone can't tell: the tip read 689 unplugged).
 * What is plugged in (Jack: Auto): the readings, once they have pointed the same way for half a second (the approach
 * of torvalds/GuitarPedal's exp.h; our own code and thresholds):
 *   a TS footswitch: the ring at the sleeve (a TS plug), the tip at its pull-up (open);
 *   an expression pedal: the ring off the sleeve (a TRS pedal), or the tip between the rails (a reversed pedal at
 *     its heel, or a pot on a TS plug); both at a rail (a pressed switch, both pull-ups) says nothing new.
 * Wiring (Auto): the pin that reads lower is the wiper: the tip on Roland / Boss / M-Audio pedals (the ring is the
 * pot's top), the ring on Yamaha / Korg ones; the ring at the sleeve: the tip. The ring's reading, r = x Rp / (x Rp +
 * Rring), is curved: r / (4096 - r) is linear in the travel x again, so the ends are taken in that space.
 * Calibration learns itself: an end past the learnt ones, held three reads in a row, widens them (a glitch can't);
 * kept once they span JK_SPAN (exp_lo / exp_hi, exp_cal: which wiring they are for). Calibrate still sets them. */
#define JK_LOW 100                                         /* a pin at the sleeve (a TS plug's ring, a pressed switch) */
#define JK_HIGH 3900                                       /* a pin at its pull-up (nothing on it, an open switch) */
#define JK_SPAN 200                                        /* learnt ends this far apart are kept (a bass's volume
                                                              pot on a TS plug: about 360) */
enum { JK_NONE, JK_EXP, JK_FS };
static struct {
    int kind, cand, cand_n, eff;                           /* what is plugged in (JK_*); what the readings say, how long;
                                                              what the jack is used as (jk_kind, as last seen) */
    int wire, wcand, wcand_n;                              /* 1 tip, 2 ring: the wiper; its candidate */
    int tip, ring, plug;                                   /* the readings */
    int sw[2], sw_n[2], sw_arm[2];                         /* Footswitch: tip / ring pressed, debounce, released once */
    float lo, hi, ext[2];                                  /* the learnt ends; a candidate end (lo / hi) */
    int learnt, ext_n[2];
    float lo_was, hi_was, cal_was;                         /* (exp_lo / exp_hi / exp_cal changed elsewhere: Calibrate, USB) */
    int settle;                                            /* build 126: polls left before learning (just plugged in) */
} jk;
static int jk_kind(void)                                   /* what the jack is used as (Jack: Auto, Off, Expression, Footswitch) */
{
    int e = sidx(&s_exp_en);
    return e == 1 ? JK_NONE : e == 2 ? JK_EXP : e == 3 ? JK_FS : jk.kind;
}
__attribute__((noipa)) static int exp_here(void)
{
    int e = sidx(&s_exp_en);
    if (tiny) return jk_kind() == JK_EXP;
    return e == 2 || (e == 0 && hw_model == 1);            /* (v61: the Tiny's IN3 is its left footswitch) */
}
static int pd_hw_press(int code);                         /* build 124 (pedals.h): 1 the button / tip, 2 the ring */
static int pd_hw_id(int s);                                /* (the pedal's map id: its state now (s -1), or state s) */

static float jk_lin(float r)                               /* a reading in the wiring's own space (the ring: straight) */
{
    if (jk.wire != 2) return r;
    if (r > 4080.0f) r = 4080.0f;
    return r / (4096.0f - r);
}
static void jk_learn_reset(void)                           /* the wiring changed, or Reset the Calibration */
{
    jk.learnt = 0; jk.lo = jk.hi = -1.0f; jk.ext_n[0] = jk.ext_n[1] = 0;
}
static void jk_sync(void)                                  /* the stored ends, if they are this wiring's */
{
    if (sidx(&s_exp_cal) == jk.wire && s_exp_hi - s_exp_lo >= (float)JK_SPAN * 0.5f) {
        jk.lo = s_exp_lo; jk.hi = s_exp_hi; jk.learnt = 1; jk.ext_n[0] = jk.ext_n[1] = 0;
    } else jk_learn_reset();
    jk.lo_was = s_exp_lo; jk.hi_was = s_exp_hi; jk.cal_was = s_exp_cal;
}
static void jk_learn(float v)                              /* 100 Hz, with the pedal in use: widen the ends */
{
    if (s_exp_lo != jk.lo_was || s_exp_hi != jk.hi_was || s_exp_cal != jk.cal_was) jk_sync();
    if (jk.lo < 0.0f) { jk.lo = jk.hi = v; return; }
    for (int k = 0; k < 2; k++) {
        int past = k ? v > jk.hi + 2.0f : v < jk.lo - 2.0f;   /* (the readings are smoothed; three in a row) */
        if (!past) { jk.ext_n[k] = 0; continue; }
        jk.ext[k] = jk.ext_n[k] == 0 ? v : k ? (v < jk.ext[k] ? v : jk.ext[k]) : (v > jk.ext[k] ? v : jk.ext[k]);
        if (++jk.ext_n[k] < 3) continue;                   /* (held three reads: the least of them) */
        jk.ext_n[k] = 0;
        if (k) jk.hi = jk.ext[k]; else jk.lo = jk.ext[k];
        if (jk.hi - jk.lo >= (float)JK_SPAN) {             /* kept (the settings are saved a second later) */
            jk.learnt = 1;
            s_exp_lo = (float)(int)(jk.lo + 0.5f); s_exp_hi = (float)(int)(jk.hi + 0.5f); s_exp_cal = (float)jk.wire;
            jk.lo_was = s_exp_lo; jk.hi_was = s_exp_hi; jk.cal_was = s_exp_cal;
        }
    }
}
static float jk_pos(float v)                               /* 0..1 before the dead ends */
{
    float lo = jk.learnt ? jk.lo : 20.0f, hi = jk.learnt ? jk.hi : jk.wire == 2 ? 3769.0f : 3700.0f;   /* (unlearnt: as measured) */
    float a = jk_lin(lo), b = jk_lin(hi);
    return b != a ? (jk_lin(v) - a) / (b - a) : 0.0f;
}
static void jk_switches(int ring_too)                      /* Footswitch: the tip's (and a TRS dual one's ring) */
{
    for (int k = 0; k < 2; k++) {
        int r = k ? jk.ring : jk.tip, dn = jk.sw[k] ? r < 2000 : r < 1000;   /* (hysteresis) */
        if (k && !ring_too) dn = 0;
        if (dn == jk.sw[k]) { jk.sw_n[k] = 0; continue; }
        if (++jk.sw_n[k] < 3) continue;                    /* (three equal reads: 30 ms) */
        jk.sw_n[k] = 0; jk.sw[k] = dn;
        if (!dn) jk.sw_arm[k] = 1;                         /* (held when plugged in: nothing until released) */
        else if (jk.sw_arm[k]) pd_hw_press(k + 1);
    }
}
__attribute__((noipa)) static void jack_poll(void)         /* 100 Hz, the Tiny Stomp (noipa: tests) */
{
    int t = adc_read(2), r = adc_read(1);
    if (t < 0 || r < 0) return;
    jk.tip = t; jk.ring = r;
    jk.plug = (int)(REG32(GPIO1_BASE + 8u) >> 9 & 1u);   /* (PSR) */
    int k = JK_NONE;                                       /* what the readings say now */
    if (jk.plug) {                                         /* (build 124: the plug switch decides: unplugged, the tip
                                                              can read ~690, not its pull-up: measured 2026-12-15) */
        k = jk.kind ? jk.kind : JK_NONE;                   /* (nothing new: as it was) */
        if (r < JK_LOW && t > JK_HIGH) k = JK_FS;
        else if (r >= JK_LOW && !(r > JK_HIGH && t > JK_HIGH)) k = JK_EXP;
        else if (r < JK_LOW && t >= JK_LOW && t <= JK_HIGH) k = JK_EXP;
    }
    if (k == JK_NONE || k == jk.kind) { jk.kind = k; jk.cand = k; jk.cand_n = 0; }   /* (unplugged: at once) */
    else {
        if (k != jk.cand) { jk.cand = k; jk.cand_n = 0; }
        if (++jk.cand_n >= 50) { jk.kind = k; jk.cand_n = 0; }   /* (half a second the same way) */
    }
    int kind = jk_kind();
    if (kind != jk.eff) {                                  /* (in use as something else: switches held till released) */
        jk.eff = kind;
        jk.settle = 50;                                    /* (build 126: half a second before its ends are learnt) */
        jk.sw[0] = jk.sw[1] = 1; jk.sw_arm[0] = jk.sw_arm[1] = 0; jk.sw_n[0] = jk.sw_n[1] = 0;
        if (kind != JK_EXP) jk.wire = 0;
    }
    if (kind == JK_FS) { jk_switches(sidx(&s_exp_en) == 3); return; }
    jk.sw[0] = jk.sw[1] = 1; jk.sw_arm[0] = jk.sw_arm[1] = 0;
    if (kind != JK_EXP) { jk.wire = 0; return; }
    int w = sidx(&s_exp_wire), wc = jk.wire ? jk.wire : 1;   /* the wiper: Tip, Ring, or Auto (below) */
    if (w == 0) {
        if (r >= JK_LOW && r >= t + 64) wc = 1;            /* the ring above the tip: it is the pot's top */
        else if (r >= JK_LOW && t >= r + 64) wc = 2;       /* the tip above: the ring is the wiper */
        else if (!jk.wire) wc = 1;                         /* (the ring at the sleeve: a TS plug, or a reversed pedal at
                                                              its heel: the tip until the ring moves) */
    } else wc = w;
    if (wc != jk.wcand) { jk.wcand = wc; jk.wcand_n = 0; }
    if (wc != jk.wire && (w || !jk.wire || ++jk.wcand_n >= 20)) {   /* (Auto: 200 ms the same way) */
        jk.wire = wc;
        ex.seeded = 0;                                     /* (the other pin: smoothing starts again) */
        jk_sync();
    }
}

__attribute__((noipa)) static void exp_poll(void)        /* main loop, 100 Hz (noipa: tests) */
{
    if (tiny) jack_poll();
    if (!exp_here()) {
        ex.seeded = 0;
        return;
    }
    int r = tiny ? (jk.wire == 2 ? jk.ring : jk.tip) : adc_read(3);
    if (r < 0) return;
    if (!ex.seeded) {
        if (!tiny) REG32(0x401F80F8u) = 5u;               /* SW_MUX_CTL_PAD_GPIO_AD_B0_15: ALT5, GPIO1_15 (as stock) */
        ex.seeded = 1; ex.sm = (float)r; ex.btn = 1; ex.btn_cnt = 0;   /* ("held" at start: a press needs a release) */
        ex.sent = -1.0f; ex.pos = -1.0f; ex.pre_ms = preset_ms;
    }
    ex.raw = r;
    ex.sm += ((float)r - ex.sm) * 0.3f;

    int dn = tiny ? 0 : !(GPIO_DR(GPIO1_BASE) >> 15 & 1u);   /* the button: 3 equal reads (30 ms) (the Tiny: none) */
    if (dn == ex.btn) ex.btn_cnt = 0;
    else if (++ex.btn_cnt >= 3) { ex.btn_cnt = 0; ex.btn = dn; if (dn) pd_hw_press(1); }

    float lo = s_exp_lo, hi = s_exp_hi, t = hi != lo ? (ex.sm - lo) / (hi - lo) : 0.0f;
    if (tiny) {                                            /* (build 122: learnt ends, the ring's curve straightened) */
        /* build 126: no learning just after plugging in, nor from a tip above the ring (a TRS pedal's wiper can't be
           above the top of its pot: a plug's contacts going past each other; it learnt 4035 for a pedal topping at
           ~3230, 2026-12-15) */
        if (jk.settle > 0) jk.settle--;
        else if (!(jk.wire == 1 && jk.ring >= JK_LOW && jk.tip > jk.ring + 64)) jk_learn(ex.sm);
        t = jk_pos(ex.sm);
    }
    t = (t - EXP_DEAD) * (1.0f / (1.0f - 2.0f * EXP_DEAD));
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    float d = t - ex.pos;
    if (d > 0.004f || d < -0.004f || ((t == 0.0f || t == 1.0f) && t != ex.pos)) ex.pos = t;   /* (no jitter) */

    if (ex.learn_slot && main_ms - ex.learn_ms > 60000u) { ex.learn_slot = 0; ui_message("Expression learn off", ""); }
    if (cc_learn_on || ex.learn_slot) {                    /* MIDI learn: a quarter of the travel learns the pedal's */
        if (!ex.learn_was) { ex.learn_was = 1; ex.learn_ref = ex.pos; }   /* state now (build 89: or the one armed) */
        float m = ex.pos - ex.learn_ref;
        int id = pd_hw_id(ex.learn_slot - 1);
        if ((m > 0.25f || m < -0.25f) && id >= 0) {
            ex.learn_ref = ex.pos;
            if (cc_learn(id)) ex.learn_slot = 0;
        }
    } else ex.learn_was = 0;
}

static int pd_bar(void);
static int exp_mode(void) { return pd_bar(); }             /* the status bar (pedals.h pd_bar) */

/* ---- Settings > Expression pedal ---- */
static const char *act_exp_pos(int run)                    /* "57 %  (2301)": the position, the reading */
{
    static char t[24];
    if (run) return 0;
    if (!exp_here() || !ex.seeded) return "Not in use";
    char *o = fmt_u(t, (uint32_t)(ex.pos * 100.0f + 0.5f));
    o = put(o, " %  (");
    o = fmt_u(o, (uint32_t)(ex.sm + 0.5f));
    put(o, ")");
    return t;
}
static const char *act_exp_calreset(int run)
{
    if (!run) return "";
    s_exp_lo = 960; s_exp_hi = 3376;
    s_exp_cal = 0;                                         /* (build 122: the Tiny learns its ends again) */
    return "Calibration: as it came";
}

/* ---- build 89 (#14): USB "cc learn a|b|exp_off": the next quarter of the travel learns into the pedal's state 1 / 2 */
__attribute__((noipa, used)) static int exp_learn_slot(void) { return ex.learn_slot; }   /* (tests) */
static void exp_learn_arm(int s)                           /* 1, 2: that state; 0 off */
{
    ex.learn_slot = s; ex.learn_ms = main_ms; ex.learn_was = 0;
}
static int pl_learning(void);
static char *pd_status(char *o);

static char *exp_status(char *o)                           /* USB status: model=<n> exp=<on>,<raw>,<pos %>,<slot>,<button> */
{
    o = put(o, " model="); o = fmt_u(o, (uint32_t)hw_model);
    o = put(o, " exp="); o = fmt_u(o, (uint32_t)exp_here()); *o++ = ',';
    o = fmt_u(o, (uint32_t)(ex.seeded ? ex.raw : 0)); *o++ = ',';
    o = fmt_u(o, (uint32_t)(ex.seeded && ex.pos >= 0.0f ? ex.pos * 100.0f + 0.5f : 0.0f)); *o++ = ',';
    int hs = pd_hw_id(-1);                                 /* (build 124: the pedal's state, A = 1) */
    *o++ = (char)('A' + (hs >= 0 ? (hs - EXP_CC) & 3 : 0)); *o++ = ',';
    o = fmt_u(o, (uint32_t)(ex.seeded && ex.btn));
    /* build 122: ,<tip>,<ring>,<jack: 0 none 1 expression 2 footswitch>,<wiring: 0 - 1 tip 2 ring>,<plug>,<footswitches> */
    *o++ = ','; o = fmt_u(o, (uint32_t)jk.tip); *o++ = ','; o = fmt_u(o, (uint32_t)jk.ring);
    *o++ = ','; o = fmt_u(o, (uint32_t)(tiny ? jk_kind() : 0)); *o++ = ','; o = fmt_u(o, (uint32_t)jk.wire);
    *o++ = ','; o = fmt_u(o, (uint32_t)jk.plug); *o++ = ',';
    o = fmt_u(o, (uint32_t)(jk_kind() == JK_FS ? (jk.sw[0] | jk.sw[1] << 1) : 0));
    *o++ = ',';                                            /* build 123: ,<learning: 1 Add a Pedal, 2 a button> */
    o = fmt_u(o, (uint32_t)pl_learning());
    return pd_status(o);                                   /* build 124: pd=... (pedals.h) */
}
