/* Settings (build 104): the groups as shown, the MIDI switches' masks, Settings' defaults, and the Developer pages
 * (pages of lines: settings_line). Included by main.c, after the MIDI code; all of it runs from flash (UI_COLD). */

/* ---- the groups as shown (every pass: cheap when unchanged; tests call it) ------------------------------------------
 * The Expression Pedal card on every pedal (build 123: MIDI pedals; before, only with a pedal of its own); the Tiny Stomp: no Footswitch Lights (no lights), Knob and Buttons without buttons (its menu instead). */
static int groups_was = -1;
static int pp_built = -1;                                  /* build 122: the Preset page's rows as built (pp_rows_build) */
static void pp_rows_build(void);
UI_COLD __attribute__((noipa)) static void groups_order(void)
{
    int o = 1 | (tiny != 0) << 1;                          /* (build 122: the Tiny Stomp's jack; build 123: every pedal:
                                                              MIDI pedals) */
    if (o == groups_was) return;
    struct ui_group cced = groups[GR_CCED];                /* (build 122: as cced_rows left it) */
    struct ui_group pedal = groups[GR_PEDAL];              /* (build 124: as pd_page_build left it) */
    uint8_t inn = groups[GR_IN].n, expn = groups[GR_EXP].n;
    for (int g = 0; g < NGROUPS; g++) groups[g] = groups_def[g];
    if (groups_was >= 0) { groups[GR_IN].n = inn; groups[GR_EXP].n = expn; groups[GR_CCED] = cced; groups[GR_PEDAL] = pedal; }
    if (!(o & 1)) groups[GR_EXP].icon = 0;                 /* (not a card: not shown) */
    if (o & 2) {
        groups[GR_FS].n = (uint8_t)(groups[GR_FS].n - 2); /* (the last two: Lights) */
        groups[GR_KB].p = g_kb_tiny; groups[GR_KB].n = sizeof g_kb_tiny / sizeof g_kb_tiny[0]; groups[GR_KB].help = h_kb_tiny;
    }
    groups_was = o;
    ui_set_settings(groups, NGROUPS);
}

/* ---- MIDI's switches <-> their stored masks (every pass): a load, USB or a reset sets the masks, the pedal the
 * switches. "midi_out" (before build 104: Send the pedal's changes) still works: off clears every message but the
 * clock, on sets them as they were. ---- */
UI_COLD static int mask_of(volatile float *v, int n) { int m = 0; for (int i = 0; i < n; i++) m |= (v[i] > 0.5f) << i; return m; }
UI_COLD static void mask_to(volatile float *v, int n, int m) { for (int i = 0; i < n; i++) v[i] = (float)(m >> i & 1); }
UI_COLD __attribute__((noipa)) static void midi_masks(void)   /* (tests call it) */
{
    static float mo_was = -1, pm_was = -1, out_was = -1;
    if (s_midi_out != out_was) {
        int m = (int)s_mo_mask & (1 << MO_CLOCK);
        if (s_midi_out > 0.5f) m |= out_was < 0 ? (int)s_mo_mask : 79;
        s_mo_mask = (float)m;
    }
    if (s_mo_mask != mo_was) mask_to(s_mo, 7, (int)s_mo_mask);
    else s_mo_mask = (float)mask_of(s_mo, 7);
    if (s_mport_mask != pm_was) mask_to(s_mport, 3, (int)s_mport_mask);
    else s_mport_mask = (float)mask_of(s_mport, 3);
    midi_mo = (int)s_mo_mask; midi_pm = (int)s_mport_mask;
    s_midi_out = (float)((midi_mo & ~(1 << MO_CLOCK)) != 0);
    mo_was = s_mo_mask; pm_was = s_mport_mask; out_was = s_midi_out;
}
/* MIDI clock out (Send Clock): 24 a beat at the tap tempo (every pass; a pass is far shorter than a tick) */
static void midi_clock_out(uint32_t us)
{
    static uint32_t next;
    if (!(midi_mo >> MO_CLOCK & 1) || !tap_beat) { next = us; return; }
    uint32_t iv = tap_beat * 1000u / 24u;
    if ((int32_t)(us - next) < 0) return;
    next = us - next > 4u * iv ? us + iv : next + iv;
    static const uint8_t p[4] = {0x0F, 0xF8, 0, 0};
    midi_put(p, 3);
}

/* ---- Settings' defaults: the dot by a changed row, "Default" in a list (ui_set_defaults) ---- */
UI_COLD static int set_isdef(volatile float *v, float x)
{
    for (int i = 0; i < 7; i++) if (v == &s_mo[i]) return (x > 0.5f) == (79 >> i & 1);
    for (int i = 0; i < 3; i++) if (v == &s_mport[i]) return (x > 0.5f) == (3 >> i & 1);
    for (unsigned k = 0; k < NSKEYS; k++) if (skeys[k].v == v) return x == set_default[k];
    return -1;
}

/* ---- MIDI > Incoming: the fixed jobs (dimmed where a mapping takes the CC), then the mappings (a press: the CC
 * editor) ---- */
