/* ---- build 124 (#66): pedals -----------------------------------------------------------------------------------------
 * Up to PD_N of them (main.c: s_pd / s_pn / s_pb / s_pa): the pedal's own (the full Dual Stomp's built-in pedal, the
 * Tiny Stomp's Exp / Ctrl jack), MIDI pedals (anything that sends a CC: Bluetooth, USB, a MIDI interface), footswitches
 * (buttons only: the jack's, MIDI ones). A pedal has 1..4 states, each with its controls (CC-map id PD_CC(d, s): the
 * global map's, a preset's own replacing them as they do a CC's). A button (two a pedal) steps through the states (Next
 * State), switches its own controls between their Off and On values (Toggle Controls, id PD_TG(d, b)), or runs a
 * footswitch job. A state that moves the Wah's position turns the Wah on, the others turn it off (and the Wah switched
 * elsewhere, by a preset or MIDI, picks that state), as the full Dual Stomp's pedal did with its slots; that pedal comes
 * set up so: always there, two states (Volume Pedal, Wah Position: the slots A / B were ids 128 / 129, its states 1 / 2
 * now), its button on Next State.
 * Add a Pedal (Settings > Expression Pedal, the Preset page) listens to everything: a CC moving through values or the
 * jack's pedal moved: a pedal; a CC at 0 / 127 only (half a second), a note, a program change, a jack switch: a
 * footswitch. Add a Footswitch (a pedal's page) listens the same way for one footswitch (a "button" here).
 * Build 125: a pedal added from the screen is then calibrated (Calibrate: the lowest and highest readings while it is
 * rocked: the built-in / jack pedal's exp_lo / exp_hi, a MIDI pedal's pe) and asked for its footswitch (g_pfs).
 * Add Control: select a control anywhere (a block's row or its On / Off, a Settings row) and press it: mapped (0..100 %),
 * back on its row. Included by main.c after settings.h; pd_midi from midi_in, pd_poll from the main loop. */

enum { PD_NONE, PD_HW, PD_FS, PD_MIDI };
static int pd_src(int d) { return (int)(s_pd[d] + 0.5f); }
static int pd_kind(int d) { int s = pd_src(d); return s >= PD_MIDI ? PD_MIDI : s < 0 ? PD_NONE : s; }
static int pd_cc(int d) { return (pd_src(d) - PD_MIDI) & 127; }
static int pd_ch(int d) { return (pd_src(d) - PD_MIDI) >> 7; }
static int pd_moves(int d) { int k = pd_kind(d); return k == PD_HW || k == PD_MIDI; }   /* (a position: states) */
static int pd_n(int d)                                     /* its states */
{
    if (!pd_moves(d)) return 1;
    int n = (int)(s_pn[d] + 0.5f);
    return n < 1 ? 1 : n > 4 ? 4 : n;
}
static int pd_bc(int d, int b) { return (int)(s_pb[d][b] + 0.5f); }   /* a button's code: 0 none */
static int pd_act(int d, int b) { int a = (int)(s_pa[d][b] + 0.5f); return a < 0 ? 0 : a > PA_FSMODE ? PA_FSMODE : a; }
static int pd_jackfs(int d)                                /* a footswitch on the jack */
{
    return pd_kind(d) == PD_FS && (pd_bc(d, 0) == 1 || pd_bc(d, 0) == 2 || pd_bc(d, 1) == 1 || pd_bc(d, 1) == 2);
}
static int pd_hw(void) { for (int d = 0; d < PD_N; d++) if (pd_kind(d) == PD_HW) return d; return -1; }
static int pd_builtin(int d) { return hw_model == 1 && pd_kind(d) == PD_HW; }   /* (the full Dual Stomp's: not removed) */

static struct { float pos, sent; int st, raw; uint8_t tg[2], dn[2]; uint32_t pre_ms; } pdr[PD_N] SDRAM_CC;   /* (raw: a MIDI
                                                              pedal's last CC value, -1 none) */
static int pd_inited, pd_tv = -1, pd_tw = -1;              /* (pd_init: the targets volume_pedal, wah_pos) */
static void pd_reset(int d)
{
    pdr[d].pos = pdr[d].sent = -1.0f; pdr[d].st = 0; pdr[d].raw = -1;
    pdr[d].tg[0] = pdr[d].tg[1] = pdr[d].dn[0] = pdr[d].dn[1] = 0; pdr[d].pre_ms = preset_ms;
}
static void pd_init(void)
{
    if (pd_inited) return;
    pd_inited = 1;
    for (int d = 0; d < PD_N; d++) pd_reset(d);
    pd_tv = cc_target_named("volume_pedal"); pd_tw = cc_target_named("wah_pos");
}
static float pd_mpos(int d, int v)                         /* build 125: a MIDI pedal's CC value -> 0..1, its ends */
{
    int e = (int)(s_pe[d] + 0.5f), lo = e & 127, hi = e >> 7;
    if (hi - lo < 8) { lo = 0; hi = 127; }
    float t = (float)(v - lo) / (float)(hi - lo);
    return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
}
static int pd_raw(int d)                                   /* its reading: the pedal's own ADC, a MIDI pedal's CC; -1 */
{
    if (pd_kind(d) == PD_HW) return exp_here() && ex.seeded ? (int)(ex.sm + 0.5f) : -1;
    return pd_kind(d) == PD_MIDI ? pdr[d].raw : -1;
}
static float pd_pos(int d)                                 /* 0..1, -1 none yet */
{
    if (pd_kind(d) == PD_HW) return exp_here() && ex.seeded && ex.pos >= 0.0f ? ex.pos : -1.0f;
    return pd_kind(d) == PD_MIDI ? pdr[d].pos : -1.0f;
}

