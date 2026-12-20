/* The signal chain as the UI shows it. Included by apps/v7-ui/main.c and harness/ui_preview.c,
 * which define the parameter variables. */
#include "eq_design.h"
/* a list's labels, indexed without a condition (an IT block ending a function made Unicorn skip the caller's next
 * instruction: tests/thumb_it.py; real hardware is not affected) */
#define LABELS2(fn, ...) static const char *fn(int i) { static const char *const t[] = {__VA_ARGS__}; \
    return t[(unsigned)i % (sizeof t / sizeof t[0])]; }      /* (values are clamped to the list anyway) */
/* the types' pages: pg[t] and its row count n[t] (NROWS: counted from the array, so they can't drift apart) */
#define NROWS(a) (uint8_t)(sizeof a / sizeof a[0])
static const struct ui_param *rows_of(const struct ui_param *const *pg, const uint8_t *cnt, int count, int t, uint8_t *n)
{
    if (t < 0 || t >= count) t = 0;                        /* (t outside: type 0) */
    *n = cnt[t];
    return pg[t];
}
static const struct ui_param gate_params[] = {
    {"Threshold", &gate_thr, -80, -20, 1, UI_DB, 0, 0},
};
/* OD/FX: a Type row, then that type's knobs (stock's names and order; dsp/od_fx.h). Each type keeps its own knob
 * settings (od_k[type]); type 0 is the original drive (drive / tone / mix). */
#define OD_TYPES 10
#define MOD_N 9                                            /* the factory Mod, Delay and Reverb types (dsp/fx_types.h) */
#define DLY_N 5
#define REV_N 5
_Static_assert(sizeof od_k / sizeof od_k[0] == OD_TYPES && sizeof mod_kv / sizeof mod_kv[0] == MOD_N &&
               sizeof dly_kv / sizeof dly_kv[0] == DLY_N && sizeof rev_kv / sizeof rev_kv[0] == REV_N,
               "the knob arrays (main.c, harness/ui_preview.c): one row per type");