static const struct { const char *cc, *job; uint8_t a, b; } cc_fixed[] = {
    {"PC 0-99", "Presets 1-100", 255, 255}, {"CC 69", "Scene (0-3)", 69, 69}, {"CC 71 / 72", "Previous / next preset", 71, 72},
    {"CC 80-87", "Blocks on/off", 80, 87},
    {"CC 60 / 61", "Looper rec / stop", 60, 61}, {"CC 62 / 63", "Looper undo / clear", 62, 63}, {"CC 64", "Tap tempo", 64, 64},
    {"CC 68", "Tuner", 68, 68}, {"CC 70", "Home view", 70, 70},
};
static const uint8_t cc_fixed_row[] = {1, 2, 3, 5, 7, 8, 9, 10, 11};   /* (their rows: headings between) */
UI_COLD static int cc_fixed_taken(int i)
{
    for (int c = cc_fixed[i].a; c <= cc_fixed[i].b && c < 128; c++) if (cc_mapped(c)) return 1;
    return 0;
}
UI_COLD static const char *act_cc_fixed(int run)
{
    static char t[40];
    if (run) return 0;
    int i = (int)ui_label_p->min;
    if (i == 0 && sidx(&s_pc_off)) return "Presets 1-100 (PC 1-100)";
    if (!cc_fixed_taken(i)) return cc_fixed[i].job;
    put(put(t, cc_fixed[i].job), ": overridden");
    return t;
}
UI_COLD static char *cc_pretty(char *o, int t, int max)    /* a target's name: "delay_mix" -> "Delay mix" */
{
    const char *s = t < 0 ? "(nothing)" : cc_tname(t);
    for (int i = 0; *s && i < max; s++, i++) *o++ = *s == '_' ? ' ' : (i == 0 && *s >= 'a' && *s <= 'z') ? (char)(*s - 32) : *s;
    *o = 0;
    return o;
}
static struct ccent *cc_entry(int pre, int i) { return pre ? &ccp[i] : &ccg[i]; }
static void cced_open(int pre, int i);
UI_COLD static const char *act_cc_row(int run)             /* a mapping's row: "Delay mix, Global"; a press edits it */
{
    static char t[40];
    int r = (int)(ui_label_p->v - cc_scope);
    if (r < 0 || r >= CC_G + CC_P) return "";
    if (run) { cced_open(cc_row_pre[r], cc_row_i[r]); ui_settings_go_rows(g_cced); return 0; }
    const struct ccent *e = cc_entry(cc_row_pre[r], cc_row_i[r]);
    char *o = cc_pretty(t, e->t, 22);
    put(o, cc_row_pre[r] ? ", Preset" : ", Global");
    return t;
}
UI_COLD static const char *lab_in_n(int k)                  /* Incoming's value: "4 mapped" */
{
    static char t[16];
    int n = 0;
    (void)k;
    for (int pre = 0; pre < 2; pre++)
        for (int i = 0, c = pre ? nccp : nccg; i < c; i++) n += cc_entry(pre, i)->cc < EXP_CC;
    if (!n) return "";
    put(fmt_u(t, (uint32_t)n), " mapped");
    return t;
}
UI_COLD static void cc_rows_build(void)
{
    static const struct ui_param head[] = {HEAD("Presets and Scenes"), HEAD("Blocks"), HEAD("Looper and Tools"), HEAD("Mapped")};
    static const uint8_t head_row[] = {0, 4, 6, CC_IN_FIXED};
    int n = 0, r = CC_IN_FIXED + 1;
    for (int h = 0; h < 3; h++) cc_rows[head_row[h]] = head[h];
    for (unsigned i = 0; i < sizeof cc_fixed / sizeof cc_fixed[0]; i++)
        cc_rows[cc_fixed_row[i]] = (struct ui_param){cc_fixed[i].cc, 0, (float)i, (float)cc_fixed_taken((int)i), 0, UI_ACTION, UI_RO, act_cc_fixed};
    for (int pre = 0; pre < 2; pre++)
        for (int i = 0, c = pre ? nccp : nccg; i < c; i++) {
            const struct ccent *e = cc_entry(pre, i);
            if (e->cc >= EXP_CC) continue;                 /* (the expression pedal's: its own card) */
            char *o = fmt_u(put(cc_names[n], "CC "), e->cc);
            if (e->ch) fmt_u(put(o, ", Ch "), e->ch);
            cc_rows[r++] = (struct ui_param){cc_names[n], &cc_scope[n], 0, 0, 0, UI_ACTION, 0, act_cc_row};
            cc_row_pre[n] = (uint8_t)pre; cc_row_i[n] = (uint8_t)i;
            n++;
        }
    if (n) cc_rows[CC_IN_FIXED] = head[3];
    else r--;                                              /* (no heading for none) */
    groups[GR_IN].n = (uint8_t)r;
    if (pp_built >= 0) pp_rows_build();                   /* (build 122: the Preset page's mappings) */
    ui_settings_changed();
}

/* ---- the CC editor (MIDI > Incoming > a mapping, Add Mapping): its rows edit a copy (cced_*), cced_poll applies it --
 * The Parameter list: the targets a CC may drive (cc_tl, made on first use). */
static int16_t cc_tl[CC_NT] SDRAM_CC;
static int ntl, cced_pre_i, cced_i = -1;
static float cced_was[6];
static volatile float *const cced_v[6] = {&cced_cc, &cced_ch, &cced_t, &cced_lo, &cced_hi, &cced_pre};
UI_COLD static const char *lab_cc_t(int i)
{
    static char t[2][24];
    static unsigned k;
    char *b = t[k++ & 1];
    cc_pretty(b, i >= 0 && i < ntl ? cc_tl[i] : -1, 22);
    return b;
}
UI_COLD static const char *lab_exp_ab(int i)              /* build 124: a pedal's state ("State 2") */
{
    static char t[2][10];
    static unsigned k;
    char *b = t[k++ & 1];
    fmt_u(put(b, "State "), (uint32_t)((i - EXP_CC) % 4 + 1));
    return b;
}
UI_COLD static void cced_title(void)
{
    static char t[32];
    int c = sidx(&cced_cc);
    if (c >= EXP_CC) pd_idname(t, c);                      /* (build 124: the pedal's name, its state or button) */
    else fmt_u(put(t, "CC "), (uint32_t)c);
    groups[GR_CCED].name = t;
    preset_page[1].name = t;
}
static int cced_kind = -1;                                 /* build 122: the rows in g_cced: 0 a MIDI CC's, 1 a pedal's
                                                              (build 124: 2 a button's) */
