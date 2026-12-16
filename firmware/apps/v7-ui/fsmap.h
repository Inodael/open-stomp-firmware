/* ---- Stomp mode's Per Preset footswitch (build 117, #57) ------------------------------------------------------------
 * A footswitch whose Stomp job is Per Preset (FS_PP) flips one setting of the loaded preset between two values. The
 * preset says which: entries "[<key>" (1st value) and "]<key>" (2nd) for the left footswitch, "{<key>" / "}<key>" for
 * the right (older firmware ignores them). Mapping it: hold the footswitch, then tap it at each step: Select option (a
 * block page's row, or its On / Off card), Select 1st, Select 2nd (each set with the knob first). Holding it while
 * mapping cancels. Build 118: a block switched on or off while it says Select option (on Home, with its button, the
 * other footswitch, MIDI) is mapped at once: its Off as the 1st value, On the 2nd. A mapping is an edit of the preset: saved with it, like its CC map (ccmap.h).
 * Included by main.c after ccmap.h. */

struct fsment { int16_t t; float a, b; };                  /* t: keys[] index (-1: none); a / b: the 1st / 2nd value */
static struct fsment fsm[2] = {{-1, 0, 0}, {-1, 0, 0}}, fsm_sv[2] = {{-1, 0, 0}, {-1, 0, 0}}, fsm_bk;
static int fsm_step, fsm_side, fsm_t, fsm_mapped_tap;     /* step: 0 none, 1 option, 2 1st, 3 2nd */
static float fsm_a;
static uint32_t fsm_said;
static volatile float *fsm_undo_v;                         /* a press's flip, put back if it turns into a hold */
static float fsm_undo_x;
static const char fsm_pfx[2][2] = {{'[', ']'}, {'{', '}'}};
static char fsm_txt[2][40], fsm_st[2][24];                /* the footswitch bar's text (prefs_apply), for: */
static int16_t fsm_txt_t[2] = {-1, -1};
static float fsm_txt_v[2], fsm_txt_w[2];                  /* (w: its row's value: a view follows a pass later) */

static void fsm_clear(void) { fsm[0].t = fsm[1].t = -1; fsm_step = 0; }
static void fsm_saved(void) { fsm_sv[0] = fsm[0]; fsm_sv[1] = fsm[1]; }
static int fsm_edited(void)
{
    for (int s = 0; s < 2; s++)
        if (fsm[s].t != fsm_sv[s].t || (fsm[s].t >= 0 && (fsm[s].a != fsm_sv[s].a || fsm[s].b != fsm_sv[s].b))) return 1;
    return 0;
}
static int fsm_keyok(int t)                                /* a preset's setting whose stored name fits a prefix */
{
    if (t < 0 || t >= (int)NKEYS) return 0;
    if (!cc_tok(t) && !pick_key(keys[t].v)) return 0;     /* (build 119: the amp's model and the IR too: a load each,
                                                              but a press is meant; not MIDI's. Build 139: the second
                                                              Amp's and Cab's too) */
    int n = 0;
    while (keys[t].key[n]) n++;
    return n <= PRESET_KEY - 2;
}
static int fsm_load_entry(const char *key, float v)       /* a stored "[...", "]...", "{...", "}..." entry; 1 if one */
{
    for (int s = 0; s < 2; s++)
        for (int w = 0; w < 2; w++) {
            if (key[0] != fsm_pfx[s][w]) continue;
            int t = -1;
            for (unsigned k = 0; k < NKEYS; k++) if (keyeq(keys[k].key, key + 1)) t = (int)k;
            if (!fsm_keyok(t)) return 1;                   /* (a setting this firmware doesn't know: dropped) */
            v = key_clamp((unsigned)t, v);
            if (fsm[s].t != t) fsm[s] = (struct fsment){(int16_t)t, v, v};
            if (w) fsm[s].b = v; else fsm[s].a = v;
            return 1;
        }
    return 0;
}
static int fsm_append(struct preset *p, uint32_t *n)      /* the mappings into a preset being saved; 1: no room */
{
    for (int s = 0; s < 2; s++) {
        if (fsm[s].t < 0) continue;
        if (*n + 2 > PRESET_MAX) return 1;
        for (int w = 0; w < 2; w++) {
            char *k = p->e[*n].key;
            int q = 0;
            k[q++] = fsm_pfx[s][w];
            for (const char *c = keys[fsm[s].t].key; *c && q < PRESET_KEY - 1; c++) k[q++] = *c;
            while (q < PRESET_KEY) k[q++] = 0;
            p->e[(*n)++].v = w ? fsm[s].b : fsm[s].a;
        }
    }
    return 0;
}

static const char *const fsm_say[4] = {"", "Select option, then FS", "Select 1st, then FS", "Select 2nd, then FS"};
                                                          /* (build 118: short, for the message bar) */
UI_COLD static void fsm_prompt(void) { if (fsm_step) { ui_message(fsm_say[fsm_step], ""); fsm_said = main_ms; } }
static void fsm_poll(uint32_t ms) { if (fsm_step && ms - fsm_said >= 700u) fsm_prompt(); }   /* (kept up; every pass:
                                                              not UI_COLD) */