static const char *od_label(int i)
{
    static const char *const n[OD_TYPES] = {"Drive", "Red Comp", "RS Comp", "Yellow Dist", "Boost RC", "Boost AC",
                                            "Red Drive", "Cruncher", "Face Fuzz", "ST Drive"};
    return i >= 0 && i < OD_TYPES ? n[i] : "?";
}
#define OD_TYPE {"Type", &od_type, 0, OD_TYPES - 1, 1, UI_LIST, 0, od_label}
#define OD_K(t, i, name) {name, &od_k[t][i], 0, 1, 0.02f, UI_TENTH, 0, 0}
static const struct ui_param drive_params[] = {
    OD_TYPE,
    {"Gain", &drive, 0, 1, 0.02f, UI_TENTH, 0, 0},
    {"Tone", &tone, 0, 1, 0.02f, UI_TENTH, 0, 0},
    {"Blend", &mix, 0, 1, 0.02f, UI_PCT, 0, 0},
};
static const struct ui_param od1[] = {OD_TYPE, OD_K(1, 0, "Output"), OD_K(1, 1, "Sensitivity")};
static const struct ui_param od2[] = {OD_TYPE, OD_K(2, 0, "Sustain"), OD_K(2, 1, "Level")};
static const struct ui_param od3[] = {OD_TYPE, OD_K(3, 0, "Output"), OD_K(3, 1, "Distortion")};
static const struct ui_param od4[] = {OD_TYPE, OD_K(4, 0, "Gain"), OD_K(4, 1, "Volume"), OD_K(4, 2, "Bass"), OD_K(4, 3, "Treble")};
static const struct ui_param od5[] = {OD_TYPE, OD_K(5, 0, "Gain"), OD_K(5, 1, "Volume"), OD_K(5, 2, "Bass"), OD_K(5, 3, "Treble")};
static const struct ui_param od6[] = {OD_TYPE, OD_K(6, 0, "Drive"), OD_K(6, 1, "Tone"), OD_K(6, 2, "Level")};
static const struct ui_param od7[] = {OD_TYPE, OD_K(7, 0, "Volume"), OD_K(7, 1, "Tone"), OD_K(7, 2, "Gain")};
static const struct ui_param od8[] = {OD_TYPE, OD_K(8, 0, "Gain"), OD_K(8, 1, "Tone"), OD_K(8, 2, "Output")};
static const struct ui_param od9[] = {OD_TYPE, OD_K(9, 0, "Volume"), OD_K(9, 1, "Gain"), OD_K(9, 2, "Filter")};
static const struct ui_param *od_rows(int t, uint8_t *n)   /* type t's rows (v58: the copies use them too) */
{
    static const struct ui_param *const pg[OD_TYPES] = {drive_params, od1, od2, od3, od4, od5, od6, od7, od8, od9};
    static const uint8_t cnt[OD_TYPES] = {NROWS(drive_params), NROWS(od1), NROWS(od2), NROWS(od3), NROWS(od4), NROWS(od5),
                                          NROWS(od6), NROWS(od7), NROWS(od8), NROWS(od9)};
    return rows_of(pg, cnt, OD_TYPES, t, n);
}
#ifndef FX_TYPE_VIEWS                                      /* (v77: main.c has them from the registry: fxtypes.h) */
static const struct ui_param *od_variant(uint8_t *n) { return od_rows((int)(od_type + 0.5f), n); }
#endif
static const struct ui_param amp_params[] = {
    {"Model", &amp_model, 0, M_COUNT - 1, 1, UI_LIST, 0, model_label},  /* saved slots, USB upload */
    {"Engine", &amp_mode, 0, 1, 1, UI_LIST, 0, amp_mode_label},       /* v73: Native / Fitted Filter (dsp/nam_light.h);
                                                                        shown only when the model has a fitted filter */
    {"Input", &amp_in, -24, 24, 1, UI_DB, 0, 0},
    {"Output", &amp_out, -36, 12, 1, UI_DB, 0, 0},
};
static const struct ui_param cab_params[] = {
    {"IR", &cab_ir, 0, M_COUNT - 1, 1, UI_LIST, 0, ir_label},          /* saved slots, USB upload */
    {"Length", &cab_len_ui, 0, CAB_LENS - 1, 1, UI_LIST, 0, cab_len_ui_label},   /* v73: how much of the IR plays (a
                                                                        view of cab_len: Full, then only the lengths
                                                                        shorter than the IR; main.c cab_len_rows) */
    {"Level", &cab_level, -24, 12, 1, UI_DB, 0, 0},
    /* v39: the IR's own low / high cut (12 dB/oct; "Off" at the ends), apart from the EQ block */
    {"Low cut", &cab_lcut, 20, 1000, 0.06f, UI_LCUT, 0, 0},
    {"High cut", &cab_hcut, 1000, 20000, 0.06f, UI_HCUT, 0, 0},
};
/* v37: Model (then Variant, when the model has more than one) instead of the slot list (main.c "Model / Variant") */
static struct ui_param amp_rows[7], cab_rows[6];
static const struct ui_param *pk_rows(const struct picker *pk, struct ui_param *r, const char *mname,
                                      const char *(*ml)(int), const char *(*vl)(int), const struct ui_param *rest, int nrest,
                                      uint8_t *n)
{
    int k = 0, nv = pk_nvar(pk, (int)(*pk->gsel + 0.5f));
    r[k++] = (struct ui_param){mname, pk->gsel, 0, (float)(pk->ng > 1 ? pk->ng - 1 : 0), 1, UI_LIST, 0, ml};
    if (nv > 1) r[k++] = (struct ui_param){"Variant", pk->vsel, 0, (float)(nv - 1), 1, UI_LIST, 0, vl};
    for (int i = 0; i < nrest; i++) r[k++] = rest[i];
    *n = (uint8_t)k;
    return r;
}
/* #98: Normalize (its model's, levels.h) and Learn Normalize after the Amp's controls. r: the rows so far (room for
 * two more), e: the Amp */