UI_COLD static void cced_rows(int kind)                    /* (the Parameter list's length: the number of targets) */
{
    if (!ntl) for (int t = 0; t < CC_NT; t++) if (cc_tok(t)) cc_tl[ntl++] = (int16_t)t;
    if (kind == cced_kind) return;
    unsigned n = kind == 2 ? CCED_TG_N : kind ? CCED_EXP_N : CCED_N;
    for (unsigned r = 0; r < n; r++) {
        g_cced[r] = kind == 2 ? g_cced_tg[r] : kind ? g_cced_exp[r] : g_cced0[r];
        if (g_cced[r].v == &cced_t) g_cced[r].max = (float)(ntl - 1);   /* (Parameter) */
    }
    groups[GR_CCED].n = preset_page[1].n = (uint8_t)n;
    groups[GR_CCED].help = preset_page[1].help = kind == 2 ? h_cced_tg : kind ? h_cced_exp : h_cced;
    cced_kind = kind;
}
UI_COLD static void cced_open(int pre, int i)
{
    const struct ccent *e = cc_entry(pre, i);
    int tg = e->cc >= PD_TG(0, 0);
    cced_rows(e->cc >= EXP_CC ? 1 + tg : 0);
    if (e->cc >= EXP_CC && !tg) {                          /* (build 124: State: this pedal's) */
        int d = (e->cc - EXP_CC) / 4, n = (int)(s_pn[d] + 0.5f);
        g_cced[1].min = (float)PD_CC(d, 0); g_cced[1].max = (float)PD_CC(d, n < 1 ? 0 : n > 4 ? 3 : n - 1);
        if (e->cc > g_cced[1].max) g_cced[1].max = (float)e->cc;   /* (a state the pedal has no more: kept) */
    }
    int x = 0;
    while (x < ntl && cc_tl[x] != e->t) x++;
    cced_cc = e->cc; cced_ch = e->ch; cced_t = (float)(x < ntl ? x : 0);
    cced_lo = (float)e->lo * 0.01f; cced_hi = (float)e->hi * 0.01f; cced_pre = (float)pre;
    for (int k = 0; k < 6; k++) cced_was[k] = *cced_v[k];
    cced_pre_i = pre; cced_i = i;
    cced_title();
}
static int cced_stale;
UI_COLD __attribute__((noipa)) static void cced_poll(void)   /* main loop (tests call it) */
{
    if (cced_i < 0) return;
    if (ui_settings_rows() != g_cced) {                    /* left: the rows follow (a CC number changed) */
        if (cced_stale) { cced_stale = 0; cc_rows_build(); }
        if (!ui_settings_rows()) cced_i = -1;
        return;
    }
    int k = 0;
    while (k < 6 && *cced_v[k] == cced_was[k]) k++;
    if (k == 6) return;
    int pre = cced_pre_i, n = pre ? nccp : nccg;
    if (cced_i >= n) { cced_i = -1; return; }
    struct ccent e = *cc_entry(pre, cced_i);
    int to = sidx(&cced_pre), x = sidx(&cced_t);
    e.cc = (uint8_t)sidx(&cced_cc); e.ch = (uint8_t)sidx(&cced_ch); e.t = x < ntl ? cc_tl[x] : e.t;
    e.lo = (uint8_t)(cced_lo * 100.0f + 0.5f); e.hi = (uint8_t)(cced_hi * 100.0f + 0.5f);
    if (to != pre) {                                       /* Map: into the other map */
        if (to && preset_cur < 0) { cced_pre = (float)pre; ui_message("No preset loaded", ""); }
        else {
            struct ccent o = *cc_entry(pre, cced_i);
            if (cc_put(to, e.cc, e.t, e.lo, e.hi)) { cced_pre = (float)pre; ui_message("That CC map is full", ""); }
            else {
                int m = to ? nccp : nccg, j = 0;
                while (j < m && !(cc_entry(to, j)->cc == e.cc && cc_entry(to, j)->t == e.t)) j++;
                cc_entry(to, j)->ch = e.ch;
                cc_del(pre, o.cc, o.t);
                cced_pre_i = to; cced_i = j;
            }
        }
    } else {
        *cc_entry(pre, cced_i) = e;
        if (!pre) ccg_dirty = 1;
        cced_stale = 1;
    }
    for (k = 0; k < 6; k++) cced_was[k] = *cced_v[k];
    cced_title();
}
UI_COLD static const char *act_cc_rm(int run)
{
    if (!run) return "";
    if (cced_i < 0) return 0;
    int pre = cced_pre_i, i = cced_i;
    struct ccent e = *cc_entry(pre, i);
    cced_i = -1;
    ui_settings_up();
    cc_del(pre, e.cc, e.t);
    return "Mapping removed";
}
UI_COLD static const char *act_cc_add(int run)              /* a new mapping: a free CC (from 20) to the volume */
{
    if (!run) return "";
    int pre = s_cc_into > 0.5f && preset_cur >= 0, cc = 20;
    while (cc < 120 && (cc_mapped(cc) || (cc >= 60 && cc <= 72) || (cc >= MIDI_CC_BLOCK && cc < MIDI_CC_BLOCK + 8))) cc++;
    int t = cc_target_named("volume");
    if (cc_put(pre, cc, t, 0, 100)) return pre ? "The preset's CC map is full" : "The CC map is full";
    cced_open(pre, (pre ? nccp : nccg) - 1);
    ui_settings_go_rows(g_cced);
    return 0;
}
/* ---- build 122 (#64): the Preset page's Mappings (Follow Global; while it is off, the preset's own) ---- */
static char pp_names[CC_P][24] SDRAM_CC;
static volatile float pp_scope[CC_P] SDRAM_CC;             /* (each MIDI CC row's v: which entry its press opens) */
UI_COLD static const char *act_pp_map(int run)             /* a preset MIDI CC mapping's row: "CC 20: Gain", "0-100 %" */
{
    static char t[24];
    int r = (int)(ui_label_p->v - pp_scope);
    if (r < 0 || r >= nccp) return "";
    if (run) { cced_open(1, r); ui_settings_go_rows(g_cced); return 0; }
    const struct ccent *e = &ccp[r];
    char *o = fmt_u(t, e->lo);
    if (e->lo != e->hi) o = fmt_u(put(o, "-"), e->hi);
    put(o, " %");
    return t;
}
UI_COLD static const char *act_pp_add_cc(int run)          /* a MIDI CC mapping for the preset: as Add Mapping does */
{
    if (!run) return "";
    if (preset_cur < 0) return "No preset loaded";
    float was = s_cc_into;
    s_cc_into = 1;
    const char *m = act_cc_add(1);
    s_cc_into = was;
    return m;
}
static int pd_pp_rows(struct ui_param *rows, int n, int own);   /* (pedals.h: each pedal's, Add a Pedal) */
UI_COLD static void pp_rows_build(void)
{
    int n = 0, own = s_pp_follow < 0.5f;
    for (unsigned i = 0; i < PP_FIXED; i++) pp_rows[n++] = g_preset[i];
    pp_rows[n++] = (struct ui_param)HEAD("Mappings");
    pp_rows[n++] = (struct ui_param)SW("Follow Global", &s_pp_follow);
    own = own && preset_cur >= 0;
    n = pd_pp_rows(pp_rows, n, own);                       /* build 124 (#66): each pedal (its position, Calibrate,
                                                              build 126: always, its ends are global; the preset's
                                                              controls per state and toggle button, Add Control), Add
                                                              a Pedal */
    if (own) {                                             /* then the preset's MIDI CC mappings */
        pp_rows[n++] = (struct ui_param)HEAD("MIDI CCs");
        for (int i = 0; i < nccp && i < CC_P; i++) {
            const struct ccent *e = &ccp[i];
            if (e->cc >= EXP_CC) continue;                 /* (a pedal's: above) */
            char *o = fmt_u(put(pp_names[i], "CC "), e->cc);
            o = put(o, ": ");
            cc_pretty(o, e->t, 23 - (int)(o - pp_names[i]));
            pp_rows[n++] = (struct ui_param){pp_names[i], &pp_scope[i], 0, 0, 0, UI_ACTION, 0, act_pp_map};
        }
        pp_rows[n++] = (struct ui_param)ACT("Add MIDI Mapping", act_pp_add_cc);
    }
    preset_page[0].n = (uint8_t)n;
    pp_built = own | (preset_cur >= 0) << 1;
    ui_settings_changed();
}
UI_COLD __attribute__((noipa)) static void pp_init(void)   /* (tests call it) */
{
    preset_page[0] = (struct ui_group){"Preset", pp_rows, 0, 0, 0, 0, 0, 0, 0};
    preset_page[1] = (struct ui_group){"CC", g_cced, CCED_N, 0, h_cced, 0, 0, 0, 0};
    preset_page[2] = (struct ui_group){"Add a Pedal", g_pset, sizeof g_pset / sizeof g_pset[0], 0, h_pset, 0, 0, 0, 0};
    preset_page[3] = (struct ui_group){"Calibrate", g_pcal, sizeof g_pcal / sizeof g_pcal[0], 0, h_pcal, 0, 0, 0, 0};
    preset_page[4] = (struct ui_group){"Footswitch", g_pfs, sizeof g_pfs / sizeof g_pfs[0], 0, h_pfs, 0, 0, 0, 0};
    cced_rows(0);
    pp_rows_build();
}
/* main loop: Follow Global <-> the preset's map_own (a switch flipped, a preset loaded, USB); the rows follow */
static float pp_own_was = -2, pp_follow_was = -2;
UI_COLD __attribute__((noipa)) static void pp_map_poll(void)   /* (tests call it) */
{
    if (s_pp_follow != pp_follow_was && pp_follow_was > -2) {   /* the switch: the preset's own mappings on / off */
        if (preset_cur < 0) s_pp_follow = 1;
        else p_map_own = s_pp_follow > 0.5f ? 0.0f : 1.0f;
    } else if (p_map_own != pp_own_was) s_pp_follow = p_map_own > 0.5f ? 0.0f : 1.0f;
    pp_own_was = p_map_own; pp_follow_was = s_pp_follow;
    if (pp_built != ((s_pp_follow < 0.5f) | (preset_cur >= 0) << 1)) pp_rows_build();
}