/* ---- names ---- */
static char pd_names[PD_N][24] SDRAM_CC;
UI_COLD static const char *pd_name(int d)                  /* "Built-in Pedal", "MIDI Pedal 2", "Exp / Ctrl Footswitch" */
{
    int k = pd_kind(d), n = 1;
    char *o = pd_names[d];
    if (k == PD_HW) put(o, tiny ? "Exp / Ctrl Pedal" : "Built-in Pedal");
    else if (pd_jackfs(d)) put(o, "Exp / Ctrl Footswitch");
    else if (k == PD_NONE) fmt_u(put(o, "Pedal "), (uint32_t)(d + 1))[0] = 0;
    else {
        for (int e = 0; e < d; e++) n += pd_kind(e) == k && !pd_jackfs(e);
        fmt_u(put(o, k == PD_FS ? "MIDI Footswitch " : "MIDI Pedal "), (uint32_t)n)[0] = 0;
    }
    return pd_names[d];
}
static char *pd_idname(char *o, int id)                    /* "Built-in Pedal, State 2", "MIDI Footswitch 1, Footswitch 1" */
{
    int x = id - EXP_CC;
    if (x < 0 || x >= PD_IDS) { *o = 0; return o; }
    int tg = x >= 4 * PD_N, d = tg ? (x - 4 * PD_N) / 2 : x / 4, s = tg ? (x - 4 * PD_N) % 2 : x % 4;
    o = put(o, pd_name(d));
    if (tg) o = fmt_u(put(o, ", Footswitch "), (uint32_t)(s + 1));
    else if (pd_n(d) > 1 || s) o = fmt_u(put(o, ", State "), (uint32_t)(s + 1));
    *o = 0;
    return o;
}
UI_COLD static char *pd_code_text(char *o, int code)       /* a button: "CC 80, Ch 1", "Tip switch", "Built-in button" */
{
    if (code == 1) return put(o, tiny ? "Tip switch" : "Built-in button");
    if (code == 2) return put(o, "Ring switch");
    int c = code - 3, kind = c >> 12;
    o = fmt_u(put(o, kind == 1 ? "Note " : kind == 2 ? "PC " : "CC "), (uint32_t)(c & 127));
    o = fmt_u(put(o, ", Ch "), (uint32_t)(c >> 7 & 31));
    *o = 0;
    return o;
}
UI_COLD static const char *lab_pact(int a)                 /* a button's Action */
{
    return a == PA_STATE ? "Next State" : a == PA_TOGGLE ? "Toggle Controls" : a == PA_TUNER ? "Tuner"
         : a == PA_FSMODE ? "Footswitch mode" : lab_fs(a - PA_JOB);
}

/* ---- the maps ---- */
static int pd_map_has(int id, int t)                       /* the map in use for id drives target t */
{
    int pre = cc_in_preset(id), n = pre ? ccp_n() : nccg;
    const struct ccent *m = pre ? ccp : ccg;
    for (int i = 0; i < n; i++) if (m[i].cc == id && m[i].t == t && t >= 0) return 1;
    return 0;
}
static int pd_wah_state(int d)                             /* the state that moves the Wah (pedals with states), -1 */
{
    if (pd_n(d) < 2) return -1;
    for (int s = 0; s < pd_n(d); s++) if (pd_map_has(PD_CC(d, s), pd_tw)) return s;
    return -1;
}
static void pd_wah_set(float v)
{
    int k = ctl_key_of(&x_on[DSP_WAH]);
    if (k >= 0) ctl_set(k, v, SRC_PEDAL); else x_on[DSP_WAH] = v;
}
static void pd_set_state(int d, int s, int msg)
{
    pdr[d].st = s; pdr[d].sent = -1.0f;                    /* (its controls jump to the pedal) */
    int w = pd_wah_state(d);
    if (w >= 0 && inst_in(WAH_I)) {
        float v = s == w ? 1.0f : 0.0f;
        if ((x_on[DSP_WAH] > 0.5f) != (v > 0.5f)) pd_wah_set(v);
        if (msg && pd_n(d) == 2) { ui_message(v > 0.5f ? "Wah on" : "Wah off", ""); return; }
    }
    if (msg) { char m[40]; pd_idname(m, PD_CC(d, s)); ui_message(m, ""); }
}
static int pd_hw_id(int s)                                 /* the pedal's own: its state s's id (s < 0: its state now) */
{
    int d = pd_hw();
    if (d < 0) return -1;
    if (s < 0) s = pdr[d].st;
    return s < pd_n(d) ? PD_CC(d, s) : -1;
}

/* ---- buttons ---- */
static void pd_run(int d, int b)
{
    int a = pd_act(d, b);
    char m[40];
    if (a == PA_STATE) {
        if (pd_n(d) > 1) pd_set_state(d, (pdr[d].st + 1) % pd_n(d), 1);
        else ui_message(pd_name(d), ": one state only");
    } else if (a == PA_TOGGLE) {
        pdr[d].tg[b] ^= 1;
        int hit = cc_applyf(PD_TG(d, b), pdr[d].tg[b] ? 1.0f : 0.0f, 0);
        pd_idname(m, PD_TG(d, b));
        ui_message(m, !hit ? ": no controls" : pdr[d].tg[b] ? ": on" : ": off");
    } else if (a == PA_TUNER) tuner_set(!tun_on);
    else if (a == PA_FSMODE) fs_mode_next();
    else fs_do(a - PA_JOB, -1);
}
/* learning (Add a Pedal: PL_ADD; Add a Footswitch: PL_BTN, for pedal pl_dev) */
enum { PL_OFF, PL_ADD, PL_BTN };
static int pl_mode, pl_dev, pl_pre, pl_ui, pl_cc = -1, pl_ch, pl_mid, pl_told;
static const struct ui_param *pl_rows;                     /* (the page listening: leaving it stops it) */
static uint32_t pl_ms, pl_last;
static float pl_ref = -2.0f;
static void pl_button(int code);
static int pd_press(int code)                              /* a button pressed: 1 if it is one (or learning took it) */
{
    pd_init();
    if (pl_mode) { pl_button(code); return 1; }
    for (int d = 0; d < PD_N; d++)
        for (int b = 0; b < 2; b++) if (pd_kind(d) && pd_bc(d, b) == code) { pd_run(d, b); return 1; }
    return 0;
}
static int pd_hw_press(int code) { return pd_press(code); }

/* ---- the rows: control rows and Add Control rows, in a pool for Settings (0) and one for the Preset page (1) ---- */
#define XR_MAX 48
#define EXP_CTL 8                                          /* (rows one id lists at most) */
static char xr_names[2][XR_MAX][28] SDRAM_CC;
static volatile float xr_scope[2][XR_MAX] SDRAM_CC, xa_scope[2][XR_MAX] SDRAM_CC;   /* (the rows' v: which one) */
static uint8_t xr_idx[2][XR_MAX] SDRAM_CC, xa_id[2][XR_MAX] SDRAM_CC, xa_dev[2][XR_MAX] SDRAM_CC;
static int xr_n[2], xa_n[2];
static volatile float pd_scope[PD_N] SDRAM_CC, pd_addv[2] SDRAM_CC, pb_scope[2] SDRAM_CC;
static int pd_cur = -1;                                    /* the pedal whose page is built */
static int pd_row_add0, pd_row_act[2];                     /* (rows learning lands on: its page) */
static int pp_add0[PD_N];                                  /* (each pedal's first Add Control row: the Preset page) */
UI_COLD static int xr_pool(volatile float *v, volatile float *p1) { return v >= p1 && v < p1 + XR_MAX; }
UI_COLD static const char *act_xr_ctl(int run)             /* a control: "Delay mix", "0-100 %"; a press: the editor */
{
    static char t[20];
    int pre = xr_pool(ui_label_p->v, xr_scope[1]), r = (int)(ui_label_p->v - xr_scope[pre]);
    if (r < 0 || r >= xr_n[pre] || xr_idx[pre][r] >= (pre ? nccp : nccg)) return "";
    if (run) { cced_open(pre, xr_idx[pre][r]); ui_settings_go_rows(g_cced); return 0; }
    const struct ccent *e = cc_entry(pre, xr_idx[pre][r]);
    char *o = fmt_u(t, e->lo);
    if (e->cc >= PD_TG(0, 0)) o = fmt_u(put(o, " / "), e->hi);   /* (a button's: off / on) */
    else if (e->lo != e->hi) o = fmt_u(put(o, "-"), e->hi);
    put(o, " %");
    return t;
}
static int xk_id = -1, xk_pre, xk_dev;                     /* Add Control waiting for a control: which id, map, pedal */
static uint32_t xk_ms, xk_said;
static int xk_home;                                        /* build 128: go Home (pd_poll: not from inside the row's
                                                              action), the prompt in Home's bar while it waits */