/* the model / IR pickers (build 139: the second Amp's and Cab's too) */
static const struct picker *const fsm_pk[4] = {&pk_nam, &pk_ir, &pk_nam2, &pk_ir2};
static const struct picker *fsm_pick_of(volatile float *v)
{
    for (int i = 0; i < 4; i++) if (fsm_pk[i]->sel == v) return fsm_pk[i];
    return 0;
}
/* build 119: a row that is a view of a setting (a Type row: its place in the list; Model / Variant, IR: the slot;
 * the Cab's Length) -> the setting itself, which a mapping stores and flips (the view follows it) */
static volatile float *fsm_under(volatile float *v)
{
    for (int i = 0; i < TV_N; i++) if (v == &tv_ui[i]) return tv_type[i];
    for (int i = 0; i < 4; i++) {
        const struct picker *pk = fsm_pk[i];
        if (v == pk->gsel || v == pk->vsel) return pk->sel;
    }
    if (v == &cab_len_ui) return &cab_len;
    return v;
}
static volatile float *fsm_view(volatile float *u)         /* (the other way: the row that shows it) */
{
    for (int i = 0; i < TV_N; i++) if (u == tv_type[i]) return &tv_ui[i];
    return u == &cab_len ? &cab_len_ui : u;
}
static int fsm_key_of(volatile float *v) { for (unsigned k = 0; k < NKEYS; k++) if (keys[k].v == v) return (int)k; return -1; }
UI_COLD static void fsm_name(int t, char *name, char *val)  /* the setting as a block page shows it */
{
    volatile float *v = keys[t].v;
    const struct picker *pk = fsm_pick_of(v);
    if (pk) {                                              /* (build 119: the slot's name: model and variant) */
        int e = (int)(*v + 0.5f);
        const char *nm = e >= 0 && e < M_COUNT ? pk_entry_name(pk, e) : 0;
        if (!nm || !nm[0]) nm = pk->kind == SLOT_KIND_NAM ? "Amp model" : "Cab IR";
        int q = 0;                                         /* (the footswitch bar fits it to its width) */
        while (nm[q] && q < 39) { name[q] = nm[q]; q++; }
        name[q] = 0;
        val[0] = 0;
        return;
    }
    if (!ui_param_text(fsm_view(v), name, val)) { put(name, keys[t].key); val[0] = 0; }
}
/* a press (fs_action): a step of the mapping, or the flip */
__attribute__((noipa)) UI_COLD static void fsm_press(int side)   /* noipa: tests call it */
{
    char n[48], val[24], m[72];
    fsm_undo_v = 0;
    fsm_mapped_tap = fsm_step && side == fsm_side;
    if (fsm_mapped_tap) {
        volatile float *v;
        if (fsm_step == 1) {
            if (!ui_selected(&v, n)) { ui_message("Select a block's row first", ""); return; }
            int t = fsm_key_of(fsm_under(v));
            if (!fsm_keyok(t)) { ui_message(n, ": not for a footswitch"); return; }
            fsm_t = t;
            fsm_step = 2;
        } else if (fsm_step == 2) {
            fsm_a = *keys[fsm_t].v;
            fsm_step = 3;
        } else {
            float b = *keys[fsm_t].v;
            if (b == fsm_a) { ui_message("Set a 2nd value, then FS", ""); return; }
            fsm[side] = (struct fsment){(int16_t)fsm_t, fsm_a, b};
            fsm_step = 0;
            fsm_name(fsm_t, n, val);
            ui_message("Mapped: ", n);
            return;
        }
        fsm_prompt();
        return;
    }
    if (fsm[side].t < 0) { ui_message("Hold to map", ""); return; }
    volatile float *v = keys[fsm[side].t].v;
    fsm_undo_v = v; fsm_undo_x = *v;
    *v = *v == fsm[side].b ? fsm[side].a : fsm[side].b;
    fsm_name(fsm[side].t, n, val);
    char *o = put(m, n);
    if (val[0]) { *o++ = ' '; put(o, val); }
    ui_message(m, "");
}
/* build 118: keys[k] changed (ctl_feed) while mapping's first step: a block's on / off maps it, Off / On */
static int fsm_skip;                                       /* this pass's changes aren't the player's: overload_relief
                                                              switched a block off, a hold undid its press's flip */