/* ---- pages of lines: the MIDI monitor, the Developer pages ---- */
UI_COLD static char *midi_text(char *o, uint8_t st, uint8_t d1, uint8_t d2)   /* "CC 20 = 87", "PC 3", "Clock" */
{
    int k = st & 0xF0;
    if (k == 0xB0) { o = fmt_u(put(o, "CC "), d1); return fmt_u(put(o, " = "), d2); }
    if (k == 0xC0) return fmt_u(put(o, "PC "), d1);
    if (k == 0x90 || k == 0x80) { o = fmt_u(put(o, "Note "), d1); return put(o, k == 0x90 && d2 ? " on" : " off"); }
    if (k == 0xE0) return fmt_u(put(o, "Pitch bend "), (uint32_t)(d1 | d2 << 7));
    if (st == 0xFA) return put(o, "Start");
    if (st == 0xFC) return put(o, "Stop");
    if (st == 0xFB) return put(o, "Continue");
    return fmt_hex(put(o, "Status "), st);
}
UI_COLD static int mon_line(int i, char *l, char *v)
{
    if (i == -1) { mon_paused = !mon_paused; put(l, mon_paused ? "Monitor paused" : "Monitor running"); return 0; }
    if (i == -2) { mon_w = 0; put(l, "Monitor cleared"); return 0; }
    uint32_t n = mon_w < MON_N ? mon_w : MON_N;
    *v = 0;
    if (i == 0) {
        put(l, mon_paused ? "Paused" : "Live");
        char *o = fmt_u(v, midi_rx); o = put(o, " in, "); o = fmt_u(o, midi_tx); put(o, " out");
        return mon_paused ? UI_INFO_WARN : UI_INFO_DIM;
    }
    if ((uint32_t)i > n) {
        if (n || i > 1) { *l = 0; return UI_INFO_END; }
        put(l, "No messages yet");
        return UI_INFO_DIM;
    }
    uint32_t k = (mon_w - (uint32_t)i) % MON_N;           /* (the newest first) */
    char *o = put(l, mon[k].f & 1 ? "Out  " : "In  ");
    put(o, mon[k].f & 1 ? "" : mon[k].f & 2 ? "Bluetooth" : "USB");
    int c = mon[k].st & 15;
    o = midi_text(v, mon[k].st, mon[k].d1, mon[k].d2);
    if (mon[k].st < 0xF0) fmt_u(put(o, "  Ch "), (uint32_t)c + 1u);
    return mon[k].f & 1 ? UI_INFO_USB : UI_INFO_TEXT;
}