#define XK_SAY "Select a control and press it"
static int xk_cancel(void)                                 /* (HOME on Home: buttons.h) */
{
    if (xk_id < 0) return 0;
    xk_id = -1; xk_home = 0;
    ui_message("Add Control: off", "");
    return 1;
}
UI_COLD static const char *act_xr_add(int run)
{
    int pre = xr_pool(ui_label_p->v, xa_scope[1]), k = (int)(ui_label_p->v - xa_scope[pre]);
    if (k < 0 || k >= xa_n[pre]) return "";
    int id = EXP_CC + xa_id[pre][k], armed = xk_id == id && xk_pre == pre;
    if (!run) return armed ? "Select, press" : "";
    if (armed) { xk_id = -1; return "Add Control: off"; }
    if (pre && preset_cur < 0) return "No preset loaded";
    xk_id = id; xk_pre = pre; xk_dev = xa_dev[pre][k]; xk_ms = main_ms; xk_home = 1;
    return XK_SAY;
}
/* id's controls in map pre (at most EXP_CTL), each named pfx + its name, then the row add (Add Control); the new
 * row count (help: the rows' help lines, or 0) */
UI_COLD static int xr_rows(struct ui_param *rows, const char **help, int n, int pre, int id, int d, const char *pfx,
                           const char *add)
{
    for (int i = 0, c = 0, m = pre ? nccp : nccg; i < m && c < EXP_CTL && xr_n[pre] < XR_MAX; i++) {
        const struct ccent *e = cc_entry(pre, i);
        if (e->cc != id) continue;
        int k = xr_n[pre]++;
        char *o = put(xr_names[pre][k], pfx);
        cc_pretty(o, e->t, 27 - (int)(o - xr_names[pre][k]));
        xr_idx[pre][k] = (uint8_t)i;
        if (help) help[n] = id >= PD_TG(0, 0) ? "Its value off / on. Press to edit or remove it."
                                             : "Its value at the heel / toe. Press to edit or remove it.";
        rows[n++] = (struct ui_param){xr_names[pre][k], &xr_scope[pre][k], 0, 0, 0, UI_ACTION, 0, act_xr_ctl};
        c++;
    }
    if (xa_n[pre] < XR_MAX) {
        int k = xa_n[pre]++;
        xa_id[pre][k] = (uint8_t)(id - EXP_CC); xa_dev[pre][k] = (uint8_t)d;
        if (help) help[n] = "Press, then go to any control (a block's row or its On / Off, a setting) and press it.";
        rows[n++] = (struct ui_param){add, &xa_scope[pre][k], 0, 0, 0, UI_ACTION, 0, act_xr_add};
    }
    return n;
}
static const char *const st_head[4] = {"State 1", "State 2", "State 3", "State 4"};
static const char *const st_pfx[4] = {"State 1: ", "State 2: ", "State 3: ", "State 4: "};
static const char *const st_add[4] = {"State 1: Add Control", "State 2: Add Control", "State 3: Add Control",
                                      "State 4: Add Control"};
static const char *const bt_pfx[2] = {"Footswitch 1: ", "Footswitch 2: "};
static const char *const bt_add[2] = {"Footswitch 1: Add Control", "Footswitch 2: Add Control"};

UI_COLD static const char *pd_value(int d)                 /* "State 2, 57 %", "57 %", "Waiting", "2 footswitches" */
{
    static char t[2][24];
    static unsigned k;
    char *b = t[k++ & 1], *o = b;
    if (!pd_moves(d)) {
        int nb = (pd_bc(d, 0) > 0) + (pd_bc(d, 1) > 0);
        put(fmt_u(o, (uint32_t)nb), nb == 1 ? " footswitch" : " footswitches");
        return b;
    }
    if (pd_n(d) > 1) o = put(fmt_u(put(o, "State "), (uint32_t)(pdr[d].st + 1)), ", ");
    float p = pd_pos(d);
    if (p < 0.0f) put(o, pd_kind(d) == PD_HW ? "Not in use" : "Waiting");
    else put(fmt_u(o, (uint32_t)(p * 100.0f + 0.5f)), " %");
    return b;
}
static int pd_scope_of(volatile float *v) { int d = (int)(v - pd_scope); return d >= 0 && d < PD_N ? d : -1; }
UI_COLD static const char *act_pd_pos(int run)             /* Position: "State 2, 57 %" */
{
    int d = pd_scope_of(ui_label_p->v);
    if (run) return 0;
    return d < 0 ? "" : pd_value(d);
}
__attribute__((noipa, used)) static void pd_rebuild(void);
static void pd_page_build(void);
static void pd_open(int d) { pd_cur = d; pd_page_build(); }
UI_COLD static const char *act_pd_open(int run)            /* Settings > Expression Pedal: a pedal; a press: its page */
{
    int d = pd_scope_of(ui_label_p->v);
    if (d < 0) return "";
    if (!run) return pd_value(d);
    pd_open(d);
    ui_settings_go(GR_PEDAL);
    return 0;
}
static int exp_row_of[PD_N];
static void pd_show(int d, int row)                        /* Settings, on pedal d's page (at row, -1 its first) */
{
    pd_open(d);
    ui_settings_at(exp_rows, 0, exp_row_of[d]);
    ui_settings_go(GR_PEDAL);
    if (row >= 0) ui_settings_at(pd_rows, 0, row);
}
static void pl_arm(int mode, int dev, int pre, int ui)     /* (also USB: cc learn pedal | pedal_off) */
{
    pl_mode = mode; pl_dev = dev; pl_pre = pre; pl_ui = ui; pl_ms = main_ms; pl_cc = -1; pl_ref = -2.0f; pl_told = 0;
    pl_rows = mode == PL_ADD ? g_pset : pd_rows;
}
static int pl_learning(void) { return pl_mode; }
static int pl_arm_button(int d)                            /* USB "cc learn button <d + 1>": its next footswitch */
{
    if (d < 0 || d >= PD_N || !pd_kind(d) || (pd_bc(d, 0) && pd_bc(d, 1))) return 0;
    pl_arm(PL_BTN, d, 0, 0);
    return 1;
}
UI_COLD static const char *act_pd_add(int run)             /* Add a Pedal: its page, listening */
{
    if (!run) return "";
    int pre = ui_label_p->v == &pd_addv[1];
    pl_arm(PL_ADD, -1, pre, 1);
    ui_settings_go_rows(g_pset);
    return 0;
}
UI_COLD static const char *act_pset(int run)               /* Add a Pedal's page: "Listening", the seconds left */
{
    static char t[12];
    if (run) { pl_arm(PL_ADD, -1, pl_pre, 1); return "Listening again"; }
    if (pl_mode != PL_ADD) return "Off";
    uint32_t left = 60u - (main_ms - pl_ms) / 1000u;
    put(fmt_u(t, left > 60u ? 0u : left), " s");
    return t;
}
UI_COLD static const char *act_pset_cancel(int run)
{
    if (!run) return "";
    pl_mode = PL_OFF;
    ui_settings_up();
    return "Add a Pedal: cancelled";
}
UI_COLD static const char *act_none(int run) { (void)run; return ""; }