UI_COLD static void fsm_changed(unsigned k)
{
    int b = 0;
    while (b < NINST && inst_on(b) != keys[k].v) b++;
    if (b >= NINST || !fsm_keyok((int)k)) return;
    char n[48], val[24];
    fsm[fsm_side] = (struct fsment){(int16_t)k, 0.0f, 1.0f};
    fsm_step = 0;
    fsm_name((int)k, n, val);
    ui_message("Mapped: ", n);
}
/* a hold (fs_input): the press's flip undone; then mapping starts, or (held on a mapping's step) is cancelled */
__attribute__((noipa)) UI_COLD static void fsm_hold(int side)   /* noipa: tests call it */
{
    if (fsm_undo_v) { *fsm_undo_v = fsm_undo_x; fsm_undo_v = 0; fsm_skip = 1; }
    if (fsm_mapped_tap || (fsm_step && side == fsm_side)) {
        fsm_mapped_tap = 0;
        if (!fsm_step) fsm[fsm_side] = fsm_bk;            /* (the tap before it finished the mapping: not that) */
        fsm_step = 0;
        ui_message("Mapping cancelled", "");
        return;
    }
    fsm_bk = fsm[side];
    fsm_side = side;
    fsm_step = 1;
    fsm_prompt();
}
/* the footswitch bar's text for a Per Preset side (prefs_apply, every pass: not UI_COLD; the names looked up only when
 * the mapping or its value changed): name, state; 0 when the side isn't Per Preset */
static const char *fsm_bar(int side, int pp, const char **st)
{
    static const char *const step[4] = {"", "Select option", "Select 1st", "Select 2nd"};
    *st = "";
    if (!pp) return 0;
    if (fsm_step && fsm_side == side) return step[fsm_step];
    if (fsm[side].t < 0) return "Hold to map";
    float v = *keys[fsm[side].t].v;
    float w = *fsm_view(keys[fsm[side].t].v);
    if (fsm_txt_t[side] != fsm[side].t || fsm_txt_v[side] != v || fsm_txt_w[side] != w) {
        fsm_name(fsm[side].t, fsm_txt[side], fsm_st[side]);
        fsm_txt_t[side] = fsm[side].t; fsm_txt_v[side] = v; fsm_txt_w[side] = w;
    }
    *st = fsm_st[side];
    return fsm_txt[side];
}
__attribute__((noipa)) static uint32_t fsm_sum(void)       /* (noipa: tests; the status line's fsm=: the Manager reads fsmap when it
                                                              changes) */
{
    uint32_t h = 2166136261u;
    for (int s = 0; s < 2; s++) {
        uint32_t w[3] = {(uint32_t)(int32_t)fsm[s].t, 0, 0};
        if (fsm[s].t >= 0) { __builtin_memcpy(&w[1], &fsm[s].a, 4); __builtin_memcpy(&w[2], &fsm[s].b, 4); }
        for (int i = 0; i < 3; i++) h = (h ^ w[i]) * 16777619u;
    }
    return h & 0xFFFFFFu;
}
/* USB (build 120): fsmap -> "fsmap l=<key>,<1st>,<2nd> r=-" (- : none) | fsmap set l|r <key> <1st> <2nd> | fsmap clear
 * l|r: the loaded preset's Per Preset footswitches (an edit of it, as on the pedal) */
static char *fsm_usb(char *o, const char *a)
{
    char tk[5][20];
    int nt = 0;
    for (const char *q = a; *q && nt < 5;) {
        while (*q == ' ') q++;
        if (!*q) break;
        int l = 0;
        while (*q && *q != ' ') { if (l < 19) tk[nt][l++] = *q; q++; }
        tk[nt++][l] = 0;
    }
    int s = nt > 1 ? (keyeq(tk[1], "l") ? 0 : keyeq(tk[1], "r") ? 1 : -1) : -1;
    float x = 0, y = 0;
    if (!nt) {
        o = put(o, "fsmap");
        for (int i = 0; i < 2; i++) {
            o = put(o, i ? " r=" : " l=");
            if (fsm[i].t < 0) { *o++ = '-'; continue; }
            o = put(o, keys[fsm[i].t].key); *o++ = ',';
            o = fmt_val(o, fsm[i].a); *o++ = ','; o = fmt_val(o, fsm[i].b);
        }
    } else if (keyeq(tk[0], "set") && s >= 0 && nt == 5 && parse_float(tk[3], &x) && parse_float(tk[4], &y)) {
        int t = -1;
        for (unsigned k = 0; k < NKEYS; k++) if (keyeq(keys[k].key, tk[2])) t = (int)k;
        if (!fsm_keyok(t)) o = put(o, "err fsmap: not a setting a footswitch can flip");
        else if (preset_cur < 0) o = put(o, "err fsmap: no preset loaded");
        else {
            fsm[s] = (struct fsment){(int16_t)t, key_clamp((unsigned)t, x), key_clamp((unsigned)t, y)};
            if (fsm_side == s) fsm_step = 0;
            o = put(o, "ok fsmap set");
        }
    } else if (keyeq(tk[0], "clear") && s >= 0) {
        fsm[s].t = -1;
        if (fsm_side == s) fsm_step = 0;
        o = put(o, "ok fsmap clear");
    } else o = put(o, "? fsmap | fsmap set l|r <key> <1st> <2nd> | fsmap clear l|r");
    return o;
}
static int fsm_lit(int side) { return fsm[side].t >= 0 && *keys[fsm[side].t].v == fsm[side].b; }   /* on the 2nd */