/* ---- Developer > Pin Monitor, Find a Port (testers send what a port's pins do, e.g. the Tiny Stomp's Exp / Ctrl jack):
 * every GPIO pin (GPIO1..4, 124 pads) and the ADC1 inputs, sampled every 50 ms while a page shows them (pins_poll) ---- */
#define NPIN 128                                           /* (port * 32 + bit; GPIO3 28..31 don't exist) */
struct pin_snap { uint32_t psr[4]; uint16_t adc[16]; };
static struct pin_snap pin_now SDRAM_CC, pin_fp[2] SDRAM_CC, pin_rep SDRAM_CC;   /* now; Find a Port's unplugged / in */
static uint32_t pin_chg[4] SDRAM_CC, fp_tog[4] SDRAM_CC;   /* changed since the page opened; toggled in step 3 */
static uint16_t fp_lo[16] SDRAM_CC, fp_hi[16] SDRAM_CC;
static int pins_only_chg, fp_step, pins_on, rep_n;
static uint32_t pins_ms;
static const uint32_t gpio_b[4] = {GPIO1_BASE, GPIO2_BASE, GPIO3_BASE, 0x401C4000u};   /* (GPIO4) */
UI_COLD static int pin_ok(int i) { return i >= 0 && i < NPIN && (i >> 5 != 2 || (i & 31) < 28); }
UI_COLD static uint32_t pin_mux(int i)                     /* its SW_MUX_CTL register */
{
    int g = i >> 5, b = i & 31;
    uint32_t r = g == 0 ? 0xBCu + 4u * (uint32_t)b : g == 1 ? 0x13Cu + 4u * (uint32_t)b
               : g == 3 ? 0x14u + 4u * (uint32_t)b : b < 12 ? 0x1D4u + 4u * (uint32_t)b : b < 18 ? 0x1BCu + 4u * (uint32_t)(b - 12)
               : 0x14u + 4u * (uint32_t)(b + 14);
    return 0x401F8000u + r;
}
UI_COLD static int pin_adc(int i) { return i >= 12 && i <= 27 ? (i == 27 ? 0 : i - 11) : -1; }   /* ADC1 input (GPIO1 only) */
UI_COLD static char *pin_name(char *o, int i)              /* "AD_B1_04" */
{
    int g = i >> 5, b = i & 31, n = b;
    const char *p = g == 0 ? (b < 16 ? "AD_B0_" : "AD_B1_") : g == 1 ? (b < 16 ? "B0_" : "B1_") : g == 3 ? "EMC_"
                  : b < 12 ? "SD_B1_" : b < 18 ? "SD_B0_" : "EMC_";
    if (g < 2) n = b & 15;
    else if (g == 2) n = b < 12 ? b : b < 18 ? b - 12 : b + 14;
    o = put(o, p);
    *o++ = (char)('0' + n / 10); *o++ = (char)('0' + n % 10); *o = 0;
    return o;
}
UI_COLD static const char *pin_use(int i)                  /* what this pedal uses it for, as far as known */
{
    static char t[20];
    uint32_t port = gpio_b[i >> 5], bit = (uint32_t)(i & 31);
    static const char *const bn[BT_MOD0] = {"Left footswitch", "Right footswitch", "Knob press", "HOME", "SYS", "SAVE", "G-EQ"};
    for (int k = 0; k < BT_MOD0; k++) if ((bt_used >> k & 1) && bt_pin[k].port == port && bt_pin[k].bit == bit) return bn[k];
    if (port == ENC_PORT && (bit == enc_a || bit == enc_b)) return bit == enc_a ? "Knob A" : "Knob B";
    for (unsigned k = 0; !tiny && k < NMOD; k++) {
        if (mod_btn[k].port == port && mod_btn[k].bit == bit) return mod_btn[k].name;
        if (mod_btn[k].lport == port && mod_btn[k].lbit == bit) { put(put(t, mod_btn[k].name), " light"); return t; }
    }
    int a = pin_adc(i);
    if (a >= 0 && (unsigned)a == vol_ch) return "Volume";
    if (a == (tiny ? 7 : 2)) return "Battery";
    if (a == 3 && exp_here()) return "Expression";
    return 0;
}
UI_COLD static void pins_read(struct pin_snap *s)
{
    for (int g = 0; g < 4; g++) s->psr[g] = REG32(gpio_b[g] + 0x08u);
    for (int a = 0; a < 16; a++) { int r = adc_read((unsigned)a); s->adc[a] = (uint16_t)(r < 0 ? 0 : r); }
}
UI_COLD static void pins_poll(uint32_t ms)                 /* main loop */
{
    int g = ui_settings_group(-1), on = g == GR_PINS || g == GR_FIND;
    if (!on) { pins_on = 0; return; }
    if (pins_on && ms - pins_ms < 50u) return;
    pins_ms = ms;
    struct pin_snap was = pin_now;
    pins_read(&pin_now);
    if (!pins_on) { for (int k = 0; k < 4; k++) pin_chg[k] = 0; pins_on = 1; return; }
    for (int k = 0; k < 4; k++) pin_chg[k] |= was.psr[k] ^ pin_now.psr[k];
    for (int a = 0; a < 16; a++) {
        int d = (int)pin_now.adc[a] - (int)was.adc[a];
        if (d > 60 || d < -60) pin_chg[0] |= 1u << (a ? a + 11 : 27);
        if (fp_step == 2) {
            if (pin_now.adc[a] < fp_lo[a]) fp_lo[a] = pin_now.adc[a];
            if (pin_now.adc[a] > fp_hi[a]) fp_hi[a] = pin_now.adc[a];
        }
    }
    if (fp_step == 2) for (int k = 0; k < 4; k++) fp_tog[k] |= was.psr[k] ^ pin_now.psr[k];
}
UI_COLD static int pin_changed(int i) { return pin_chg[i >> 5] >> (i & 31) & 1; }
UI_COLD static char *volts(char *o, int a) { return put(fmt_fix(o, (int32_t)((uint32_t)a * 330u / 4095u), 2), " V"); }
UI_COLD static char *pin_state(char *o, int i)             /* "In 1", "Out 0", "Alt 2", "ADC 2871" */
{
    uint32_t mux = REG32(pin_mux(i)) & 7u, g = (uint32_t)i >> 5, b = (uint32_t)i & 31u;
    int a = pin_adc(i);
    if (mux != 5u) return fmt_u(put(o, "Alt "), mux);
    uint32_t fast = REG32(0x400AC068u + 4u * g) >> b & 1u;   /* (IOMUXC_GPR26..29: GPIO6..9 has it) */
    uint32_t dir = REG32((fast ? 0x42000000u + 0x4000u * g : gpio_b[g]) + 4u) >> b & 1u;
    if (a >= 0 && !dir) return fmt_u(put(o, "ADC "), pin_now.adc[a]);
    return fmt_u(put(o, dir ? "Out " : "In "), pin_now.psr[g] >> b & 1u);
}
UI_COLD static int pins_count(void) { int n = 0; for (int i = 0; i < NPIN; i++) n += pin_ok(i) && pin_changed(i); return n; }
UI_COLD static int pins_line(int i, char *l, char *v)
{
    if (i == -1) { pins_only_chg = !pins_only_chg; put(l, pins_only_chg ? "Changing pins only" : "All pins"); return 0; }
    if (i == -2) { pin_rep = pin_now; rep_n++; put(l, "Report saved: read it over USB"); return 0; }
    *v = 0;
    if (i == 0) {
        put(l, pins_only_chg ? "Changing" : "All 124 pins");
        put(fmt_u(v, (uint32_t)pins_count()), " changing");
        return UI_INFO_DIM;
    }
    int k = 0, p = -1;
    for (int q = 0; q < NPIN && k < i; q++) if (pin_ok(q) && (!pins_only_chg || pin_changed(q))) { k++; p = q; }
    if (k < i) { *l = 0; return UI_INFO_END; }
    char *o = pin_name(l, p);
    const char *u = pin_use(p);
    if (u) put(put(o, "  "), u);
    pin_state(v, p);
    return pin_changed(p) ? UI_INFO_WARN : u ? UI_INFO_TEXT : UI_INFO_DIM;
}
UI_COLD static int fp_found(int i, char *l, char *v)       /* Find a Port's result i (0..): 1 if there is one */
{
    for (int p = 0; p < NPIN; p++) {
        if (!pin_ok(p)) continue;
        int g = p >> 5, b = p & 31, a = pin_adc(p), m;
        uint32_t x = pin_fp[0].psr[g] >> b & 1u, y = pin_fp[1].psr[g] >> b & 1u;
        int dig = x != y || (fp_tog[g] >> b & 1u), an = 0, mv = 0;
        if (a >= 0) {
            m = (int)pin_fp[1].adc[a] - (int)pin_fp[0].adc[a];
            an = m > 200 || m < -200;
            mv = fp_hi[a] > fp_lo[a] + 400u;
        }
        if (!(dig || an || mv) || i--) continue;
        char *o = pin_name(l, p);
        if (a >= 0 && (an || mv)) {
            put(o, mv ? "  moves" : "  ADC");
            o = volts(v, mv ? fp_lo[a] : pin_fp[0].adc[a]);
            o = put(o, mv ? " to " : " > ");
            volts(o, mv ? fp_hi[a] : pin_fp[1].adc[a]);
        } else {
            o = fmt_u(put(v, "In "), x); o = put(o, " > "); o = fmt_u(o, y);
            if (fp_tog[g] >> b & 1u) put(o, ", moves");
        }
        return 1;
    }
    return 0;
}
UI_COLD static int find_line(int i, char *l, char *v)
{
    static const char *const step[4] = {"Step 1 of 3: Unplugged", "Step 2 of 3: Plugged In", "Step 3 of 3: Move It", "Changed Pins"};
    static const char *const say[4] = {"Unplug the jack, then press.", "Plug it in, then press.",
                                       "Move the pedal heel to toe, then press.", "Press: start again."};
    if (i == -1) {
        if (fp_step < 2) pin_fp[fp_step] = pin_now;
        if (fp_step == 1) for (int a = 0; a < 16; a++) { fp_lo[a] = 4095; fp_hi[a] = 0; }
        if (fp_step == 1) for (int k = 0; k < 4; k++) fp_tog[k] = 0;
        fp_step = (fp_step + 1) & 3;
        *l = 0;
        return 0;
    }
    if (i == -2) return pins_line(-2, l, v);
    *v = 0;
    if (i == 0) { put(l, step[fp_step]); return UI_INFO_WARN; }
    if (i == 1) { put(l, say[fp_step]); return UI_INFO_DIM; }
    if (fp_step < 3) { *l = 0; return UI_INFO_END; }
    if (fp_found(i - 2, l, v)) return UI_INFO_TEXT;
    if (i == 2) { put(l, "No pin changed"); return UI_INFO_DIM; }
    *l = 0;
    return UI_INFO_END;
}
/* Controls Test: every button as read, the knob's pins, the master volume, the expression pedal */
UI_COLD static int ctrl_line(int i, char *l, char *v)
{
    static const char *const bn[BT_MOD0] = {"Left footswitch", "Right footswitch", "Knob press", "HOME", "SYS", "SAVE", "G-EQ"};
    *v = 0;
    for (int b = 0; b < NBTN; b++) {
        if (!(bt_used >> b & 1) || i--) continue;
        put(l, b < BT_MOD0 ? bn[b] : mod_btn[b - BT_MOD0].name);
        int d = bt_down >> b & 1;
        fmt_u(put(put(v, d ? "Down" : "Up"), ", pressed "), bt_presses[b]);
        return d ? UI_INFO_GOOD : UI_INFO_TEXT;
    }
    uint32_t dr = GPIO_DR(ENC_PORT);
    switch (i) {
    case 0: { put(l, "Knob A / B"); char *o = fmt_u(v, dr >> enc_a & 1u); *o++ = ' '; fmt_u(o, dr >> enc_b & 1u); return UI_INFO_TEXT; }
    case 1: put(l, "Volume knob"); put(fmt_u(v, (uint32_t)(adc_read(vol_ch) >> 4)), " of 255"); return UI_INFO_TEXT;
    case 2: if (!exp_here()) break;
        put(l, "Expression pedal"); fmt_u(v, (uint32_t)adc_read(3)); return UI_INFO_TEXT;
    }
    *l = 0;
    return UI_INFO_END;
}
/* Audio and DSP, Battery and Power: Info's lines */
UI_COLD static int info_sub(const uint8_t *k, int n, int i, char *l, char *v)
{
    if (i < 0 || i >= n) { *l = 0; return i < 0 ? 0 : UI_INFO_END; }
    return info_line(k[i], l, v);
}
UI_COLD static int audio_line(int i, char *l, char *v) { static const uint8_t k[] = {7, 8, 9, 15, 6}; return info_sub(k, 5, i, l, v); }
UI_COLD static int batt_line(int i, char *l, char *v) { static const uint8_t k[] = {2, 16, 3, 4, 5}; return info_sub(k, 5, i, l, v); }
/* Crash Log: the record the last start showed (crash_show_saved), if any */
UI_COLD static int crash_line(int i, char *l, char *v)
{
    const struct crash_rec *r = &crash_last;
    if (i < 0) return 0;                                   /* (pressed: before touching v) */
    *v = 0;
    if (r->magic != CRASH_MAGIC) { if (i) { *l = 0; return UI_INFO_END; } put(l, "No crash since the last start"); return UI_INFO_DIM; }
    switch (i) {
    case 0: put(l, "Kind"); put(v, r->kind ? "Hang" : "Fault"); return UI_INFO_WARN;
    case 1: put(l, "Build"); fmt_u(v, r->build); return UI_INFO_TEXT;
    case 2: put(l, "After"); put(fmt_u(v, r->ms / 1000u), " s"); return UI_INFO_TEXT;
    case 3: put(l, "PC"); fmt_hex(v, r->frame[6]); return UI_INFO_TEXT;
    case 4: put(l, "LR"); fmt_hex(v, r->frame[5]); return UI_INFO_TEXT;
    case 5: put(l, "CFSR"); fmt_hex(v, r->cfsr); return UI_INFO_TEXT;
    case 6: put(l, "DSP load"); put(fmt_fix(v, (int32_t)r->dsp10, 1), "%"); return UI_INFO_TEXT;
    default: *l = 0; return UI_INFO_END;
    }
}
/* Save a Report: the pins now, kept for USB "report" (with Find a Port's result and the crash) */
UI_COLD static const char *act_report(int run)
{
    if (!run) return rep_n ? "Saved" : "";
    pins_read(&pin_rep);
    rep_n++;
    return "Report saved: the Manager reads it over USB";
}
UI_COLD static char *report_usb(char *buf, char *o)        /* USB: report */
{
    o = put(o, "report n="); o = fmt_u(o, (uint32_t)rep_n);
    o = put(o, " model="); o = fmt_u(o, (uint32_t)hw_model); o = put(o, " build="); o = fmt_u(o, FW_BUILD);
    const struct pin_snap *s[3] = {&pin_rep, &pin_fp[0], &pin_fp[1]};
    static const char *const nm[3] = {" pins=", " fp_out=", " fp_in="};
    for (int k = 0; k < 3; k++) {
        o = out_room(buf, o);
        o = put(o, nm[k]);
        for (int g = 0; g < 4; g++) { if (g) *o++ = ','; o = fmt_hex(o, s[k]->psr[g]); }
        o = put(o, " adc");
        for (int a = 0; a < 16; a++) { *o++ = a ? ',' : '='; o = fmt_u(o, s[k]->adc[a]); }
    }
    o = out_room(buf, o);
    o = put(o, " fp_step="); o = fmt_u(o, (uint32_t)fp_step);
    o = put(o, " fp_tog="); for (int g = 0; g < 4; g++) { if (g) *o++ = ','; o = fmt_hex(o, fp_tog[g]); }
    o = put(o, " fp_range="); for (int a = 0; a < 16; a++) { if (a) *o++ = ','; o = fmt_u(o, fp_lo[a]); *o++ = '-'; o = fmt_u(o, fp_hi[a]); }
    o = out_room(buf, o);
    o = put(o, " mux=");
    for (int i = 0; i < NPIN; i++) {
        if (!pin_ok(i)) continue;
        if (i) *o++ = ',';
        o = fmt_u(o, REG32(pin_mux(i)) & 7u);
        o = out_room(buf, o);
    }
    o = put(o, " crash=");
    if (crash_last.magic != CRASH_MAGIC) return put(o, "none");
    o = put(o, crash_last.kind ? "hang" : "fault"); *o++ = ',';
    o = fmt_hex(o, crash_last.frame[6]); *o++ = ','; o = fmt_hex(o, crash_last.frame[5]); *o++ = ','; return fmt_hex(o, crash_last.cfsr);
}

