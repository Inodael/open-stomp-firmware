/* v58: the free chain (analysis/free-chain.md). Included by main.c after the presets.
 *
 * A preset's chain is fixed (chain_free 0: the eight blocks, each switched on / off, as before v58) or free (1): up to
 * DSP_CHAIN blocks in any order, starting from nothing (Settings > Chain > Clear the chain) or from a fixed chain
 * (Settings > Chain: the blocks that were on, in their order). One Gate; OD/FX, EQ, Mod and Delay up to 3; Reverb, Amp
 * and Cab up to 2 (build 139: a second Amp and Cab, their own NAM and IR engines): the eight blocks' own instances, then the copies (x_*: DSP_XKIND order). Home's Add tile picks a
 * kind (add_req); a block page's last row removes it. A copy keeps only its type's controls (xk, by xslot): a new type
 * starts at that type's defaults.
 *
 * The overload guard (main.c ovl_guard, in the audio interrupt) keeps a block off when switching it on would overload
 * the DSP; chain_poll says so. */

static volatile float *inst_on(int b) { return b < DSP_BLOCKS ? base_on[b] : &x_on[b - DSP_BLOCKS]; }
static int inst_in(int b) { return chain_pos[b] >= -0.5f; }
static int x_ntypes(int kind) { return kind == 1 ? OD_TYPES : kind == 4 ? EQ_TYPES : kind == 5 ? MOD_N : kind == 6 ? DLY_N : kind == 8 ? DSP_WAH_MODELS : kind == 9 ? 1 : REV_N; }

/* v60e: the Wah block (kind 8: only the extra instance DSP_WAH, no main block): its rows point at its own values */
LABELS2(wah_label, "Classic", "Vintage", "Vocal", "Wide", "Bass")
static const struct ui_param wah_rows[] = {
    {"Model", &x_type[DSP_WAH], 0, DSP_WAH_MODELS - 1, 1, UI_LIST, 0, wah_label},
    {"Position", &xk[DSP_WAH][0], 0, 1, 0.02f, UI_PCT, 0, 0},
    {"Mix", &xk[DSP_WAH][1], 0, 1, 0.02f, UI_PCT, 0, 0},
    {"Level", &xk[DSP_WAH][2], -24, 12, 1, UI_DB, 0, 0},
};
#define WAH_COLOR RGB565(240, 200, 60)
/* build 83: the Split (kind 9): on / off, and the Merge: each row's level and place, left to right */
static const struct ui_param split_rows[] = {
    {"Level A", &xk[DSP_SPLIT][0], -60, 12, 1, UI_DB, 0, 0},
    {"Pan A", &xk[DSP_SPLIT][2], -1, 1, 0.05f, UI_PAN, 0, 0},
    {"Level B", &xk[DSP_SPLIT][1], -60, 12, 1, UI_DB, 0, 0},
    {"Pan B", &xk[DSP_SPLIT][3], -1, 1, 0.05f, UI_PAN, 0, 0},
};
static const struct ui_param *split_var(uint8_t *n) { *n = (uint8_t)(sizeof split_rows / sizeof split_rows[0]); return split_rows; }
#define SPLIT_COLOR RGB565(150, 200, 210)
/* a block page's last rows (ui_chain.extra): Path (the chain has a Split: Main, Row A, Row B) and, on blocks that can
 * play stereo while the output is Stereo, Output (Stereo / Mono) */