UI_COLD static const struct ui_param *lv_rows(struct ui_param *r, uint8_t *n, int e)
{
    r[(*n)++] = (struct ui_param){"Normalize", &amp_nz[e], -NZ_MAX, NZ_MAX, 0.5f, UI_DBH, UI_MODEL, 0};
    r[(*n)++] = (struct ui_param){"Learn Normalize", &lv_scope[e], 0, 0, 0, UI_ACTION, 0, act_learn};
    return r;
}
static const struct ui_param *amp_variant(uint8_t *n)
{
    if (!amp_engine_shown()) pk_rows(&pk_nam, amp_rows, "Model", amp_model_label, amp_var_label, amp_params + 2, 2, n);
    else pk_rows(&pk_nam, amp_rows, "Model", amp_model_label, amp_var_label, amp_params + 1, 3, n);
    return lv_rows(amp_rows, n, 0);
}
static const struct ui_param *cab_variant(uint8_t *n)
{
    const struct ui_param *r = pk_rows(&pk_ir, cab_rows, "IR", cab_model_label, cab_var_label, cab_params + 1, 4, n);
    for (int i = 0; i < *n; i++) if (cab_rows[i].v == &cab_len_ui) cab_rows[i].max = (float)(cab_len_rows_n() - 1);
    return r;
}

/* EQ: a Type row, then that type's controls (dsp/eq_design.h; each type keeps its own settings). The page shows the
 * response curve, computed by the same code the audio uses; the selected row's band is the accent dot. The global EQ
 * (Settings) is the Parametric type on its own page. */
static const char *eq_label(int i)
{
    static const char *const n[EQ_TYPES] = {"Parametric", "Graphic 6", "Graphic 10"};
    return i >= 0 && i < EQ_TYPES ? n[i] : "?";
}
#define EQ_HZ(name, v, lo, hi) {name, v, lo, hi, 0.06f, UI_HZ, 0, 0}
#define EQ_DB(name, v, r) {name, v, -(r), r, 1, UI_DB, 0, 0}
#define EQ_Q(name, v) {name, v, 0.3f, 6, 0.08f, UI_Q, 0, 0}
#define PAR_ROWS(a) \
    {"Low cut", &a[0], 20, 1000, 0.06f, UI_LCUT, 0, 0}, \
    EQ_DB("Bass", &a[1], 15), EQ_HZ("Bass Hz", &a[2], 40, 500), \
    EQ_DB("Low mid", &a[3], 15), EQ_HZ("Low mid Hz", &a[4], 50, 1000), EQ_Q("Low mid Q", &a[5]), \
    EQ_DB("Mid", &a[6], 15), EQ_HZ("Mid Hz", &a[7], 150, 5000), EQ_Q("Mid Q", &a[8]), \
    EQ_DB("High mid", &a[9], 15), EQ_HZ("High mid Hz", &a[10], 800, 12000), EQ_Q("High mid Q", &a[11]), \
    EQ_DB("Treble", &a[12], 15), EQ_HZ("Treble Hz", &a[13], 1000, 10000), \
    {"High cut", &a[14], 1000, 20000, 0.06f, UI_HCUT, 0, 0}, EQ_DB("Level", &a[15], 12)
/* EQ presets: a Preset row per type (and for the global EQ). Turning it applies a curve at once (heard while turning);
 * "Flat" (entry 1) resets. It shows the preset the values match, or "Custom" (0: not in the list, so not pickable).
 * eq_presets_poll() (main loop) applies and matches. Rows: knob values in eq_design.h order; [0] is "Custom". */
static const char *const eqp_par_n[] = {"Custom", "Flat", "Mid scoop", "Mid boost", "Bright", "Warm", "Tight lows",
                                        "Clear lows", "Bass growl", "Slap", "Presence", "Air", "Lo-fi"};
static const float eqp_par[][EQ_K] = {
    {0},
    {20, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 0},          /* Flat */
    {30, 3, 100, 0, 250, 1, -6, 600, 0.7f, 0, 2500, 1, 3, 3000, 20000, 0},         /* Mid scoop */
    {60, 0, 100, 0, 250, 1, 5, 800, 1.0f, 0, 2500, 1, 0, 3000, 20000, -2},         /* Mid boost */
    {20, 0, 100, 0, 250, 1, 0, 800, 0.9f, 2, 2500, 1, 5, 4000, 20000, -1},         /* Bright */
    {20, 2, 120, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, -4, 3000, 8000, 0},          /* Warm */
    {80, 0, 100, -3, 250, 1.2f, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 0},      /* Tight lows */
    {40, 0, 100, -5, 300, 1.4f, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 1},      /* Clear lows (less mud) */
    {40, 2, 80, 0, 250, 1, 4, 700, 1.2f, 3, 2500, 1.2f, 0, 3000, 10000, -2},       /* Bass growl */
    {30, 4, 80, 0, 250, 1, -5, 500, 0.9f, 4, 3000, 1.0f, 3, 5000, 20000, -1},      /* Slap */
    {20, 0, 100, 0, 250, 1, 0, 800, 0.9f, 4, 3500, 1.2f, 0, 3000, 20000, -1},      /* Presence */
    {40, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 4, 8000, 20000, 0},          /* Air */
    {400, 0, 100, 0, 250, 1, 6, 1000, 0.7f, 0, 2500, 1, 0, 3000, 3000, -3},        /* Lo-fi */
};
static const char *const eqp_g6_n[] = {"Custom", "Flat", "Mid scoop", "Mid boost", "Bright", "Warm", "Bass boost",
                                       "Presence", "Lo-fi"};