/* ---- USB "restest [n] [nofix|read]" (build 105): n (200) erases of the crash record's sector, each followed by a check
 * of 16 KB of the resource area around the command line's code (read in place, cached) against the flash (IP reads).
 * read: no erases (are the in-place reads reliable?); nofix: without dropping the cached lines after each erase
 * (flash.c: does it matter?). Clears the saved crash record. ---- */
static uint32_t pin_ref[4096] SDRAM_CC;
UI_COLD static char *restest_usb(char *o, const char *a)
{
    uint32_t n = 200, bad = 0, badp = 0, first = 0;
    if (*a >= '0' && *a <= '9') { a = parse_u(a, &n); if (*a == ' ') a++; }
    if (n > 2000u) n = 2000u;
    int rd = word(a, "read") != 0, nofix = word(a, "nofix") != 0;
    uint32_t w0 = ((uint32_t)&command & ~0x3FFFu), *ref = (uint32_t *)pin_ref;
    if (w0 < RES_XIP) w0 = RES_XIP;
    if (!flash_ok || flash_read(w0 - 0x60000000u, ref, sizeof pin_ref)) return put(o, "err restest: flash");
    if (nofix) flash_xip_len = 0;
    for (uint32_t k = 0; k < n; k++) {
        const volatile uint32_t *m = (const volatile uint32_t *)w0;
        for (uint32_t i = 0; i < sizeof pin_ref / 4; i++) (void)m[i];   /* (cached: as running code would be) */
        if (rd) dcache_inval(m, sizeof pin_ref); else flash_erase_4k(CRASH_OFF);
        uint32_t b = 0;
        for (uint32_t i = 0; i < sizeof pin_ref / 4; i++) if (m[i] != ref[i]) { if (!bad && !b) first = w0 + 4 * i; b++; }
        bad += b; badp += b != 0;
        if (b) dcache_inval(m, sizeof pin_ref);          /* (start the next one clean) */
    }
    flash_xip_len = RES_XIP_LEN;
    o = put(o, "ok restest n="); o = fmt_u(o, n); o = put(o, rd ? " read" : nofix ? " nofix" : "");
    o = put(o, " window="); o = fmt_hex(o, w0);
    o = put(o, " bad_words="); o = fmt_u(o, bad); o = put(o, " bad_passes="); o = fmt_u(o, badp);
    if (bad) { o = put(o, " first="); o = fmt_hex(o, first); }
    return o;
}