/* ---- build 125: Calibrate (g_pcal): rock the pedal, Done keeps the lowest and highest readings as its ends. Opened
 * from its page or the Preset page (Done / Cancel: back there), and by Add a Pedal (then its Footswitch step) ---- */
static int pc_dev = -1, pc_lo = -1, pc_hi = -1, pc_setup, pc_pre;
static void pfs_start(int d, int pre);
static void pd_setup_done(int d, int pre)                  /* Add a Pedal finished: its page, or back on the Preset page */
{
    if (pre) ui_settings_at(pp_rows, 1, pp_add0[d]);
    else { pd_open(d); pd_show(d, pd_row_add0); }
}
static void pc_start(int d, int setup, int pre)
{
    pc_dev = d; pc_lo = pc_hi = -1; pc_setup = setup; pc_pre = pre;
    ui_settings_go_rows(g_pcal);
}
UI_COLD static const char *act_pd_cal(int run)             /* Calibrate (its page, the Preset page) */
{
    int d = pd_scope_of(ui_label_p->v);
    if (d < 0) d = pd_cur;
    if (!run) return d >= 0 && pd_kind(d) == PD_HW && tiny ? "Learnt" : "";
    if (d < 0 || !pd_moves(d)) return 0;
    if (pd_kind(d) == PD_HW && !exp_here()) return "No expression pedal";
    pc_start(d, 0, 0);
    return 0;
}
UI_COLD static const char *act_pc_pos(int run)
{
    static char t[24];
    int d = pc_dev, r = d >= 0 ? pd_raw(d) : -1;
    if (run) return 0;
    if (r < 0) return pd_kind(d) == PD_MIDI ? "Move it" : "Not in use";
    float p = pd_pos(d);
    char *o = t;
    if (p >= 0.0f) o = put(fmt_u(o, (uint32_t)(p * 100.0f + 0.5f)), " %  ");
    put(fmt_u(put(o, "("), (uint32_t)r), ")");
    return t;
}
UI_COLD static const char *act_pc_range(int run)
{
    static char t[24];
    if (run) return 0;
    if (pc_lo < 0) return "Rock it";
    put(fmt_u(put(fmt_u(t, (uint32_t)pc_lo), " - "), (uint32_t)pc_hi), "");
    return t;
}
static int pc_min(int d) { return pd_kind(d) == PD_MIDI ? 8 : tiny ? JK_SPAN : 400; }   /* (as Calibrate before it) */
static void pc_leave(int d, int saved)
{
    int setup = pc_setup, pre = pc_pre;
    pc_dev = -1;
    if (setup) pfs_start(d, pre);
    else ui_settings_up();
    if (saved) ui_message(pd_name(d), " calibrated");
}
UI_COLD static const char *act_pc_done(int run)
{
    int d = pc_dev;
    if (!run || d < 0) return "";
    if (pc_lo < 0 || pc_hi - pc_lo < pc_min(d)) return "Too little travel: rock it fully back and forward";
    if (pd_kind(d) == PD_MIDI) s_pe[d] = (float)(pc_lo + 128 * pc_hi);
    else {
        int rev = !tiny && s_exp_lo > s_exp_hi;            /* (the built-in pedal turned round: kept so) */
        s_exp_lo = (float)(rev ? pc_hi : pc_lo); s_exp_hi = (float)(rev ? pc_lo : pc_hi);
        if (tiny) s_exp_cal = (float)jk.wire;
    }
    pdr[d].sent = -1.0f;
    pc_leave(d, 1);
    return 0;
}
UI_COLD static const char *act_pc_cancel(int run)
{
    if (!run || pc_dev < 0) return "";
    pc_leave(pc_dev, 0);
    return 0;
}
static void pc_see(int r)                                  /* a reading: the ends reached widen */
{
    if (r < 0) return;
    if (pc_lo < 0) pc_lo = pc_hi = r;
    if (r < pc_lo) pc_lo = r;
    if (r > pc_hi) pc_hi = r;
}
static void pc_poll(void)                                  /* every pass: the ends reached; left the page: off */
{
    int d = pc_dev;
    if (d < 0) return;
    if (!pd_kind(d) || ui_settings_rows() != g_pcal) { pc_dev = -1; return; }
    pc_see(pd_raw(d));
}
UI_COLD static const char *act_pd_calreset(int run)        /* Reset the Calibration (a MIDI pedal: 0 .. 127) */
{
    if (!run || pd_cur < 0) return "";
    s_pe[pd_cur] = PE_DEF;
    return "Calibration: 0 - 127";
}

/* ---- build 125: Add a Pedal's last step: the pedal's footswitch (g_pfs): listening for it, or not ---- */
static int pfs_dev = -1, pfs_pre;
static void pfs_start(int d, int pre)
{
    pfs_dev = d; pfs_pre = pre;
    ui_settings_go_rows(g_pfs);
}
UI_COLD static const char *act_pfs_add(int run)            /* Add Its Footswitch: listening */
{
    int d = pfs_dev, on = pl_mode == PL_BTN && pl_dev == d;
    if (!run) return on ? "Press it now" : "";
    if (d < 0) return 0;
    if (on) { pl_mode = PL_OFF; return "Stopped listening"; }
    pl_arm(PL_BTN, d, pfs_pre, 1);
    pl_rows = g_pfs;
    return "Press the footswitch";
}
UI_COLD static const char *act_pfs_skip(int run)           /* No Footswitch: on to its page */
{
    if (!run || pfs_dev < 0) return "";
    int d = pfs_dev;
    pfs_dev = -1;
    if (pl_mode == PL_BTN) pl_mode = PL_OFF;
    pd_setup_done(d, pfs_pre);
    return 0;
}