static const float eqp_g6[][EQ_K] = {
    {0}, {0, 0, 0, 0, 0, 0, 0}, {4, 2, -4, -2, 3, 4, -1}, {-2, 1, 4, 4, 1, -1, -2}, {0, 0, 0, 1, 3, 5, -1},
    {3, 2, 0, -1, -3, -5, 0}, {5, 3, 0, 0, 0, 0, -2}, {0, 0, -1, 2, 5, 2, -1}, {-12, -6, 3, 5, -6, -12, -2},
};
static const char *const eqp_g10_n[] = {"Custom", "Flat", "Mid scoop", "Mid boost", "Bright", "Warm", "Bass boost",
                                        "Rumble cut", "Presence", "Lo-fi"};
static const float eqp_g10[][EQ_K] = {
    {0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {2, 4, 3, 0, -4, -4, 0, 3, 4, 2, -1}, {-4, -2, 0, 2, 4, 4, 2, 0, -2, -4, -2},
    {0, 0, 0, 0, 0, 0, 2, 4, 5, 4, -1}, {0, 2, 3, 2, 0, -1, -2, -4, -6, -8, 0}, {3, 5, 4, 1, 0, 0, 0, 0, 0, 0, -2},
    {-12, -8, -2, 0, 0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, -1, 0, 3, 5, 2, 0, -1}, {-12, -12, -8, -2, 2, 5, 3, -4, -12, -12, -2},
};
static const char *const eqp_geq_n[] = {"Custom", "Flat", "Rumble cut", "Rumble + fizz cut", "Boomy room", "Bright room",
                                        "Headphones", "Small speaker"};
static const float eqp_geq[][EQ_K] = {
    {0},
    {20, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 0},          /* Flat */
    {40, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 0},          /* Rumble cut */
    {40, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 10000, 0},          /* Rumble + fizz cut */
    {30, 0, 100, -4, 150, 1.4f, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 0},      /* Boomy room */
    {20, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, -3, 4000, 12000, 0},         /* Bright room */
    {20, 0, 100, -2, 250, 1, 0, 800, 0.9f, 0, 2500, 1, -2, 7000, 20000, 0},        /* Headphones */
    {70, -3, 120, 0, 250, 1, 0, 800, 0.9f, -2, 3000, 1, 0, 3000, 20000, 0},        /* Small speaker */
};
#define NEQP(t) (int)(sizeof t / sizeof t[0])
static volatile float eq_pre[3], geq_pre;                  /* the Preset rows (not saved: worked out from the values) */
static const char *eqp_l0(int i) { return i >= 0 && i < NEQP(eqp_par_n) ? eqp_par_n[i] : "?"; }
static const char *eqp_l1(int i) { return i >= 0 && i < NEQP(eqp_g6_n) ? eqp_g6_n[i] : "?"; }
static const char *eqp_l2(int i) { return i >= 0 && i < NEQP(eqp_g10_n) ? eqp_g10_n[i] : "?"; }
static const char *eqp_lg(int i) { return i >= 0 && i < NEQP(eqp_geq_n) ? eqp_geq_n[i] : "?"; }
#define EQ_PRE_ROW(v, n, l) {"Preset", v, 1, (float)(n - 1), 1, UI_LIST, 0, l}
static int eqp_match(const float (*t)[EQ_K], int n, const volatile float *a, int m)
{
    for (int i = 1; i < n; i++) {
        int j = 0;
        while (j < m && a[j] == t[i][j]) j++;
        if (j == m) return i;
    }
    return 0;
}
/* a Preset row the user moved: apply that preset; otherwise show which preset the values are (or Custom) */
static void eqp_one(volatile float *pre, float *seen, const float (*t)[EQ_K], int n, volatile float *a, int m)
{
    int p = (int)(*pre + 0.5f);
    if (*pre != *seen && p >= 1 && p < n)
        for (int j = 0; j < m; j++) a[j] = t[p][j];
    else
        *pre = (float)eqp_match(t, n, a, m);
    *seen = *pre;
}
__attribute__((noipa)) static void eq_presets_poll(void)   /* (noipa: tests call it) */
{
    static float seen[4] = {-1, -1, -1, -1};
    eqp_one(&eq_pre[0], &seen[0], eqp_par, NEQP(eqp_par), eq_par, EQ_K);
    eqp_one(&eq_pre[1], &seen[1], eqp_g6, NEQP(eqp_g6), eq_g6, 7);
    eqp_one(&eq_pre[2], &seen[2], eqp_g10, NEQP(eqp_g10), eq_g10, 11);
    eqp_one(&geq_pre, &seen[3], eqp_geq, NEQP(eqp_geq), geq, EQ_K);
}
#define EQ_TYPE_ROW {"Type", &eq_type, 0, EQ_TYPES - 1, 1, UI_LIST, 0, eq_label}
static const struct ui_param eq_params[] = {EQ_TYPE_ROW, EQ_PRE_ROW(&eq_pre[0], NEQP(eqp_par_n), eqp_l0), PAR_ROWS(eq_par)};
static const struct ui_param eq6_params[] = {
    EQ_TYPE_ROW, EQ_PRE_ROW(&eq_pre[1], NEQP(eqp_g6_n), eqp_l1), EQ_DB("100 Hz", &eq_g6[0], 12), EQ_DB("220 Hz", &eq_g6[1], 12), EQ_DB("500 Hz", &eq_g6[2], 12),
    EQ_DB("1.2 kHz", &eq_g6[3], 12), EQ_DB("2.5 kHz", &eq_g6[4], 12), EQ_DB("6.4 kHz", &eq_g6[5], 12),
    EQ_DB("Level", &eq_g6[6], 12),
};
static const struct ui_param eq10_params[] = {
    EQ_TYPE_ROW, EQ_PRE_ROW(&eq_pre[2], NEQP(eqp_g10_n), eqp_l2), EQ_DB("31 Hz", &eq_g10[0], 12), EQ_DB("62 Hz", &eq_g10[1], 12), EQ_DB("125 Hz", &eq_g10[2], 12),
    EQ_DB("250 Hz", &eq_g10[3], 12), EQ_DB("500 Hz", &eq_g10[4], 12), EQ_DB("1 kHz", &eq_g10[5], 12),
    EQ_DB("2 kHz", &eq_g10[6], 12), EQ_DB("4 kHz", &eq_g10[7], 12), EQ_DB("8 kHz", &eq_g10[8], 12),
    EQ_DB("16 kHz", &eq_g10[9], 12), EQ_DB("Level", &eq_g10[10], 12),
};
static int eq_t(void) { int t = (int)(eq_type + 0.5f); return t >= 0 && t < EQ_TYPES ? t : EQT_PARAM; }
static const struct ui_param *eq_rows(int t, uint8_t *n)
{
    static const struct ui_param *const pg[EQ_TYPES] = {[EQT_PARAM] = eq_params, [EQT_G6] = eq6_params, [EQT_G10] = eq10_params};
    static const uint8_t cnt[EQ_TYPES] = {[EQT_PARAM] = NROWS(eq_params), [EQT_G6] = NROWS(eq6_params),
                                          [EQT_G10] = NROWS(eq10_params)};
    return rows_of(pg, cnt, EQ_TYPES, t, n);
}
static const struct ui_param *eq_variant(uint8_t *n) { return eq_rows(eq_t(), n); }
static void eq_knobs(int t, float *k)                      /* type t's values, as the DSP gets them */
{
    const volatile float *a = t == EQT_G6 ? eq_g6 : t == EQT_G10 ? eq_g10 : eq_par;
    int m = t == EQT_G6 ? 7 : t == EQT_G10 ? 11 : EQ_K;
    for (int i = 0; i < EQ_K; i++) k[i] = i < m ? a[i] : 0.0f;
}
static void eq_resp(const float *hz, int n, float *db)
{
    float k[EQ_K];
    int t = eq_t();
    eq_knobs(t, k);
    eqd_response(t, k, 48000.0f, hz, n, db);
}
/* Parametric bands: the knob with the frequency, and the first / last knob of the band */
static int par_band(int i, const volatile float *a, int off, float *hz, uint8_t *p0, uint8_t *p1)
{
    static const uint8_t b[7][3] = {{0, 0, 0}, {2, 1, 2}, {4, 3, 5}, {7, 6, 8}, {10, 9, 11}, {13, 12, 13}, {14, 14, 14}};
    if (i < 0 || i >= 7) return 0;
    *hz = a[b[i][0]]; *p0 = (uint8_t)(b[i][1] + off); *p1 = (uint8_t)(b[i][2] + off);
    return 1;
}
static int eq_band(int i, float *hz, uint8_t *p0, uint8_t *p1)
{
    static const float f6[6] = {100, 220, 500, 1200, 2500, 6400}, f10[10] = {31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    int t = eq_t();
    if (t == EQT_PARAM) return par_band(i, eq_par, 2, hz, p0, p1);   /* (after Type and Preset) */
    if (i < 0 || i >= (t == EQT_G6 ? 6 : 10)) return 0;
    *hz = t == EQT_G6 ? f6[i] : f10[i];
    *p0 = *p1 = (uint8_t)(i + 2);
    return 1;
}
static const struct ui_curve eq_curve = {eq_resp, eq_band};
/* the global EQ (Settings > Global EQ): Parametric, after the output level */
static void geq_resp(const float *hz, int n, float *db)
{
    float k[EQ_K];
    for (int i = 0; i < EQ_K; i++) k[i] = geq[i];
    eqd_response(EQT_PARAM, k, 48000.0f, hz, n, db);
}
static int geq_band(int i, float *hz, uint8_t *p0, uint8_t *p1) { return par_band(i, geq, 1, hz, p0, p1); }
static const struct ui_curve geq_curve = {geq_resp, geq_band};
static const struct ui_param geq_params[] = {EQ_PRE_ROW(&geq_pre, NEQP(eqp_geq_n), eqp_lg), PAR_ROWS(geq)};
static const struct ui_block geq_block = {"Global EQ", &geq_on, geq_params, 17, 0, 0, 0, &geq_curve, 0, 0, 0};
/* Mod / Delay / Reverb: a Type row, then that type's controls (dsp/fx_types.h; each type keeps its own settings) */
#define PCT(name, v) {name, v, 0, 1, 0.02f, UI_PCT, 0, 0}
#define TENTH(name, v) {name, v, 0, 1, 0.02f, UI_TENTH, 0, 0}
#define RATE(v, lo, hi) {"Rate", v, lo, hi, 0.06f, UI_HZ, 0, 0}
LABELS2(mod_label, "Chorus", "Vibrato", "Flanger", "Phaser", "Uni-Vibe", "Tremolo", "Rotary", "Envelope filter", "Detune")
LABELS2(vibe_mode_l, "Chorus", "Vibrato")
LABELS2(rot_speed_l, "Slow", "Fast")
LABELS2(env_mode_l, "Low-pass", "Band-pass")
#define MOD_TYPE {"Type", &mod_type, 0, MOD_N - 1, 1, UI_LIST, 0, mod_label}
static const struct ui_param mod0[] = {MOD_TYPE, RATE(&mod_kv[0][0], 0.1f, 5), PCT("Depth", &mod_kv[0][1]), PCT("Mix", &mod_kv[0][2])};
static const struct ui_param mod1[] = {MOD_TYPE, RATE(&mod_kv[1][0], 0.2f, 10), PCT("Depth", &mod_kv[1][1])};
static const struct ui_param mod2[] = {MOD_TYPE, RATE(&mod_kv[2][0], 0.05f, 5), PCT("Depth", &mod_kv[2][1]),
                                       {"Feedback", &mod_kv[2][2], 0, 0.95f, 0.02f, UI_PCT, 0, 0}, PCT("Mix", &mod_kv[2][3])};
static const struct ui_param mod3[] = {MOD_TYPE, RATE(&mod_kv[3][0], 0.05f, 5), PCT("Depth", &mod_kv[3][1]),
                                       {"Feedback", &mod_kv[3][2], 0, 0.9f, 0.02f, UI_PCT, 0, 0}, PCT("Mix", &mod_kv[3][3])};
static const struct ui_param mod4[] = {MOD_TYPE, RATE(&mod_kv[4][0], 0.2f, 8), PCT("Intensity", &mod_kv[4][1]),
                                       {"Mode", &mod_kv[4][2], 0, 1, 1, UI_LIST, 0, vibe_mode_l}};
static const struct ui_param mod5[] = {MOD_TYPE, RATE(&mod_kv[5][0], 0.5f, 15), PCT("Depth", &mod_kv[5][1]), PCT("Shape", &mod_kv[5][2])};
static const struct ui_param mod6[] = {MOD_TYPE, {"Speed", &mod_kv[6][0], 0, 1, 1, UI_LIST, 0, rot_speed_l}, PCT("Depth", &mod_kv[6][1]),
                                       PCT("Mix", &mod_kv[6][2])};
static const struct ui_param mod7[] = {MOD_TYPE, PCT("Sensitivity", &mod_kv[7][0]), PCT("Range", &mod_kv[7][1]),
                                       PCT("Resonance", &mod_kv[7][2]), {"Mode", &mod_kv[7][3], 0, 1, 1, UI_LIST, 0, env_mode_l},
                                       PCT("Mix", &mod_kv[7][4])};
static const struct ui_param mod8[] = {MOD_TYPE, {"Detune", &mod_kv[8][0], 0, 30, 1, UI_CENT, 0, 0}, PCT("Mix", &mod_kv[8][1])};
static const struct ui_param *mod_rows(int t, uint8_t *n)
{
    static const struct ui_param *const pg[MOD_N] = {mod0, mod1, mod2, mod3, mod4, mod5, mod6, mod7, mod8};
    static const uint8_t cnt[MOD_N] = {NROWS(mod0), NROWS(mod1), NROWS(mod2), NROWS(mod3), NROWS(mod4), NROWS(mod5),
                                       NROWS(mod6), NROWS(mod7), NROWS(mod8)};
    return rows_of(pg, cnt, MOD_N, t, n);
}
#ifndef FX_TYPE_VIEWS
static const struct ui_param *mod_variant(uint8_t *n) { return mod_rows((int)(mod_type + 0.5f), n); }
#endif
LABELS2(dly_label, "Digital", "Analog", "Tape", "Mod", "Reverse")
LABELS2(note_label, "1/4", "Dotted 1/8", "1/8", "1/8 triplet", "1/16")
#define DLY_TYPE {"Type", &delay_type, 0, DLY_N - 1, 1, UI_LIST, 0, dly_label}
#define DLY_TIME {"Time", &delay_time, 20, 2000, 10, UI_MS, 0, 0}
#define DLY_NOTE {"Tap note", &delay_note, 0, 4, 1, UI_LIST, 0, note_label}
LABELS2(sync_label, "Tempo", "Own")                        /* build 86: Tempo: time = tempo x Tap note; Own: Time */
#define DLY_SYNC {"Sync", &delay_sync, 0, 1, 1, UI_LIST, 0, sync_label}
#define DLY_FB(t, hi) {"Feedback", &dly_kv[t][0], 0, hi, 0.02f, UI_PCT, 0, 0}
static const struct ui_param dly0[] = {DLY_TYPE, DLY_TIME, DLY_FB(0, 0.95f), PCT("Mix", &dly_kv[0][1]), DLY_SYNC, DLY_NOTE};
static const struct ui_param dly1[] = {DLY_TYPE, DLY_TIME, DLY_FB(1, 1.05f), PCT("Mix", &dly_kv[1][1]), PCT("Tone", &dly_kv[1][2]), DLY_SYNC,
                                       DLY_NOTE};
static const struct ui_param dly2[] = {DLY_TYPE, DLY_TIME, DLY_FB(2, 1.05f), PCT("Mix", &dly_kv[2][1]), PCT("Wow/flutter", &dly_kv[2][2]),
                                       PCT("Age", &dly_kv[2][3]), DLY_SYNC, DLY_NOTE};
static const struct ui_param dly3[] = {DLY_TYPE, DLY_TIME, DLY_FB(3, 0.95f), PCT("Mix", &dly_kv[3][1]), RATE(&dly_kv[3][2], 0.1f, 3),
                                       PCT("Depth", &dly_kv[3][3]), DLY_SYNC, DLY_NOTE};
static const struct ui_param dly4[] = {DLY_TYPE, DLY_TIME, DLY_FB(4, 0.95f), PCT("Mix", &dly_kv[4][1]), DLY_SYNC, DLY_NOTE};
static const struct ui_param *dly_rows(int t, uint8_t *n)
{
    static const struct ui_param *const pg[DLY_N] = {dly0, dly1, dly2, dly3, dly4};
    static const uint8_t cnt[DLY_N] = {NROWS(dly0), NROWS(dly1), NROWS(dly2), NROWS(dly3), NROWS(dly4)};
    return rows_of(pg, cnt, DLY_N, t, n);
}
#ifndef FX_TYPE_VIEWS
static const struct ui_param *dly_variant(uint8_t *n) { return dly_rows((int)(delay_type + 0.5f), n); }
#endif
LABELS2(rev_label, "Room", "Hall", "Plate", "Spring", "Shimmer")
#define REV_TYPE {"Type", &rev_type, 0, REV_N - 1, 1, UI_LIST, 0, rev_label}
#define PRE(t) {"Pre-delay", &rev_kv[t][1], 0, 99, 2, UI_MS, 0, 0}
static const struct ui_param rev0[] = {REV_TYPE, TENTH("Decay", &rev_kv[0][0]), TENTH("Tone", &rev_kv[0][1]), PCT("Mix", &rev_kv[0][2])};
static const struct ui_param rev1[] = {REV_TYPE, TENTH("Decay", &rev_kv[1][0]), PRE(1), TENTH("Tone", &rev_kv[1][2]), PCT("Mix", &rev_kv[1][3])};
static const struct ui_param rev2[] = {REV_TYPE, TENTH("Decay", &rev_kv[2][0]), PRE(2), TENTH("Tone", &rev_kv[2][2]), PCT("Mix", &rev_kv[2][3])};
static const struct ui_param rev3[] = {REV_TYPE, TENTH("Decay", &rev_kv[3][0]), TENTH("Tone", &rev_kv[3][1]), PCT("Mix", &rev_kv[3][2])};
static const struct ui_param rev4[] = {REV_TYPE, TENTH("Decay", &rev_kv[4][0]), PCT("Shimmer", &rev_kv[4][1]), TENTH("Tone", &rev_kv[4][2]),
                                       PCT("Mix", &rev_kv[4][3])};
static const struct ui_param *rev_rows(int t, uint8_t *n)
{
    static const struct ui_param *const pg[REV_N] = {rev0, rev1, rev2, rev3, rev4};
    static const uint8_t cnt[REV_N] = {NROWS(rev0), NROWS(rev1), NROWS(rev2), NROWS(rev3), NROWS(rev4)};
    return rows_of(pg, cnt, REV_N, t, n);
}
#ifndef FX_TYPE_VIEWS
static const struct ui_param *rev_variant(uint8_t *n) { return rev_rows((int)(rev_type + 0.5f), n); }
#endif
#define NBLOCKS 8                 /* the pedal's eight module buttons, in chain order */
static const struct ui_block blocks[NBLOCKS] = {
    {"Gate", &gate_on, gate_params, 1, RGB565(64, 200, 180), 0, 0, 0, 0, 0, 0},
    {"OD/FX", &drive_on, drive_params, 4, RGB565(255, 128, 56), 0, od_variant, 0, 0, 0, 0},
    {"Amp", &amp_on, amp_params, 4, RGB565(230, 72, 90), 0, amp_variant, 0, 0, 0, 0},
    {"Cab", &cab_on, cab_params, 5, RGB565(200, 160, 90), 0, cab_variant, 0, 0, 0, 0},
    {"EQ", &eq_on, eq_params, 18, RGB565(150, 210, 90), 0, eq_variant, &eq_curve, 0, 0, 0},
    {"Mod", &mod_on, mod0, 4, RGB565(180, 120, 255), 0, mod_variant, 0, 0, 0, 0},
    {"Delay", &delay_on, dly0, 6, RGB565(96, 150, 255), 0, dly_variant, 0, 0, 0, 0},
    {"Reverb", &rev_on, rev0, 4, RGB565(120, 200, 255), "Rev", rev_variant, 0, 0, 0, 0},
};
