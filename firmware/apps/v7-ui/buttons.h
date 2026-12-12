/* v56: Settings > Buttons: what HOME, SYS, SAVE, G-EQ and the eight module buttons do, alone or pressed together.
 * Included by main.c (after chord_fire); its tables (bmap[], the rows g_buttons[]) are declared there, with the
 * settings. analysis/buttons.md.
 *
 * Each action has one set of buttons (bmap[a], a bit mask, a setting "btn_<name>"; 0: none). A press of a button that
 * is in no set of two or more does its own action at once. One that is waits FS_CHORD_MS after the last press (or until
 * one is let go) for the rest of a set: the buttons pressed then do that set's action, or, if they make no set, each
 * its own, in the order pressed (as v46 / v51's EQ + Mod and Delay + Reverb).
 *
 * Settings > Buttons: press a row, then the button(s) (all of them down at once, or one after another before the
 * last is let go): they become that action's; the action that had them gets the row's old ones (a swap). Turning the
 * knob cancels; pressing it leaves the action without buttons. Back and Settings always keep theirs. */

struct bstate {
    int listen;                                            /* the action being set (-1: none) */
    uint32_t got, t;                                       /* the buttons pressed since, when it began */
    uint32_t pend, at;                                     /* buttons waiting for the rest of a set, the last press */
    uint8_t ord[BB_N], n;                                  /* their order */
    int order;                                             /* Settings order shown (-1: not yet) */
};
static struct bstate bst SDRAM_BTN;
#define bind_listen bst.listen

static const uint16_t bind_default[BA_N] = {
    BB_HOME, BB_SYS, BB_SAVE, BB_GEQ, 0, BB_MOD(4) | BB_MOD(5), BB_MOD(6) | BB_MOD(7), 0, 0, 0, 0, 0, 0, 0,
    0,                                                     /* (build 92: Mixer, no buttons) */
    BB_MOD(0), BB_MOD(1), BB_MOD(2), BB_MOD(3), BB_MOD(4), BB_MOD(5), BB_MOD(6), BB_MOD(7),
};
__attribute__((noipa)) static void bind_init(void)                                /* (before settings_defaults: these are the defaults) */
{
    for (int a = 0; a < BA_N; a++) bmap[a] = bind_default[a];
    bst.listen = -1; bst.got = bst.t = bst.pend = bst.at = 0; bst.n = 0; bst.order = -1;
}
static uint32_t bmask(int a) { float f = bmap[a]; return f < 0.5f ? 0u : (uint32_t)(f + 0.5f) & BB_ALL; }
static int bcount(uint32_t m) { return __builtin_popcount(m); }
static int bind_on(int a)                                  /* it acts (the pairs' old switches: Settings > Footswitches
                                                              > Looper: Footswitch cycle; Drums > Delay + Reverb) */
{
    if (!bmask(a)) return 0;
    if (a == BA_LOOPER && sidx(&s_loop_via) == 1) return 0;
    if (a == BA_DRUMS && s_dr_via > 0.5f) return 0;
    return 1;
}
static int bind_find(uint32_t m)                           /* the action with exactly these buttons (-1: none) */
{
    for (int a = 0; a < BA_N; a++) if (bmask(a) == m && bind_on(a)) return a;
    return -1;
}
static int bind_within(uint32_t m, int strict)             /* m is (strictly) inside an acting set of 2 or more */
{
    for (int a = 0; a < BA_N; a++) {
        uint32_t x = bmask(a);
        if (bcount(x) >= 2 && (x & m) == m && (!strict || x != m) && bind_on(a)) return 1;
    }
    return 0;
}
static const char *bname(int a) { return g_buttons[a < BA_BLK0 ? a : a + 1].name; }   /* (Block buttons: row 14) */
static const char *btn_name(int b)
{
    static const char *const t[4] = {"Home", "Sys", "Save", "G-EQ"};
    return b < 4 ? t[b] : mod_btn[b - 4].name;
}
static char *bind_text(char *o, uint32_t m)                /* "EQ + Mod", "Gate+Amp+Cab", "4 buttons", "None" */
{
    int n = bcount(m), k = 0;
    if (!n) return put(o, "None");
    if (n > 3) return put(fmt_u(o, (uint32_t)n), " buttons");
    for (int b = 0; b < BB_N; b++)
        if (m >> b & 1u) { if (k++) o = put(o, n == 2 ? " + " : "+"); o = put(o, btn_name(b)); }
    return o;
}