LABELS2(path_label, "Main", "Row A", "Row B")
LABELS2(stm_label, "Stereo", "Mono")
static SDRAM_KEYS struct ui_param xtra[2];
static int st_capable(int b)                               /* Mod, Delay, Reverb; OD/FX only with an installed module */
{
    if (!mono_ok(b)) return 0;
    if (DSP_KIND(b) != 1) return 1;
    int tv = b < DSP_BLOCKS ? 0 : tv_of_x(b - DSP_BLOCKS);  /* (fxtypes.h: the main OD/FX is 0) */
    return tv >= 0 && tv_val(tv) >= (int32_t)OSFX_NUM_BASE;
}
static const struct ui_param *chain_extra(int b, uint8_t *n)
{
    int k = 0;
    if (b >= 0 && b < NINST && inst_in(b) && chain_free > 0.5f && inst_in(SPLIT_I) && row_ok(b))
        xtra[k++] = (struct ui_param){"Path", &chain_row[b], 0, 2, 1, UI_LIST, 0, path_label};
    if (b >= 0 && b < NINST && st_capable(b) && s_out_stereo > 0.5f)
        xtra[k++] = (struct ui_param){"Output", &st_mono[b], 0, 1, 1, UI_LIST, 0, stm_label};
    *n = (uint8_t)k;
    return xtra;
}

/* the rows of kind's type t (blocks.h) */
static const struct ui_param *kind_rows(int kind, int t, uint8_t *n)
{
    switch (kind) {
    case 1: return od_rows(t, n);
    case 4: return eq_rows(t, n);
    case 5: return mod_rows(t, n);
    case 6: return dly_rows(t, n);
    case 8: *n = (uint8_t)(sizeof wah_rows / sizeof wah_rows[0]); return wah_rows;
    case 9: return split_var(n);
    default: return rev_rows(t, n);
    }
}
/* a main block's control -> a copy's slot in xk (-1: none for copies: the EQ's Preset row). The knob arrays are
 * [type][knob]: a knob's slot is its column. */
#define IN_ARR(a, v) ((v) >= (const volatile float *)(a) && (v) < (const volatile float *)(a) + sizeof (a) / sizeof (float))
#define COL(a, v) ((int)((v) - &(a)[0][0]) % (int)(sizeof (a)[0] / sizeof (float)))
static int xslot(int kind, const volatile float *v)
{
    switch (kind) {
    case 1:
        if (v == &drive) return 0;
        if (v == &tone) return 1;
        if (v == &mix) return 2;
        return IN_ARR(od_k, v) ? COL(od_k, v) : -1;
    case 4:
        if (IN_ARR(eq_par, v)) return (int)(v - eq_par);
        if (IN_ARR(eq_g6, v)) return (int)(v - eq_g6);
        if (IN_ARR(eq_g10, v)) return (int)(v - eq_g10);
        return -1;
    case 5: return IN_ARR(mod_kv, v) ? COL(mod_kv, v) : -1;
    case 6:
        if (v == &delay_time) return 4;
        if (v == &delay_note) return 5;
        if (v == &delay_sync) return 6;                    /* build 86 */
        return IN_ARR(dly_kv, v) ? COL(dly_kv, v) : -1;
    case 8: return IN_ARR(xk[DSP_WAH], v) ? (int)(v - &xk[DSP_WAH][0]) : -1;
    default: return IN_ARR(rev_kv, v) ? COL(rev_kv, v) : -1;
    }
}
static int x_t(int i) { int t = (int)(x_type[i] + 0.5f), n = x_ntypes(DSP_XKIND(i)); return t >= 0 && t < n ? t : 0; }
/* build 139: the second Amp's and Cab's pages: the first's rows, on their own values (main.c x_type, xk). The Cab's
 * Length lists every length (the first's hides those its IR is shorter than). */