/* ---- Settings > Expression Pedal: the pedals, Add a Pedal ---- */
UI_COLD static void pd_exp_build(void)
{
    int n = 0, any = 0;
    exp_help[n] = 0; exp_rows[n++] = (struct ui_param)HEAD("Pedals");
    for (int d = 0; d < PD_N; d++) {
        if (!pd_kind(d)) continue;
        any = 1; exp_row_of[d] = n;
        exp_help[n] = pd_moves(d) ? "Its page: what it moves, its states, its footswitches." : "Its page: what it does.";
        exp_rows[n++] = (struct ui_param){pd_name(d), &pd_scope[d], 0, 0, 0, UI_ACTION, 0, act_pd_open};
    }
    if (!any) {
        exp_help[n] = tiny ? "Add one: an expression pedal or a footswitch, on MIDI or the Exp / Ctrl jack."
                           : "Add one: an expression pedal or a footswitch that sends MIDI.";
        exp_rows[n++] = (struct ui_param){"No pedals configured", 0, 0, 0, 0, UI_ACTION, UI_RO, act_none};
    }
    exp_help[n] = "Then move the pedal or press the footswitch.";
    exp_rows[n++] = (struct ui_param){"Add a Pedal", &pd_addv[0], 0, 0, 0, UI_ACTION, 0, act_pd_add};
    groups[GR_EXP].n = (uint8_t)n;
}

/* ---- a pedal's page ---- */
static int pd_rm_armed;
static uint32_t pd_rm_ms;
UI_COLD static void pd_forget(int d)                       /* pedal d and its global controls go */
{
    for (int i = 0; i < 4; i++) cc_del(0, PD_CC(d, i), -2);
    for (int b = 0; b < 2; b++) cc_del(0, PD_TG(d, b), -2);
    s_pd[d] = 0; s_pn[d] = 1; s_pb[d][0] = s_pb[d][1] = 0; s_pa[d][0] = s_pa[d][1] = PA_TOGGLE;
    pd_reset(d);
    if (xk_dev == d) xk_id = -1;
    if (pl_mode == PL_BTN && pl_dev == d) pl_mode = PL_OFF;
}
UI_COLD static const char *act_pd_rm(int run)              /* Remove Pedal: a press arms it, a second removes it */
{
    static char t[40];
    int d = pd_cur;
    if (pd_rm_armed && main_ms - pd_rm_ms > 3000u) pd_rm_armed = 0;
    if (!run) return pd_rm_armed ? "Press again" : "";
    if (d < 0 || !pd_kind(d)) return 0;
    if (!pd_rm_armed) { pd_rm_armed = 1; pd_rm_ms = main_ms; return "Press again to remove it"; }
    pd_rm_armed = 0;
    put(put(t, pd_name(d)), " removed");
    pd_forget(d);
    pd_cur = -1;
    ui_settings_up();
    pd_rebuild();
    return t;
}
UI_COLD static const char *act_pd_msg(int run)             /* a MIDI pedal's CC: "CC 11, Ch 1" */
{
    static char t[20];
    if (run || pd_cur < 0) return run ? 0 : "";
    fmt_u(put(fmt_u(put(t, "CC "), (uint32_t)pd_cc(pd_cur)), ", Ch "), (uint32_t)pd_ch(pd_cur))[0] = 0;
    return t;
}
UI_COLD static const char *act_pd_brm(int run)             /* Remove Button b */
{
    int b = (int)(ui_label_p->v - pb_scope), d = pd_cur;
    if (!run || b < 0 || b > 1 || d < 0) return "";
    s_pb[d][b] = 0; s_pa[d][b] = pd_moves(d) ? PA_STATE : PA_TOGGLE;
    cc_del(0, PD_TG(d, b), -2);
    pdr[d].tg[b] = 0;
    pd_rebuild();
    return b ? "Footswitch 2 removed" : "Footswitch 1 removed";
}
UI_COLD static const char *act_pd_bset(int run)            /* Set Up a Button: listening for one */
{
    int d = pd_cur, on = pl_mode == PL_BTN && pl_dev == d;
    if (!run) return on ? "Press it now" : "";
    if (on) { pl_mode = PL_OFF; return "Add a Footswitch: off"; }
    if (d < 0) return 0;
    pl_arm(PL_BTN, d, 0, 1);
    return "Press the footswitch";
}
static char pb_heads[2][32] SDRAM_CC;
UI_COLD static void pd_page_build(void)
{
    static const struct ui_param hw_dual[] = {
        {"Built-in Pedal", &s_exp_en, 0, 2, 1, UI_LIST, 0, lab_exp_en},
        {"Calibrate", 0, 0, 0, 0, UI_ACTION, 0, act_pd_cal},
        {"Reset the Calibration", 0, 0, 0, 0, UI_ACTION, 0, act_exp_calreset},
    }, hw_tiny[] = {
        {"Exp / Ctrl Jack", &s_exp_en, 0, 3, 1, UI_LIST, 0, lab_exp_jack},
        {"Wiring", &s_exp_wire, 0, 2, 1, UI_LIST, 0, lab_exp_wire},
        {"Calibrate", 0, 0, 0, 0, UI_ACTION, 0, act_pd_cal},
        {"Reset the Calibration", 0, 0, 0, 0, UI_ACTION, 0, act_exp_calreset},
    };
    static const char *const h_dual[] = {
        "Auto: on with the pedal there. Off: the pedal does nothing.", "Rock it fully back and forward, then Done.",
        "Back to the pedal's ends as it came.",
    }, *const h_tiny[] = {
        "What is plugged in. Auto: found from the readings.",
        "Which contact moves: Tip (Roland, Boss, M-Audio), Ring (Yamaha, Korg).",
        "It learns its ends as you move it; or rock it fully back and forward, then Done.", "Learn the ends again.",
    };
    int d = pd_cur, n = 0;
    xr_n[0] = xa_n[0] = 0;
    pd_row_add0 = pd_row_act[0] = pd_row_act[1] = -1;
    if (d < 0 || !pd_kind(d)) { groups[GR_PEDAL].n = 0; return; }
    int k = pd_kind(d), mv = pd_moves(d);
    groups[GR_PEDAL].name = pd_name(d);
    pd_help[n] = 0; pd_rows[n++] = (struct ui_param)HEAD(mv ? "Pedal" : "Footswitch");
    if (mv) {
        pd_help[n] = "Where it is now.";
        pd_rows[n++] = (struct ui_param){"Position", &pd_scope[d], 0, 0, 0, UI_ACTION, 0, k == PD_HW ? act_exp_pos : act_pd_pos};
    }
    if (k == PD_HW || pd_jackfs(d)) {                      /* (the pedal's own: its settings) */
        const struct ui_param *h = tiny ? hw_tiny : hw_dual;
        int hn = !mv ? 1 : tiny ? 4 : 3;
        for (int i = 0; i < hn; i++) { pd_help[n] = tiny ? h_tiny[i] : h_dual[i]; pd_rows[n++] = h[i]; }
    }
    if (k == PD_MIDI) {
        pd_help[n] = "The CC it sends.";
        pd_rows[n++] = (struct ui_param){"MIDI", 0, 0, 0, 0, UI_ACTION, UI_RO, act_pd_msg};
        pd_help[n] = "Rock it fully back and forward, then Done: the CC values it reaches.";
        pd_rows[n++] = (struct ui_param){"Calibrate", 0, 0, 0, 0, UI_ACTION, 0, act_pd_cal};
        pd_help[n] = "Back to 0 - 127.";
        pd_rows[n++] = (struct ui_param){"Reset the Calibration", 0, 0, 0, 0, UI_ACTION, 0, act_pd_calreset};
    }
    if (mv) {
        pd_help[n] = "Each state moves its own controls. A footswitch set to Next State steps through them.";
        pd_rows[n++] = (struct ui_param){"States", &s_pn[d], 1, 4, 1, UI_LIST, 0, lab_num};
    }
    if (!pd_builtin(d)) {
        pd_help[n] = "Press twice. Its controls go too.";
        pd_rows[n++] = (struct ui_param)ACT(mv ? "Remove Pedal" : "Remove Footswitch", act_pd_rm);
    }
    for (int s = 0; mv && s < pd_n(d); s++) {
        pd_help[n] = 0; pd_rows[n++] = (struct ui_param)HEAD(pd_n(d) > 1 ? st_head[s] : "Controls");
        n = xr_rows(pd_rows, pd_help, n, 0, PD_CC(d, s), d, "", "Add Control");
        if (pd_row_add0 < 0) pd_row_add0 = n - 1;
    }
    if (!pd_bc(d, 0) || !pd_bc(d, 1)) {
        pd_help[n] = 0; pd_rows[n++] = (struct ui_param)HEAD("Footswitches");
        pd_help[n] = "Press, then press the footswitch: the pedal's toe switch, a MIDI one, the jack's.";
        pd_rows[n++] = (struct ui_param)ACT("Add a Footswitch", act_pd_bset);
    }
    for (int b = 0; b < 2; b++) {
        int c = pd_bc(d, b);
        if (!c) continue;
        pd_code_text(put(pb_heads[b], b ? "Footswitch 2: " : "Footswitch 1: "), c);
        pd_help[n] = 0; pd_rows[n++] = (struct ui_param)HEAD(pb_heads[b]);
        pd_row_act[b] = n;
        pd_help[n] = "Next State, Toggle Controls (its own, below), or a footswitch's job.";
        pd_rows[n++] = (struct ui_param){"Action", &s_pa[d][b], 0, PA_FSMODE, 1, UI_LIST, 0, lab_pact};
        if (pd_act(d, b) == PA_TOGGLE) n = xr_rows(pd_rows, pd_help, n, 0, PD_TG(d, b), d, "", "Add Control");
        pd_help[n] = "Its controls go too.";
        pd_rows[n++] = (struct ui_param){b ? "Remove Footswitch 2" : "Remove Footswitch 1", &pb_scope[b], 0, 0, 0, UI_ACTION, 0, act_pd_brm};
    }
    groups[GR_PEDAL].n = (uint8_t)n;
}