/* ---- doing it ---- */
static void bind_fire(int a)
{
    if (a < 0) return;
    if (tun_on) {                                          /* the tuner: Back (or Tuner) leaves; the rest: nothing */
        if (a == BA_BACK || a == BA_TUNER) tuner_set(0);
        return;
    }
    switch (a) {
    case BA_BACK: ui_input(0, 0, 1); break;
    case BA_SET: ui_sys_button(); break;
    case BA_SAVE: ui_save_button(); break;
    case BA_GEQ: ui_page_button(&geq_block); break;
    case BA_HOME: ui_home_button(); break;
    case BA_LOOPER: chord_fire(1); break;
    case BA_DRUMS: chord_fire(0); break;
    case BA_TUNER: tuner_set(1); break;
    case BA_TAP: ctl_tap(main_ms, SRC_PEDAL); break;
    case BA_PPREV: case BA_PNEXT: ctl_preset_step(a == BA_PNEXT ? 1 : -1, SRC_PEDAL); break;
    case BA_SPREV: case BA_SNEXT: ctl_scene_go(0, a == BA_SNEXT ? 1 : -1, SRC_PEDAL); break;
    case BA_FSMODE: fs_mode_next(); break;
    case BA_MIXER: ui_page_button(&mixer_page); break;     /* build 92 (#19) */
    default:
        if (a >= BA_BLK0 && a < BA_BLK0 + 8) ui_block_button(mod_btn[a - BA_BLK0].block, mod_btn[a - BA_BLK0].name);
        else if (a >= BA_ON0 && a < BA_ON0 + 8) {
            int b = a - BA_ON0;
            ctl_block(b, -1, SRC_PEDAL);
            ui_message(blocks[b].name, *blocks[b].on > 0.5f ? " on" : " off");
        }
    }
}
static void bind_flush(void)                               /* the waiting buttons: each its own action, in order */
{
    uint8_t ord[BB_N];
    int n = bst.n;
    for (int k = 0; k < n; k++) ord[k] = bst.ord[k];
    bst.pend = 0; bst.n = 0;
    for (int k = 0; k < n; k++) bind_fire(bind_find(1u << ord[k]));
}

/* ---- Settings > Buttons: listening ---- */
static void bind_set(int a, uint32_t m)
{
    char t[48];
    uint32_t old = bmask(a);
    if (!m) {
        if (a == BA_BACK || a == BA_SET) { put(put(t, bname(a)), " needs a button"); ui_message(t, ""); return; }
        bmap[a] = 0;
        ui_message(bname(a), ": no buttons");
        return;
    }
    if (m == old) { ui_message(bname(a), ": not changed"); return; }
    int o = -1;
    for (int x = 0; x < BA_N; x++) if (x != a && bmask(x) == m) o = x;
    if (o >= 0 && !old && (o == BA_BACK || o == BA_SET)) {
        put(put(t, bname(o)), " needs them: choose others");
        ui_message(t, "");
        return;
    }
    if (o >= 0) bmap[o] = (float)old;                      /* a swap */
    bmap[a] = (float)m;
    if (a == BA_LOOPER && sidx(&s_loop_via) == 1) s_loop_via = 2;   /* (their old "no pair" switches: the pair again) */
    if (a == BA_DRUMS && s_dr_via > 0.5f) s_dr_via = 0;
    bind_text(put(put(t, bname(a)), ": "), m);
    if (o >= 0) ui_message(t, "  (swapped)");
    else ui_message(t, "");
}
__attribute__((noipa)) static void bind_done(uint32_t m)                          /* 0xFFFF: cancelled */
{
    int a = bst.listen;
    bst.listen = -1;
    if (a < 0) return;
    if (m == 0xFFFFu) ui_message("Buttons: not changed", "");
    else bind_set(a, m);
    ui_settings_changed();
}
__attribute__((noipa)) static const char *bind_row(int a, int run)                /* a row of Settings > Buttons */
{
    static char t[2][24];
    static unsigned k;
    if (run) {
        if (bst.listen == a) { bind_done(0xFFFFu); return 0; }
        bst.listen = a; bst.got = 0; bst.t = main_ms;
        bst.pend = 0; bst.n = 0;
        ui_settings_changed();
        return "Turn: cancel, press: none";
    }
    if (bst.listen == a) return "Press buttons...";
    char *b = t[k++ & 1], *o = bind_text(b, bmask(a));
    if (bmask(a) && !bind_on(a)) put(o, " (off)");
    return b;
}
static const char *act_bind_reset(int run)
{
    if (!run) return "";
    for (int a = 0; a < BA_N; a++) bmap[a] = bind_default[a];
    bst.listen = -1;
    ui_settings_changed();
    return "Buttons: as they came";
}