static const char *amp2_model_label(int g) { return pk_model_label(&pk_nam2, g); }
static const char *amp2_var_label(int v) { return pk_variant_label(&pk_nam2, v); }
static const char *cab2_model_label(int g) { return pk_model_label(&pk_ir2, g); }
static const char *cab2_var_label(int v) { return pk_variant_label(&pk_ir2, v); }
static const struct ui_param amp2_params[] = {
    {"Engine", &xk[DSP_AMP2][2], 0, 1, 1, UI_LIST, 0, amp_mode_label},   /* (shown when its model has a fitted filter) */
    {"Input", &xk[DSP_AMP2][0], -24, 24, 1, UI_DB, 0, 0},
    {"Output", &xk[DSP_AMP2][1], -36, 12, 1, UI_DB, 0, 0},
};
static const struct ui_param cab2_params[] = {
    {"Length", &xk[DSP_CAB2][3], 0, CAB_LENS - 1, 1, UI_LIST, 0, cab_len_label},
    {"Level", &xk[DSP_CAB2][0], -24, 12, 1, UI_DB, 0, 0},
    {"Low cut", &xk[DSP_CAB2][1], 20, 1000, 0.06f, UI_LCUT, 0, 0},
    {"High cut", &xk[DSP_CAB2][2], 1000, 20000, 0.06f, UI_HCUT, 0, 0},
};
static struct ui_param amp2_rows[7], cab2_rows[6];
static const struct ui_param *amp2_variant(uint8_t *n)
{
    int e = !light_loaded_at(1);
    pk_rows(&pk_nam2, amp2_rows, "Model", amp2_model_label, amp2_var_label, amp2_params + e, 3 - e, n);
    return lv_rows(amp2_rows, n, 1);                       /* (#98) */
}
static const struct ui_param *cab2_variant(uint8_t *n)
{
    return pk_rows(&pk_ir2, cab2_rows, "IR", cab2_model_label, cab2_var_label, cab2_params, 4, n);
}
/* copy i's rows: its type's rows, pointed at its own values */
static SDRAM_KEYS struct ui_param xrows[DSP_NX][20];   /* (DTCM is full) */
static const struct ui_param *x_rows(int i, uint8_t *n)
{
    int kind = DSP_XKIND(i), r = 0;
    if (kind == 2) return amp2_variant(n);                 /* build 139: the second Amp, Cab (blocks.h) */
    if (kind == 3) return cab2_variant(n);
    if (kind == 1 || (kind >= 5 && kind <= 7)) return tv_page(tv_of_x(i), n);   /* v77: (fxtypes.h) */
    uint8_t m;
    const struct ui_param *src = kind_rows(kind, x_t(i), &m);
    xrows[i][r] = src[0];
    xrows[i][r++].v = &x_type[i];
    for (int j = 1; j < m && r < 20; j++) {
        int sl = xslot(kind, src[j].v);
        if (sl < 0) continue;
        xrows[i][r] = src[j];
        xrows[i][r++].v = &xk[i][sl];
    }
    *n = (uint8_t)r;
    return xrows[i];
}
#define XV(i) static const struct ui_param *xv##i(uint8_t *n) { return x_rows(i, n); }
XV(0) XV(1) XV(2) XV(3) XV(4) XV(5) XV(6) XV(7) XV(8) XV(9) XV(11) XV(12)
static const struct ui_param *(*const xvar[DSP_NX])(uint8_t *) = {xv0, xv1, xv2, xv3, xv4, xv5, xv6, xv7, xv8, xv9,
                                                                  split_var, xv11, xv12};