/* ---- the Preset page: each pedal's (this preset's controls), Add a Pedal (settings.h pp_rows_build) ---- */
UI_COLD static int pd_pp_rows(struct ui_param *rows, int n, int own)   /* own: the preset's controls too */
{
    int any = 0;
    xr_n[1] = xa_n[1] = 0;
    for (int d = 0; d < PD_N; d++) {
        if (!pd_kind(d)) continue;
        any = 1; pp_add0[d] = -1;
        rows[n++] = (struct ui_param)HEAD(pd_name(d));
        int top = n;                                       /* (a new pedal lands here without controls) */
        if (pd_moves(d)) {
            rows[n++] = (struct ui_param){"Position", &pd_scope[d], 0, 0, 0, UI_ACTION, 0, act_pd_pos};
            rows[n++] = (struct ui_param){"Calibrate", &pd_scope[d], 0, 0, 0, UI_ACTION, 0, act_pd_cal};   /* (build 125) */
        }
        if (!own) { pp_add0[d] = top; continue; }
        int ns = pd_n(d);
        for (int s = 0; pd_moves(d) && s < ns; s++) {
            n = xr_rows(rows, 0, n, 1, PD_CC(d, s), d, ns > 1 ? st_pfx[s] : "", ns > 1 ? st_add[s] : "Add Control");
            if (pp_add0[d] < 0) pp_add0[d] = n - 1;
        }
        for (int b = 0; b < 2; b++)
            if (pd_bc(d, b) && pd_act(d, b) == PA_TOGGLE) {
                n = xr_rows(rows, 0, n, 1, PD_TG(d, b), d, bt_pfx[b], bt_add[b]);
                if (pp_add0[d] < 0) pp_add0[d] = n - 1;
            }
    }
    rows[n++] = (struct ui_param)HEAD("Pedals");
    if (!any) rows[n++] = (struct ui_param){"No pedals configured", 0, 0, 0, 0, UI_ACTION, UI_RO, act_none};
    rows[n++] = (struct ui_param){"Add a Pedal", &pd_addv[1], 0, 0, 0, UI_ACTION, 0, act_pd_add};
    return n;
}

/* ---- the rows follow (a pedal added / removed, its states, buttons, controls; a preset loaded) ---- */
static uint32_t pd_sig_was;
static uint32_t pd_sig(void)
{
    uint32_t h = 2166136261u ^ (uint32_t)tiny ^ (uint32_t)hw_model << 2 ^ (uint32_t)(preset_cur + 1) << 8 ^ (uint32_t)ccp_n() << 20;
    for (int d = 0; d < PD_N; d++)
        h = (h ^ (uint32_t)(pd_src(d) | pd_n(d) << 12 | pd_act(d, 0) << 16 | pd_act(d, 1) << 24)) * 16777619u
            ^ (uint32_t)(pd_bc(d, 0) | pd_bc(d, 1) << 16);
    for (int pre = 0; pre < 2; pre++)
        for (int i = 0, m = pre ? ccp_n() : nccg; i < m; i++) {
            const struct ccent *e = cc_entry(pre, i);
            h = (h ^ (uint32_t)(e->cc | e->t << 8 | e->lo << 24)) * 16777619u ^ (uint32_t)(e->hi | e->ch << 8 | pre << 16);
        }
    return h;
}
__attribute__((noipa, used)) static void pd_rebuild(void)   /* (tests, tools/guide_screens.py call it) */
{
    pd_init();
    pd_exp_build();
    if (pd_cur >= 0 && !pd_kind(pd_cur)) pd_cur = -1;
    pd_page_build();
    if (pp_built >= 0) pp_rows_build();
    pd_sig_was = pd_sig();
    ui_settings_changed();
}
static int xs_row(const struct ui_param *rows, int n, volatile float *v)   /* the row with value v, -1 none */
{
    for (int r = 0; r < n; r++) if (rows[r].v == v) return r;
    return -1;
}