/* Back and Settings never without buttons (USB / the Manager may set any mask): their defaults, taken from whoever has them */
static void bind_fix(void)
{
    for (int a = BA_BACK; a <= BA_SET; a++) {
        if (bmask(a)) continue;
        for (int x = 0; x < BA_N; x++) if (x != a && bmask(x) == bind_default[a]) bmap[x] = 0;
        bmap[a] = bind_default[a];
    }
}
/* the buttons pressed since the last call (bits as BB_*), which are down now, every main-loop pass */
__attribute__((noipa)) static void btn_input(uint32_t pressed, uint32_t held, uint32_t ms)   /* (noipa: tests call it) */
{
    bind_fix();
    if (bst.listen >= 0) {                                 /* Settings > Buttons: collecting a set */
        bst.got |= pressed;
        if (bst.got) bst.got |= held;
        if (bst.got && !held) bind_done(bst.got);
        else if (!bst.got && ms - bst.t > 15000u) bind_done(0xFFFFu);
        return;
    }
    for (int b = 0; b < BB_N; b++) {
        uint32_t bit = 1u << b;
        if (!(pressed & bit)) continue;
        if (!bind_within(bit, 0)) {                        /* in no set: at once (anything waiting first) */
            bind_flush();
            bind_fire(bind_find(bit));
            continue;
        }
        if ((bst.pend & bit) || !bind_within(bst.pend | bit, 0)) bind_flush();   /* (pressed twice, or no set has both) */
        bst.pend |= bit; bst.ord[bst.n++] = (uint8_t)b; bst.at = ms;
        int a = bcount(bst.pend) >= 2 ? bind_find(bst.pend) : -1;
        if (a >= 0 && !bind_within(bst.pend, 1)) { bst.pend = 0; bst.n = 0; bind_fire(a); }   /* a whole set */
    }
    if (bst.pend && (ms - bst.at >= FS_CHORD_MS || (bst.pend & ~held))) {   /* waited long enough, or one let go */
        int a = bcount(bst.pend) >= 2 ? bind_find(bst.pend) : -1;
        if (a >= 0) { bst.pend = 0; bst.n = 0; bind_fire(a); }
        else bind_flush();
    }
}
/* ---- Settings order (Display): the groups as shown ---- */
__attribute__((noipa)) static void groups_order(void)     /* (every pass: cheap when unchanged; tests call it) */
{
    int o = (sidx(&s_set_order) == 1) | (exp_here() || hw_model == 1) << 1 | (tiny != 0) << 2;   /* (v60: and whether
                                                              Expression pedal shows: v62d: always on the full Dual Stomp,
                                                              or its Off would hide the switch back on; v62: the Tiny) */
    if (o == bst.order) return;
    uint8_t ccn = CC_ROW0, expn = 6;
    for (unsigned g = 0; g < NGROUPS; g++) {
        if (groups[g].p == cc_rows && groups[g].n) ccn = groups[g].n;
        if (groups[g].p == exp_rows && groups[g].n) expn = groups[g].n;   /* (build 89) */
    }
    int first = bst.order < 0, cur = first ? -1 : ui_settings_group(-1);
    const char *nm = cur >= 0 ? groups[cur].name : 0;
    int n = 0;
    for (unsigned g = 0; g < NGROUPS; g++) {
        struct ui_group d = groups_def[o & 1 ? groups_old[g] : g];
        if (d.p == exp_rows && !(o & 2)) continue;           /* v60: only with an expression pedal */
        if ((o & 4) && (d.p == g_buttons || d.p == g_fslights)) continue;   /* v62: the Tiny: no such buttons, no lights */
        if (d.p == g_menuset) continue;                    /* (v62: below, after Footswitches) */
        if (d.p == cc_rows) d.n = ccn;
        if (d.p == exp_rows) d.n = expn;
        groups[n++] = d;
        if (d.p == g_footswitch && (o & 4)) groups[n++] = (struct ui_group)GRP("Menu", g_menuset);   /* v62: the Tiny */
    }
    for (int g = n; g < (int)NGROUPS; g++) groups[g] = (struct ui_group){0, 0, 0, 0};
    ngroups = n;
    bst.order = o;
    if (first) return;                                     /* (main sets them after ui_init) */
    ui_set_settings(groups, ngroups);
    for (int g = 0; g < ngroups; g++) if (nm && groups[g].name == nm) ui_settings_group(g);
}

/* USB: btn | btn learn <name>|off | btn reset (the sets themselves: settings btn_<name>) */
static char *btn_usb(char *o, const char *a)
{
    const char *r;
    if (!*a) {
        o = put(o, "btn learn=");
        o = bst.listen < 0 ? put(o, "-") : put(o, skeys_name(&bmap[bst.listen]) + 4);
        for (int x = 0; x < BA_N; x++) { *o++ = ' '; o = put(o, skeys_name(&bmap[x]) + 4); *o++ = '='; o = fmt_u(o, bmask(x)); }
        return o;
    }
    if (word(a, "reset")) { act_bind_reset(1); return put(o, "ok btn reset"); }
    if ((r = word(a, "learn"))) {
        const char *n = *r ? r + 1 : r;
        if (word(n, "off")) { if (bst.listen >= 0) bind_done(0xFFFFu); return put(o, "ok btn learn off"); }
        for (int x = 0; x < BA_N; x++)
            if (word(n, skeys_name(&bmap[x]) + 4)) {
                bind_row(x, 1);
                o = put(o, "ok btn learn "); return put(o, skeys_name(&bmap[x]) + 4);
            }
        return put(o, "err btn: no such action (btn lists them)");
    }
    return put(o, "? btn | btn learn <name>|off | btn reset");
}