/* the EQ copies' curves */
static void xeq_resp(int i, const float *hz, int n, float *db)
{
    float k[EQ_K];
    int t = x_t(i), m = t == EQT_G6 ? 7 : t == EQT_G10 ? 11 : EQ_K;
    for (int j = 0; j < EQ_K; j++) k[j] = j < m ? xk[i][j] : 0.0f;
    eqd_response(t, k, 48000.0f, hz, n, db);
}
static int xeq_band(int i, int b, float *hz, uint8_t *p0, uint8_t *p1)
{
    static const float f6[6] = {100, 220, 500, 1200, 2500, 6400}, f10[10] = {31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    int t = x_t(i);
    if (t == EQT_PARAM) return par_band(b, xk[i], 1, hz, p0, p1);   /* (after Type: no Preset row) */
    if (b < 0 || b >= (t == EQT_G6 ? 6 : 10)) return 0;
    *hz = t == EQT_G6 ? f6[b] : f10[b];
    *p0 = *p1 = (uint8_t)(b + 1);
    return 1;
}
static void xeq2_resp(const float *hz, int n, float *db) { xeq_resp(2, hz, n, db); }
static void xeq3_resp(const float *hz, int n, float *db) { xeq_resp(3, hz, n, db); }
static int xeq2_band(int b, float *hz, uint8_t *p0, uint8_t *p1) { return xeq_band(2, b, hz, p0, p1); }
static int xeq3_band(int b, float *hz, uint8_t *p0, uint8_t *p1) { return xeq_band(3, b, hz, p0, p1); }
static const struct ui_curve xeq_curve[2] = {{xeq2_resp, xeq2_band}, {xeq3_resp, xeq3_band}};

/* a copy's controls at its type's defaults (the main block's, for that type) */
static int keys_ready;                                     /* key_default holds the defaults */
static void x_defaults(int i)
{
    int kind = DSP_XKIND(i);
    if (kind == 2) { xk[i][0] = 0; xk[i][1] = 0; xk[i][2] = 0; return; }   /* build 139: the second Amp: 0 dB, Native */
    if (kind == 3) { xk[i][0] = 0; xk[i][1] = EQ_LCUT_OFF; xk[i][2] = EQ_HCUT_OFF; xk[i][3] = 0; return; }   /* Cab: 0 dB,
                                                              no cuts, Full */
    int tv = tv_of_x(i);
    if (tv >= 0 && tv_val(tv) >= (int32_t)OSFX_NUM_BASE) { tv_defaults(tv); return; }   /* v77: an installed module */
    uint8_t m;
    const struct ui_param *src = kind_rows(kind, x_t(i), &m);
    for (int j = 1; j < m; j++) {
        int sl = xslot(kind, src[j].v), k = keys_ready ? ctl_key_of((volatile float *)src[j].v) : -1;
        if (sl >= 0) xk[i][sl] = k >= 0 ? key_default[k] : *src[j].v;
    }
}
static float x_seen[DSP_NX];
static void x_sync(void)
{
    for (int i = 0; i < DSP_NX; i++) x_seen[i] = x_type[i];
    for (int b = 0; b < NINST; b++) row_was[b] = chain_row[b];   /* build 83: (a load: the rows as saved, in order) */
    tv_knobs_sync();                                       /* (v77: the main blocks' too) */
}
__attribute__((noipa)) static void x_init(void)            /* at start-up, before key_default is taken */
{
    for (int i = 0; i < DSP_NX; i++) {
        x_on[i] = 0; x_type[i] = 0;
        for (int j = 0; j < DSP_XK; j++) xk[i][j] = 0;
        x_defaults(i);
    }
    xk[DSP_WAH][0] = 0.5f; xk[DSP_WAH][1] = 1.0f;          /* v60e: the Wah: half way, all wet, 0 dB */
    xk[DSP_SPLIT][2] = -1.0f; xk[DSP_SPLIT][3] = 1.0f;     /* build 83: the Merge: A left, B right, both 0 dB */
    x_sync();
}
/* build 156: a control's default, for a double press on it (ui.c, ui_set_default_hook): an installed module's knob:
 * the module's; a copy's: its type's (as x_defaults, x_init); a preset key: its start-up value. 0: none */
__attribute__((noipa)) static int ctl_default(const volatile float *v, float *o)
{
    if (v == &amp_nz[0] || v == &amp_nz[1]) { *o = 0.0f; return 1; }   /* (#98: Normalize: the file's level) */
    for (int i = 0; i < TV_N; i++) {
        const struct fxreg *g = fxreg_find(tv_kind[i], tv_val(i));
        if (!g || g->where != FXR_INSTALLED || tv_val(i) < (int32_t)OSFX_NUM_BASE) continue;
        volatile float *kv = tv_knob(i);
        if (v >= kv && v < kv + g->nknobs) { *o = g->knob[v - kv].def; return 1; }
    }
    if (IN_ARR(xk, v)) {
        int i = (int)(v - &xk[0][0]) / DSP_XK, sl = COL(xk, v), kind = DSP_XKIND(i);
        if (i == DSP_WAH) { *o = sl == 0 ? 0.5f : sl == 1 ? 1.0f : 0.0f; return 1; }
        if (i == DSP_SPLIT) { *o = sl == 2 ? -1.0f : sl == 3 ? 1.0f : 0.0f; return 1; }
        if (kind == 2) { *o = 0; return 1; }
        if (kind == 3) { *o = sl == 1 ? EQ_LCUT_OFF : sl == 2 ? EQ_HCUT_OFF : 0.0f; return 1; }
        uint8_t m;
        const struct ui_param *src = kind_rows(kind, x_t(i), &m);
        for (int j = 1; j < m; j++)
            if (xslot(kind, src[j].v) == sl) {
                int k = ctl_key_of((volatile float *)src[j].v);
                if (k < 0) return 0;
                *o = key_default[k];
                return 1;
            }
        return 0;
    }
    int k = keys_ready ? ctl_key_of((volatile float *)v) : -1;
    if (k < 0) return 0;
    *o = key_default[k];
    return 1;
}
__attribute__((noipa)) static void x_poll(void)            /* a copy's type changed here (not by a load): its defaults */
{
    tv_knobs_poll();                                       /* v77: (a main block's: an installed module's) */
    for (int i = 0; i < DSP_NX; i++)
        if (x_type[i] != x_seen[i]) {
            x_seen[i] = x_type[i];
            if (i != DSP_WAH && i != DSP_SPLIT && i != DSP_AMP2 && i != DSP_CAB2) x_defaults(i);   /* (the Wah's controls
                                                              are its own, whatever the model; the second Amp's and
                                                              Cab's "type" is their model / IR) */
        }
}

/* names: "Delay", or "Delay 1", "Delay 2" while there are more than one in the chain (by instance order) */
static SDRAM_KEYS char inst_nm[NINST][12], inst_ab[NINST][8];
static SDRAM_KEYS struct ui_block ublk[NINST];
static int inst_num(int b)                                  /* the number in b's name (0: none); build 115: also
                                                              the Stomp jobs' (fs_target) */
{
    int kind = DSP_KIND(b), cnt = 0, rank = 1;
    if (kind >= DSP_BLOCKS) return 0;
    for (int i = 0; i < NINST; i++)
        if (DSP_KIND(i) == kind && inst_in(i)) { cnt++; if (i < b) rank++; }
    if (!(cnt > 1 || b >= DSP_BLOCKS)) return 0;
    if (!(cnt > 1 && inst_in(b))) {                         /* (out of the chain: its place among its kind's) */
        rank = 1;
        for (int i = 0; i < b; i++) rank += DSP_KIND(i) == kind;
    }
    return rank;
}
static void names_update(void)
{
    for (int b = 0; b < NINST; b++) {
        int kind = DSP_KIND(b), n = inst_num(b);
        const char *nm = kind < DSP_BLOCKS ? blocks[kind].name : kind == 9 ? "Split" : "Wah";
        const char *ab = kind < DSP_BLOCKS && blocks[kind].abbr ? blocks[kind].abbr : nm;
        char *o = put(inst_nm[b], nm), *q = put(inst_ab[b], ab);
        if (n) { *o++ = ' '; fmt_u(o, (uint32_t)n); *q++ = ' '; fmt_u(q, (uint32_t)n); }
    }
}
__attribute__((noipa)) static void ublk_build(void)
{
    for (int b = 0; b < DSP_BLOCKS; b++) { ublk[b] = blocks[b]; ublk[b].name = inst_nm[b]; ublk[b].abbr = inst_ab[b]; }
    for (int i = 0; i < DSP_NX; i++) {
        int kind = DSP_XKIND(i), w = kind >= DSP_BLOCKS;    /* (v60e: the Wah is no copy: kind 0, its own colour) */
        uint16_t col = kind == 9 ? SPLIT_COLOR : w ? WAH_COLOR : blocks[kind].color;
        ublk[DSP_BLOCKS + i] = (struct ui_block){inst_nm[DSP_BLOCKS + i], &x_on[i], 0, 0, col,
                                                 inst_ab[DSP_BLOCKS + i], xvar[i], kind == 4 ? &xeq_curve[i - 2] : 0, 0,
                                                 (uint8_t)(w ? 0 : kind + 1),
                                                 (uint8_t)(kind == 9 ? UI_IC_SPLIT : w ? UI_IC_WAH : 0)};   /* (#79) */
    }
    names_update();
}

/* ---- adding, removing, converting --------------------------------------------------------------------------- */
#define NKIND (DSP_BLOCKS + 2)                              /* v60e: + the Wah (kind 8); build 83: the Split (9) */
static const char *const kind_name[NKIND] = {"Gate", "OD/FX", "Amp", "Cab", "EQ", "Mod", "Delay", "Reverb", "Wah", "Split"};
static int kind_max(int kind) { int n = 0; for (int b = 0; b < NINST; b++) n += DSP_KIND(b) == kind; return n; }
static int kind_count(int kind) { int n = 0; for (int b = 0; b < NINST; b++) n += DSP_KIND(b) == kind && inst_in(b); return n; }
static int chain_count(void) { int n = 0; for (int b = 0; b < NINST; b++) n += inst_in(b); return n; }
static volatile float add_req = -1;                        /* Home's Add list: the kind picked (-1: none) */
static const char *add_label(int k)                        /* "Delay", "Delay (2 of 3)", "Amp (in the chain)" */
{
    if (k < 0 || k >= NKIND) return "?";
    int n = kind_count(k), m = kind_max(k);
    if (!n) return kind_name[k];
    char *b = lab_buf(), *o = put(b, kind_name[k]);
    if (m == 1) { put(o, " (in the chain)"); return b; }
    o = put(o, " ("); o = fmt_u(o, (uint32_t)n); o = put(o, " of "); o = fmt_u(o, (uint32_t)m); put(o, ")");
    return b;
}
static const struct ui_param add_param = {"Add a block", &add_req, 0, NKIND - 1, 1, UI_LIST, 0, add_label};
/* where: 0 at the end, 1 at the start; build 83: 2 / 3 at the end of the Split's row A / B */
_Static_assert(DSP_CHAIN == 12 && ROW_MAX == 4, "chain_add's messages say 12 and 4 blocks");
__attribute__((noipa)) static int chain_add(int kind, int where)   /* the block added (on), or -1 */
{
    if (kind < 0 || kind >= NKIND) return -1;
    if (chain_free < 0.5f) { ui_message("A fixed chain has every block", ""); return -1; }
    int n = chain_count(), row = where == 2 ? 1 : where == 3 ? 2 : 0, first = where == 1;
    if (n >= DSP_CHAIN) { ui_message("The chain is full (12 blocks)", ""); return -1; }
    if (row && (kind == 0 || kind == 9)) {                  /* (build 139: the Amps and Cabs can) */
        char m[40]; put(put(m, kind_name[kind]), ": not in a Split's rows");
        ui_message(m, "");
        return -1;
    }
    if (row && !inst_in(SPLIT_I)) return -1;
    if (row) {
        int c = 0;
        for (int b = 0; b < NINST; b++) c += inst_in(b) && (int)(chain_row[b] + 0.5f) == row;
        if (c >= ROW_MAX) { ui_message(row == 1 ? "Row A is full (4 blocks)" : "Row B is full (4 blocks)", ""); return -1; }
    }
    int b = kind < DSP_BLOCKS && !inst_in(kind) ? kind : -1;   /* (v60e: the Wah has no main block) */
    for (int i = 0; b < 0 && i < DSP_NX; i++) if (DSP_XKIND(i) == kind && !inst_in(DSP_BLOCKS + i)) b = DSP_BLOCKS + i;
    if (b < 0) {
        char m[40], *o = put(m, kind_name[kind]);
        if (kind_max(kind) == 1) put(o, ": only one in a chain");
        else { o = put(o, ": "); o = fmt_u(o, (uint32_t)kind_max(kind)); put(o, " already"); }
        ui_message(m, "");
        return -1;
    }
    chain_pos[b] = first ? -0.25f : (float)n;               /* (-0.25: sorts first, still in) */
    chain_row[b] = (float)row;                              /* (row_was: 0, so its row's end) */
    st_mono[b] = 0.0f;
    *inst_on(b) = 1.0f;
    if (b == 2) amp_mode = s_def_amp;                       /* v73: Settings > Amp and Cab */
    if (b == 3) cab_len = s_def_cab;
    if (b == AMP2_I || b == CAB2_I) {                       /* build 139: the second Amp / Cab: the first's model / IR */
        int i = b - DSP_X0;
        x_defaults(i);
        x_type[i] = b == AMP2_I ? amp_model : cab_ir;
        x_seen[i] = x_type[i];
        if (b == AMP2_I) xk[i][2] = s_def_amp; else xk[i][3] = s_def_cab;
    }
    chain_normalize();
    names_update();
    ui_message(inst_nm[b], " added");
    return b;
}
__attribute__((noipa)) static void chain_remove(int b)
{
    if (b < 0 || b >= NINST || chain_free < 0.5f || !inst_in(b)) return;
    char m[24];
    put(m, inst_nm[b]);
    chain_pos[b] = -1.0f;
    chain_row[b] = 0.0f;
    chain_normalize();
    names_update();
    ui_message(m, " removed");
}
/* Settings > Chain: fixed -> free keeps the blocks that are on, in order; free -> fixed brings back the eight (the
 * ones that weren't in it at the end, off) and drops the copies */
__attribute__((noipa)) static const char *act_chain(int k)
{
    if (!k) return chain_free > 0.5f ? "Free" : "Fixed";
    if (chain_free < 0.5f) {
        for (int b = 0; b < DSP_BLOCKS; b++) if (*base_on[b] < 0.5f) chain_pos[b] = -1.0f;
        if (x_on[DSP_WAH] < 0.5f) chain_pos[WAH_I] = -1.0f;   /* (v60e: the Wah too, if it was on) */
        chain_free = 1.0f;
        chain_normalize();
        names_update();
        return "Free chain: the blocks that were on";
    }
    int dropped = 0;
    for (int b = DSP_BLOCKS; b < NINST; b++) dropped += inst_in(b) && !(b == WAH_I && s_wah_fixed > 0.5f);
    for (int b = 0; b < DSP_BLOCKS; b++) if (!inst_in(b)) { chain_pos[b] = (float)(50 + b); *base_on[b] = 0.0f; }
    if (!inst_in(WAH_I)) x_on[DSP_WAH] = 0.0f;             /* (v60e: a Wah that wasn't in it: first, off) */
    chain_free = 0.0f;
    chain_normalize();
    names_update();
    return dropped ? "Fixed chain (copies removed)" : "Fixed chain";
}
__attribute__((noipa)) static const char *act_chain_clear(int k)
{
    if (!k) return "";
    if (chain_free < 0.5f) return "Make the chain free first";
    for (int b = 0; b < NINST; b++) chain_pos[b] = -1.0f;
    chain_normalize();
    names_update();
    return "The chain is empty: Home > + Add";
}

static void chain_remove_cb(int b) { chain_remove(b); }
/* every main-loop pass: the chain's mode and names to the UI, an Add picked, a copy's new type, the guard's message */
static int chain_seen = -1;
__attribute__((noipa)) static void chain_poll(void)
{
    int fr = chain_free > 0.5f;
    uint32_t u = (uint32_t)fr | (uint32_t)chain_len << 1;  /* (v59h: unsigned: no signed overflow) */
    for (int k = 0; k < chain_len; k++) u = u * 31u + (uint32_t)chain_list[k];
    int sig = (int)(u & 0x7FFFFFFFu);
    if (sig != chain_seen) {
        chain_seen = sig;
        names_update();
        struct ui_chain c = {(uint8_t)fr, DSP_CHAIN, &add_param, chain_remove_cb, chain_row, SPLIT_I, chain_extra};
        ui_set_chain_mode(&c);
    }
    if (add_req >= 0.0f) {
        int k = (int)(add_req + 0.5f);
        add_req = -1.0f;
        int w = ui_add_where();                            /* v59b: the + before (0) or after (1) the chain; build 83: */
        int b = chain_add(k, w == 0 ? 1 : w == 1 ? 0 : w);  /* a row's (2, 3) */
        if (b >= 0) ui_select(b);
    }
    x_poll();
    if (ovl_veto) {
        int b = ovl_veto - 1;
        ovl_veto = 0;
        char m[48], *o = put(m, b >= 0 && b < NINST ? inst_nm[b] : "Block");
        o = put(o, ": kept off, the DSP would be at ");
        o = fmt_u(o, (uint32_t)ovl_veto_pct);
        put(o, " %");
        ui_message(m, "");
    }
}

/* USB: chain [free|fixed|clear|empty] [names]: read or set the order (the names: chain_name, in order) */
UI_COLD static char *chain_usb(char *o, const char *q)    /* (only the USB command line calls it: in flash, as it) */
{
    while (*q == ' ') q++;
    if (word(q, "free") || word(q, "fixed")) {         /* v58: convert (as Settings > Chain) */
        if ((q[1] == 'r') != (chain_free > 0.5f)) act_chain(1);
        q = "";
    } else if (word(q, "clear")) { act_chain_clear(1); q = ""; }
    else if (word(q, "empty") && chain_free > 0.5f) {  /* (the same, as a list) */
        for (int b = 0; b < NINST; b++) chain_pos[b] = -1.0f;
        chain_normalize(); names_update(); q = "";
    }
    int8_t ord[NINST];
    int wah = 0;                                       /* v60f: a fixed chain holding the Wah: it may be named */
    if (chain_free < 0.5f) for (int k = 0; k < chain_len; k++) wah |= chain_list[k] == WAH_I;
    int n = 0, max = chain_free > 0.5f ? DSP_CHAIN : DSP_BLOCKS + wah, lim = chain_free > 0.5f || wah ? NINST : DSP_BLOCKS;
    uint32_t seen = 0;
    while (n >= 0 && *q) {
        while (*q == ' ' || *q == ',') q++;
        if (!*q) break;
        int b = -1;
        for (int k = 0; k < lim && b < 0; k++) {
            const char *a = chain_name[k], *t = q;
            while (*a && *a == *t) { a++; t++; }
            if (!*a && (*t == 0 || *t == ' ' || *t == ',')) { b = k; q = t; }
        }
        if (b < 0 || n >= max || (seen >> b & 1u) || (chain_free < 0.5f && b >= DSP_BLOCKS && b != WAH_I)) n = -1;
        else { seen |= 1u << b; ord[n++] = (int8_t)b; }
    }
    int named = (int)(seen >> WAH_I & 1u);
    if (n < 0 || (chain_free < 0.5f && n != 0 && n != DSP_BLOCKS + named)) {
        o = put(o, chain_free > 0.5f ? "err chain: up to 12 different blocks (gate drive amp cab eq mod delay rev, drive2 drive3 eq2 eq3 mod2 mod3 delay2 delay3 rev2, wah, split, amp2 cab2)"
                   : wah ? "err chain: all 8 of gate drive amp cab eq mod delay rev, once each (and wah, if you like)"
                         : "err chain: all 8 of gate drive amp cab eq mod delay rev, once each");
        return o;
    }
    if (n) {
        if (chain_free > 0.5f) for (int b = 0; b < NINST; b++) if (!(seen >> b & 1u)) chain_pos[b] = -1.0f;
        int wk = -1;                                   /* v60f: the eight alone: the Wah keeps its place */
        if (wah && !named) for (int k = 0; k < chain_len; k++) if (chain_list[k] == WAH_I) wk = k;
        for (int k = 0, p = 0; k < n; k++, p++) { if (p == wk) p++; chain_pos[ord[k]] = (float)p; }
        if (wk >= 0) chain_pos[WAH_I] = (float)wk;
        chain_normalize();
        names_update();
    }
    o = put(o, n ? "ok chain " : "chain ");
    o = put(o, chain_free > 0.5f ? "free" : "fixed");
    for (int k = 0; k < chain_len; k++) { *o++ = k ? ',' : ' '; o = put(o, chain_name[chain_list[k]]); }
    return o;
}