/* ---- learning: what came in ---- */
static int pd_free(void) { for (int d = 0; d < PD_N; d++) if (!pd_kind(d)) return d; return -1; }
UI_COLD static void pl_finish(int d, int b)                /* pedal d added (b -1 / a footswitch: 0), or its button b */
{
    char m[48];
    int pre = pl_pre, ui = pl_ui, added = pl_mode == PL_ADD;
    pl_mode = PL_OFF; pl_cc = -1;
    if (added) pd_reset(d);
    pd_rebuild();
    char *o = put(m, pd_name(d));
    if (added) put(o, " added"); else put(put(o, b ? ": Footswitch 2" : ": Footswitch 1"), " added");
    if (ui && added && pd_moves(d)) pc_start(d, 1, pre);   /* (build 125: a pedal: Calibrate, then its footswitch) */
    else if (ui && pre) ui_settings_at(pp_rows, 1, pp_add0[d]);   /* (from the Preset page: back there, on the pedal) */
    else if (ui) {
        pd_open(d);
        pd_show(d, b >= 0 ? pd_row_act[b] : pd_row_add0);
    }
    ui_message(m, "");
}
UI_COLD static void pl_pedal(int src)                      /* a pedal came: src as s_pd */
{
    if (pl_mode != PL_ADD) { ui_message("That is a pedal: press the footswitch", ""); pl_cc = -1; return; }
    for (int d = 0; d < PD_N; d++)
        if (pd_src(d) == src) { if (!pl_told) { pl_told = 1; ui_message(pd_name(d), " is set up already"); } pl_cc = -1; return; }
    int d = pd_free();
    if (d < 0) { pl_mode = PL_OFF; ui_message("8 pedals already: remove one", ""); return; }
    s_pd[d] = (float)src; s_pn[d] = 1;
    s_pb[d][0] = s_pb[d][1] = 0; s_pa[d][0] = s_pa[d][1] = PA_STATE;
    pl_finish(d, -1);
}
UI_COLD static void pl_button(int code)                    /* a button came */
{
    for (int d = 0; d < PD_N; d++)
        for (int b = 0; b < 2; b++)
            if (pd_kind(d) && pd_bc(d, b) == code) { if (!pl_told) { pl_told = 1; ui_message("That footswitch is set up already", ""); } return; }
    if (pl_mode == PL_ADD) {
        int d = pd_free();
        if (d < 0) { pl_mode = PL_OFF; ui_message("8 pedals already: remove one", ""); return; }
        s_pd[d] = PD_FS; s_pn[d] = 1;
        s_pb[d][0] = (float)code; s_pb[d][1] = 0; s_pa[d][0] = s_pa[d][1] = PA_TOGGLE;
        pl_finish(d, 0);
        return;
    }
    int d = pl_dev, b = d >= 0 && pd_bc(d, 0) ? 1 : 0;
    if (d < 0 || !pd_kind(d) || pd_bc(d, b)) { pl_mode = PL_OFF; return; }
    s_pb[d][b] = (float)code;
    s_pa[d][b] = pd_moves(d) ? PA_STATE : PA_TOGGLE;       /* (a pedal's: steps through its states, two at least) */
    if (pd_moves(d) && pd_n(d) < 2) s_pn[d] = 2;
    pl_finish(d, b);
}
/* midi_in: 1 if the message was a pedal's or a button's, or learning took it */
static int pd_midi(uint8_t st, uint8_t d1, uint8_t d2)
{
    int k = st & 0xF0, ch = (st & 15) + 1;
    pd_init();
    if (k == 0xB0)
        for (int d = 0; d < PD_N; d++)
            if (pd_kind(d) == PD_MIDI && pd_cc(d) == d1 && pd_ch(d) == ch) {
                pdr[d].raw = d2; pdr[d].pos = pd_mpos(d, d2);
                if (pc_dev == d) pc_see(d2);                   /* (Calibrate: every value, not one a pass) */
                if (pl_mode == PL_ADD && !pl_told) { pl_told = 1; ui_message(pd_name(d), " is set up already"); }
                return 1;
            }
    for (int d = 0; d < PD_N; d++)
        for (int b = 0; b < 2; b++) {
            int c = pd_kind(d) ? pd_bc(d, b) - 3 : -1;
            if (c < 0 || (c >> 7 & 31) != ch || (c & 127) != d1) continue;
            int kind = c >> 12, press = 0;
            if (kind == 0 && k == 0xB0) {
                int on = d2 >= 64;
                press = on && !pdr[d].dn[b];
                pdr[d].dn[b] = (uint8_t)on;
            } else if (kind == 1 && (k == 0x90 || k == 0x80)) press = k == 0x90 && d2;
            else if (kind == 2 && k == 0xC0) press = 1;
            else continue;
            if (press) pd_press(pd_bc(d, b));
            return 1;
        }
    if (!pl_mode) return 0;
    if (k == 0x90 && d2) { pl_button(3 + 4096 + ch * 128 + d1); return 1; }
    if (k == 0xC0) { pl_button(3 + 2 * 4096 + ch * 128 + d1); return 1; }
    if (k == 0xB0) {
        if (d1 != pl_cc || ch != pl_ch) { pl_cc = d1; pl_ch = ch; pl_mid = 0; }
        pl_last = main_ms;
        if (d2 > 4 && d2 < 123 && ++pl_mid >= 3) pl_pedal(PD_MIDI + ch * 128 + d1);   /* (moving through values) */
        return 1;
    }
    return k == 0x80 || k == 0x90;
}

/* ---- Add Control: the press (ui.c's press hook) ---- */
__attribute__((noipa)) static int xk_press(void)           /* (noipa: tests call it) */
{
    if (xk_id < 0) return 0;
    volatile float *v;
    char lab[48], m[48];
    if (!ui_selected(&v, lab)) return 0;                   /* (not a control: Home, a card, an action: as usual) */
    int t = cc_target_of(v);
    if (t < 0 || !cc_tok(t)) { xk_id = -1; ui_message(lab, ": not for a pedal"); return 1; }   /* (Add Control off) */
    int id = xk_id, pre = xk_pre, d = xk_dev;
    xk_id = -1;
    if (pre && preset_cur < 0) { ui_message("No preset loaded", ""); return 1; }
    if (cc_put(pre, id, t, 0, 100)) { ui_message(pre ? "The preset's CC map is full" : "The CC map is full", ""); return 1; }
    int e = -1;
    for (int i = 0, n = pre ? nccp : nccg; i < n; i++) if (cc_entry(pre, i)->cc == id && cc_entry(pre, i)->t == t) e = i;
    if (!pre) ccg_dirty = 1;
    pdr[d].sent = -1.0f;                                   /* (the new control follows the pedal at once) */
    if (!pre) pd_cur = d;
    pd_rebuild();
    int row = -1;
    for (int k = 0; k < xr_n[pre] && row < 0; k++)
        if (xr_idx[pre][k] == e) row = xs_row(pre ? pp_rows : pd_rows, pre ? preset_page[0].n : groups[GR_PEDAL].n, &xr_scope[pre][k]);
    if (pre) ui_settings_at(pp_rows, 1, row);
    else pd_show(d, row);
    put(pd_idname(m, id), ": ");
    ui_message(m, lab);
    return 1;
}

/* ---- the main loop ---- */
static void pd_defaults(void)                              /* the full Dual Stomp: its pedal, set up as the slots were */
{
    if (hw_model != 1 || pd_hw() >= 0) return;
    int d = pd_free();
    if (d < 0) return;
    static const int8_t mig[10] = {PA_STATE, PA_TUNER, PA_JOB + 2 + (int)NBLOCKS, PA_JOB, PA_JOB + 1,
                                   PA_JOB + FS_SCENE_PREV, PA_JOB + FS_SCENE_NEXT, PA_FSMODE, PA_JOB + FS_LOOP_A, -1};
    int b = sidx(&s_exp_btn);                              /* (Pedal Button, before build 124) */
    if (b < 0 || b > 9) b = 0;
    s_pd[d] = PD_HW; s_pn[d] = 2;
    s_pb[d][0] = mig[b] < 0 ? 0.0f : 1.0f; s_pa[d][0] = mig[b] < 0 ? PA_STATE : mig[b];
    s_pb[d][1] = 0; s_pa[d][1] = PA_TOGGLE;
    int has[2] = {0, 0};
    for (int i = 0; i < nccg; i++) for (int s = 0; s < 2; s++) has[s] |= ccg[i].cc == PD_CC(d, s);
    if (!has[0] && pd_tv >= 0) cc_put(0, PD_CC(d, 0), pd_tv, 0, 100);   /* (slot A unmapped: the volume) */
    if (!has[1] && pd_tw >= 0) cc_put(0, PD_CC(d, 1), pd_tw, 0, 100);   /* (B: the Wah) */
    pd_reset(d);
}
static int pd_vol_was;
UI_COLD __attribute__((noipa)) static void pd_poll(void)   /* (tests call it) */
{
    pd_init();
    pd_defaults();
    int wah = inst_in(WAH_I), won = x_on[DSP_WAH] > 0.5f, vol = 0;
    for (int d = 0; d < PD_N; d++) {
        if (!pd_kind(d)) continue;
        if (pdr[d].st >= pd_n(d)) pd_set_state(d, 0, 0);
        if (pdr[d].pre_ms != preset_ms) { pdr[d].pre_ms = preset_ms; pdr[d].sent = -1.0f; }   /* (a preset loaded) */
        int w = wah ? pd_wah_state(d) : -1;                /* the Wah switched (a preset, a scene, MIDI): its state */
        if (w >= 0 && won && pdr[d].st != w) { pdr[d].st = w; pdr[d].sent = -1.0f; }
        else if (w >= 0 && !won && pdr[d].st == w) { pdr[d].st = w ? 0 : 1; pdr[d].sent = -1.0f; }
        float p = pd_pos(d);
        if (p < 0.0f) continue;
        int id = PD_CC(d, pdr[d].st);
        if (p != pdr[d].sent && !preset_settle) { pdr[d].sent = p; cc_applyf(id, p, 0); }
        vol |= pd_map_has(id, pd_tv);
    }
    if (!vol && pd_vol_was) exp_vpos = 1.0f;               /* (no pedal moves the volume now: full) */
    pd_vol_was = vol;
    int pc = (int)(exp_vpos * 100.0f + 0.5f);
    exp_vol = volume_curve[pc < 0 ? 0 : pc > 100 ? 100 : pc];

    if (pl_mode == PL_ADD && pd_hw() < 0 && exp_here() && ex.seeded && ex.pos >= 0.0f) {   /* the jack's pedal moved */
        if (pl_ref < -1.0f) pl_ref = ex.pos;
        else if (ex.pos - pl_ref > 0.25f || pl_ref - ex.pos > 0.25f) pl_pedal(PD_HW);
    }
    if (pl_mode && pl_cc >= 0 && main_ms - pl_last > 500u) {   /* a CC that stopped: 0 / 127 only: a button */
        if (pl_mid) pl_pedal(PD_MIDI + pl_ch * 128 + pl_cc);
        else pl_button(3 + pl_ch * 128 + pl_cc);
        pl_cc = -1;
    }
    if (pl_mode && main_ms - pl_ms > 60000u) { pl_mode = PL_OFF; ui_message("Nothing came: listening off", ""); }
    if (pl_mode && pl_ui && ui_settings_rows() != pl_rows) pl_mode = PL_OFF;   /* (left) */
    pc_poll();
    if (xk_id >= 0 && main_ms - xk_ms > 60000u) { xk_id = -1; ui_message("Add Control: no control pressed", ""); }
    if (xk_id >= 0) {                                      /* build 128: Home, the prompt kept up in its bar */
        if (xk_home) { xk_home = 0; ui_home_button(); xk_said = main_ms - 1000u; }
        if (main_ms - xk_said >= 700u && ui_at_home()) { ui_message(XK_SAY, ""); xk_said = main_ms; }
    }
    if (pd_sig() != pd_sig_was && !ui_settings_editing()) pd_rebuild();
}
static int pd_bar(void)                                    /* the status bar: 0 none, 1 VOL, 2 WAH, 3 EXP, 4 + state */
{
    int d = pd_hw();
    if (d < 0 || !exp_here()) return 0;
    int id = PD_CC(d, pdr[d].st);
    if (pd_map_has(id, pd_tw)) return 2;
    if (pd_map_has(id, pd_tv)) return 1;
    return pd_n(d) > 1 ? 4 + pdr[d].st : 3;
}
static char *pd_status(char *o)                            /* USB status: pd=<state>:<pos %>:<reading>,... (- none) */
{
    o = put(o, " pd=");
    for (int d = 0; d < PD_N; d++) {
        if (d) *o++ = ',';
        o = fmt_u(o, (uint32_t)pdr[d].st); *o++ = ':';
        float p = pd_pos(d);
        if (p < 0.0f) *o++ = '-'; else o = fmt_u(o, (uint32_t)(p * 100.0f + 0.5f));
        int r = pd_raw(d);                                 /* (build 125: :<reading>, - none: the Manager's Calibrate) */
        *o++ = ':';
        if (r < 0) *o++ = '-'; else o = fmt_u(o, (uint32_t)r);
    }
    *o = 0;
    return o;
}
