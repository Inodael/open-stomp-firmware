#include "ui.h"
#include "lcd.h"

/* ---- themes ------------------------------------------------------------------------------------ */
#define C565(r, g, b) RGB565(r, g, b)
const struct ui_theme ui_themes[UI_THEMES] = {
    {"Midnight", C565(12, 14, 18), C565(26, 30, 37), C565(44, 50, 62), C565(255, 176, 48), C565(236, 236, 236),
     C565(150, 156, 168), C565(80, 85, 96), C565(20, 23, 29), {0}},
    {"Graphite", C565(14, 14, 14), C565(32, 32, 32), C565(56, 56, 56), C565(240, 240, 240), C565(236, 236, 236),
     C565(150, 150, 150), C565(84, 84, 84), C565(24, 24, 24), {0}},
    {"Ocean", C565(6, 12, 22), C565(16, 30, 48), C565(28, 50, 80), C565(70, 200, 255), C565(228, 238, 250),
     C565(128, 156, 186), C565(62, 82, 104), C565(12, 22, 36), {0}},
    {"Forest", C565(8, 14, 10), C565(20, 34, 26), C565(34, 56, 42), C565(150, 220, 90), C565(232, 240, 230),
     C565(136, 156, 136), C565(66, 84, 70), C565(14, 24, 18), {0}},
    {"Ember", C565(16, 9, 7), C565(38, 21, 17), C565(64, 34, 26), C565(255, 112, 52), C565(246, 232, 224),
     C565(176, 136, 120), C565(96, 66, 56), C565(26, 15, 12), {0}},
    {"Violet", C565(12, 9, 20), C565(30, 23, 46), C565(52, 38, 78), C565(220, 126, 255), C565(238, 232, 248),
     C565(156, 140, 180), C565(80, 70, 100), C565(20, 16, 32), {0}},
    {"Amber Terminal", C565(0, 0, 0), C565(26, 18, 0), C565(56, 39, 0), C565(255, 176, 0), C565(255, 196, 80),
     C565(176, 124, 32), C565(92, 66, 16), C565(18, 13, 0),
     {C565(255, 176, 0), C565(255, 150, 0), C565(255, 120, 0), C565(230, 160, 40), C565(255, 200, 80),
      C565(220, 140, 20), C565(255, 210, 120), C565(240, 180, 60)}},
    {"Slate", C565(13, 17, 19), C565(27, 35, 39), C565(44, 58, 64), C565(40, 212, 192), C565(230, 238, 240),
     C565(136, 154, 160), C565(70, 84, 90), C565(19, 25, 29), {0}},
};
static struct ui_theme T = {"Midnight", C565(12, 14, 18), C565(26, 30, 37), C565(44, 50, 62), C565(255, 176, 48),
                            C565(236, 236, 236), C565(150, 156, 168), C565(80, 85, 96), C565(20, 23, 29), {0}};
#define BG     T.bg
#define PANEL  T.panel
#define SEL    T.sel
#define ACCENT T.accent
#define TEXT   T.text
#define DIM    T.dim
#define OFF    T.off
#define TRACK  T.track
#define RED     RGB565(255, 70, 60)
#define GREEN   RGB565(80, 200, 120)
#define USBBLUE RGB565(96, 170, 255)
#define BOLT    RGB565(255, 214, 64)

/* ---- layout (320 x 240) ------------------------------------------------------------------------ */
#define ST_H      19            /* status bar */
#define NAME_Y    22            /* Home: the preset name, font_huge's line (54) */
#define NAME_H    54
#define TILE_X    6             /* Home: the chain, 2 x 4 tiles in chain order */
#define TILE_Y    89            /* (build 112: 86; room for the preset's meter above the tiles) */
#define TILE_H    52
#define TILE_GAP  4
#define LINK_GAP  8             /* v59: the gaps between the tiles, wide enough for the order line */
#define TILE_W    ((LCD_W - 2 * TILE_X - 3 * TILE_GAP) / 4)
#define BAR_Y     210           /* Home: footswitch targets / messages; elsewhere messages */
#define BAR_H     26
#define CARD_Y    22            /* block page: the header card (row 0: on / off) */
#define CARD_H    42
#define ROW_Y     68            /* block page: control rows */
#define ROW_H     29
#define VIS_ROWS  5
#define TITLE_Y   21            /* lists, Name, Settings: a title line */
#define LROW_Y    54
#define LROW_H    30
#define LIST_ROWS 6

#define F_HUGE    (&font_huge)
#define F_BIG     (&font_big)
#define F_TITLE   (&font_title)
#define F_BODY    (&font_body)
#define F_SMALL   (&font_small)

static struct ui_block BB[UI_MAXB + 1];   /* the chain's blocks (a copy), then [XP]: a page opened from Settings (global EQ) */
static const struct ui_block *B = BB;
static int NB;                  /* the module buttons' blocks (footswitch jobs count these) */
static int NI;                  /* v58: all the blocks (the eight and the copies) */
#define XP NI                   /* the page opened from Settings or a page button */
#define SEL_ADD UI_MAXB         /* v58: Home's Add tile (as sel): after the chain */
#define SEL_ADD0 (UI_MAXB + 1)  /* v59b: the "+" before the chain */
#define ADD0_W  18              /* v59b: its column, left of the tiles */
#define SEL_ADDA (UI_MAXB + 2)  /* build 83: the Split view: row A's "+", row B's, the back arrow (left) */
#define SEL_ADDB (UI_MAXB + 3)
#define SEL_BACK (UI_MAXB + 4)
#define SV_MAX  4               /* (blocks in a row: main.c ROW_MAX) */
static int sv;                  /* build 83: Home shows the Split view (its two rows) */
static int cv;
/* #79: the hidden knob's turns on the Performance Home: the preset shown, not loaded yet (-1: none), and the
 * ui_refresh calls (50 ms each) left until it loads: it loads once the knob rests (PH_REST), not every one it passes */
#define PH_REST 6
static int ph_pend = -1, ph_wait;                   /* #79: the chain view shows (the Performance Home's strip was pressed) */
static int add_where;           /* v59b: the Add list was opened from the "+" before (0) or after (1) the chain */
static struct ui_chain CH;
static int page = -1;           /* -1 = home, else block index (NB: the Settings page, xret: its group) */
static int xret;                 /* 1 + the Settings group the page was opened from (0: the home); -1: opened by its button (HOME: Home) */
static int sel;                 /* home: block; page: row (0 = the header card when the block has on/off) */
static int editing, rtop;
static int need_full = 1;

#define MODE_LOAD 1
#define MODE_SAVE 2
#define MODE_NAME 3             /* naming the preset about to be saved */
#define MODE_MOVE 4             /* Home, moving block sel along the chain */
#define MODE_SETTINGS 5         /* the Settings page (SYS) */
#define MODE_PICK 6             /* a list setting (model, IR, type, Settings lists) as a list: hold the edit knob on it */
#define NAME_LEN  23            /* presets.h PRESET_NAME - 1 */
#define NCELL     13            /* Name page: one cell per character */
#define NCELL_X   ((LCD_W - NAME_LEN * NCELL) / 2)
#define NAME_CELL_Y 90
static const struct ui_presets *P;
static int mode;
static int lsel, ltop;
static int on_preset = 1;        /* Home: 1 the preset name is selected (press: preset list), 2 the scenes (v43), 3 picking
                                    a scene with the knob, 4 the Preset page's gear (v59), 5 the menu icon (v62), 6 the
                                    strip (#79), 7 Settings, 8 Save (the Tiny's Performance Home, UI_KO_BTNS); 0 a block */
static int scene_sel;            /* (picking: the scene asked for, 0..3) */
static volatile float *POS;      /* chain positions by block (NULL: blocks.h order) */
static char nbuf[NAME_LEN + 1];  /* Name page: the name, space padded */
static int ncur, nslot;
static const char charset[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.'&+/#()!";
static const struct ui_group *G;  /* Settings: the groups */
static const struct ui_group *PG, *Gsv;   /* v59: the Preset page (the gear on Home), Settings' groups while it shows */
static int PGn = 1;                       /* build 122: its groups (0 the page; the rest: pages its rows open) */
static const struct ui_group *MG;         /* v62: the menu (knob only: Home's menu icon / a hold on Home) */
static int ppage, NGsv;                   /* ppage: 1 the Preset page shows, 2 the menu (v62) */
static void pp_end(void);
static int ph_cur = -2;          /* (the preset it last showed: another, the knob hides again) */
#define PH_NUM_Y   34            /* the number (F_TITLE) */
#define PH_NAME_Y  64            /* the name's box (the outline), PH_NAME_H high */
#define PH_NAME_H  56
#define PH_SCN_Y   126           /* the scene line (F_BODY) */
#define PH_TOP_Y   (ST_H + 3)    /* the gear, the scenes */
#define PH_STRIP_Y 158           /* the chain strip */
#define PH_STRIP_H 42
#define PH_STRIP_X 8
#define PH_STRIP_W (LCD_W - 2 * PH_STRIP_X)
#define KO(bit) (PF.knob_only & (bit))           /* v62: knob only (the Tiny Stomp) */
#define MICON() (MG && KO(UI_KO_ICON))           /* Home shows the menu icon */
#define HBTNS() (KO(UI_KO_BTNS) != 0)            /* the Performance Home shows Settings and Save, top left */
static int NG, sgrp = -1, ssel, stop, sedit;   /* sgrp -1: the group list; stop: the first row shown */
static int8_t sstk_g[6], sstk_s[6], sstk_t[6];  /* build 104: the groups above this one (HOME goes back to their row) */
static int sdep;
static int pick_ret;                     /* (the picker's: below) */
static int (*INFO)(int i, char *label, char *value);
static struct ui_prefs PF = {0, 0, 1, 1, 0, 30, 1, 1, 0, 0, 1, {0, 1}, 0, 0, 0, 0, 0, 0, 0, 0, {0, 0}, {0, 0}, {0, 0}, 0, 0, 0, 0, 0, 0};
/* #79: the Performance Home shows (Home, mode 0); Home's last stop (HOME / Back go no further) */
static int ph(void) { return PF.perf && !cv && !sv && page < 0; }
static int at_last(void) { return !PF.perf || (!cv && !sv); }

static void (*scene_go)(int c);
static struct ui_looper LPU;                               /* v45 */
static struct ui_drums DRU;                                /* v51 */
static int loop_job(int a) { return a == UI_FS_LOOP_A(NB) || a == UI_FS_LOOP_B(NB); }
static struct ui_power pw = {-1, 0, 0, 0, 0, 0, 0, 0};
static int dsp_pct = -1;
static char msg[48];
static int msg_ticks;
static int suspended;            /* another screen (the tuner) has the display: draw nothing, keep state */

/* what each region was last drawn from (a hash): a region is redrawn when its hash changes */
static uint32_t h_status, h_name, h_bar, h_strip, h_tile[UI_MAXB + 5], h_row[32], h_info, h_list, h_curve;
static int h_ntiles;

/* ---- tiny formatting (no libc) ------------------------------------------------------------------ */
static char *put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
static char *put_u(char *o, uint32_t v)
{
    char t[11]; int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *o++ = t[--n];
    *o = 0;
    return o;
}
static char *put_i(char *o, int32_t v) { if (v < 0) { *o++ = '-'; v = -v; } return put_u(o, (uint32_t)v); }
static int iround(float f) { return f >= 0 ? (int)(f + 0.5f) : -(int)(-f + 0.5f); }
static char *put_d1(char *o, int t) { o = put_u(o, (uint32_t)(t / 10)); *o++ = '.'; return put_u(o, (uint32_t)(t % 10)); }   /* t/10, "4.2" */
static void two(char *o, int v)                            /* 07, 42, 100 (presets go to 100) */
{
    if (v >= 100) *o++ = (char)('0' + v / 100 % 10);
    o[0] = (char)('0' + v / 10 % 10); o[1] = (char)('0' + v % 10); o[2] = 0;
}

static uint32_t hs(uint32_t h, const char *s) { while (*s) h = (h ^ (uint8_t)*s++) * 16777619u; return h; }
static uint32_t hu(uint32_t h, uint32_t v) { for (int i = 0; i < 4; i++, v >>= 8) h = (h ^ (v & 255u)) * 16777619u; return h; }
static uint32_t hf(uint32_t h, float f) { union { float f; uint32_t u; } x = {f}; return hu(h, x.u); }
#define H0 2166136261u

const struct ui_param *ui_label_p;
static void lab_cut(char *o, const char *l);
static const char *lab_help(const char *l);
static int s_bottom(void);
static int s_helpbar(void);
static void help_bar(const char *title, const char *t);
static const char *line_of(char *b, const char *t, int w);
static void tick(int x, int y, uint16_t c);
static int (*ISDEF)(volatile float *v, float x);
#define SR_Y      52            /* a Settings group's rows (and a Settings list's): from here */
#define SR_H      27            /* a row (build 105: 23; room above and below its text) */
#define SR_TY     2             /* its contents this far down (as at 23 high, centred) */
#define SR_BX     9             /* build 105: a row's box (selected: filled) from here... (the mockup's margins) */
#define SR_BW     (LCD_W - 2 * SR_BX - 4)   /* ...this wide (the scroll bar right of it) */
#define SR_TX     (SR_BX + 12)  /* its text from here */
#define SR_VR     (SR_BX + SR_BW - 10)  /* its value up to here */
static void sel_box(int y, int h);
static const char *rlab(const struct ui_param *p, int k);   /* (#98: block pages' buttons too) */
static void fmt_value(char *o, const struct ui_param *p, float v)
{
    switch (p->fmt) {
    case UI_TENTH: put_d1(o, iround(v * 100.0f)); break;
    case UI_PCT:   o = put_u(o, (uint32_t)iround(v * 100.0f)); put(o, "%"); break;
    case UI_DB:    o = put_i(o, iround(v)); put(o, " dB"); break;
    case UI_DBOFF:                                         /* build 92: whole dB, Off at the bottom (the Mixer's Guitar) */
        if (v <= p->min + 0.5f) { put(o, "Off"); break; }
        o = put_i(o, iround(v)); put(o, " dB"); break;
    case UI_DBH: {                                         /* build 92: to the half dB ("-2.5 dB", "+3 dB"... "0 dB") */
        int t = iround(v * 2.0f), a = t < 0 ? -t : t;
        if (t < 0) *o++ = '-';
        else if (t > 0) *o++ = '+';
        o = put_u(o, (uint32_t)(a / 2));
        if (a & 1) { *o++ = '.'; *o++ = '5'; }
        put(o, " dB");
        break;
    }
    case UI_MS:    o = put_u(o, (uint32_t)iround(v)); put(o, " ms"); break;
    case UI_HZ:
        if (v < 9.95f) put(put_d1(o, iround(v * 10.0f)), " Hz");
        else if (v < 999.5f) put(put_u(o, (uint32_t)iround(v)), " Hz");
        else put(put_d1(o, iround(v / 100.0f)), " kHz");
        break;
    case UI_ONOFF: if (p->label) { lab_cut(o, p->label(v > 0.5f)); break; } put(o, v > 0.5f ? "On" : "Off"); break;
    case UI_CENT:  o = put_u(o, (uint32_t)iround(v < 0 ? 0 : v)); put(o, " cents"); break;
    case UI_SEMI:  o = put_i(o, iround(v)); put(o, " st"); break;
    case UI_PAN: {                                         /* build 83: L 100 .. C .. R 100 */
        int t = iround(v * 100.0f);
        if (!t) { put(o, "C"); break; }
        *o++ = t < 0 ? 'L' : 'R'; *o++ = ' ';
        put_u(o, (uint32_t)(t < 0 ? -t : t));
        break;
    }
    case UI_NUM: {                                         /* v77: 0.25, 2.50, 12.5, 440 */
        float a = v < 0 ? -v : v;
        int d = a < 9.995f ? 2 : a < 99.95f ? 1 : 0, sc = d == 2 ? 100 : d == 1 ? 10 : 1, t = iround(a * (float)sc);
        if (v < 0 && t) *o++ = '-';
        o = put_u(o, (uint32_t)(t / sc));
        if (d) { *o++ = '.'; if (d == 2 && t % sc < 10) *o++ = '0'; o = put_u(o, (uint32_t)(t % sc)); }
        *o = 0;
        break;
    }
    case UI_Q: {                                           /* 0.71, 1.4, 12.0 */
        int t = iround(v * 100.0f);
        if (t < 100) { *o++ = '0'; *o++ = '.'; two(o, t); }
        else put_d1(o, iround(v * 10.0f));
        break;
    }
    case UI_LCUT: case UI_HCUT:
        if (p->fmt == UI_LCUT ? v <= p->min * 1.0001f : v >= p->max * 0.9999f) { put(o, "Off"); break; }
        { struct ui_param q = *p; q.fmt = UI_HZ; fmt_value(o, &q, v); }
        break;
    case UI_LIST: {
        ui_label_p = p;
        lab_cut(o, p->label ? p->label(iround(v)) : "?");
        break;
    }
    }
}

static int is_on(int b) { return !B[b].on || *B[b].on > 0.5f; }
static void flip(volatile float *v) { *v = *v > 0.5f ? 0.0f : 1.0f; }   /* an on / off value: the other way */
static int kindof(int b) { return B[b].kind ? B[b].kind - 1 : b; }
static uint16_t bcol(int b) { int t = kindof(b); return t < 8 && T.block[t] ? T.block[t] : B[b].color ? B[b].color : ACCENT; }
static float log2_(float x)                               /* ~0.01 accurate: enough for a bar */
{
    union { float f; uint32_t i; } u = {x};
    float e = (float)((int)((u.i >> 23) & 255) - 127);
    u.i = (u.i & 0x7FFFFFu) | 0x3F800000u;
    return e + (-0.34484843f * u.f + 2.02466578f) * u.f - 0.67487759f;
}
static int is_log(int fmt) { return fmt == UI_HZ || fmt == UI_Q || fmt == UI_LCUT || fmt == UI_HCUT; }
static float frac(const struct ui_param *p, float v)
{
    float f = is_log(p->fmt) ? (log2_(v) - log2_(p->min)) / (log2_(p->max) - log2_(p->min)) : (v - p->min) / (p->max - p->min);
    return f < 0 ? 0 : f > 1 ? 1 : f;
}

/* a block's parameters: fixed, or from its variant hook (OD/FX: depends on the type) */
static const struct ui_param *PRM0(int b) { uint8_t n; return B[b].variant ? B[b].variant(&n) : B[b].params; }
static int NP0(int b) { uint8_t n = B[b].n; if (B[b].variant) B[b].variant(&n); return n; }
/* build 83: then the app's rows for it (ui_chain.extra: Path, Output) */
#define PRM_MAX 40
static struct ui_param prm_buf[PRM_MAX] UI_OCRAM;
static const struct ui_param *XR(int b, int *n)
{
    uint8_t m = 0;
    const struct ui_param *x = CH.extra && b >= 0 && b < NI ? CH.extra(b, &m) : 0;
    *n = x ? m : 0;
    return x;
}
static const struct ui_param *PRM(int b)
{
    int nx;
    const struct ui_param *x = XR(b, &nx), *p = PRM0(b);
    if (!nx) return p;
    int n = NP0(b);
    if (n + nx > PRM_MAX) n = PRM_MAX - nx;
    for (int i = 0; i < n; i++) prm_buf[i] = p[i];
    for (int j = 0; j < nx; j++) prm_buf[n + j] = x[j];
    return prm_buf;
}
static int NP(int b) { int nx; XR(b, &nx); int n = NP0(b); return (n + nx > PRM_MAX ? PRM_MAX - nx : n) + nx; }
static int placeholder(int b) { return !NP(b) && !B[b].on; }
static int in_chain(int b) { return b >= 0 && b < NI && (!POS || POS[b] >= -0.5f); }
static float pv(int b) { return POS ? POS[b] : (float)b; }
/* build 83: the Split in the chain (-1: none); a block's row there (0: the main chain); its lane: 0 main, 1 A, 2 B */
static int SP(void) { return CH.row && CH.split >= 0 && CH.split < NI && in_chain(CH.split) ? CH.split : -1; }
static int rowof(int b)
{
    if (!CH.row || SP() < 0 || !in_chain(b) || b == SP()) return 0;
    int r = iround(CH.row[b]);
    return r == 1 || r == 2 ? r : 0;
}
static int lane(int b) { return in_chain(b) ? rowof(b) : -1; }
static int lcount(int l) { int n = 0; for (int b = 0; b < NI; b++) n += lane(b) == l; return n; }
static int lrank(int b)                                    /* its place in its lane */
{
    int l = lane(b), k = 0;
    for (int c = 0; c < NI; c++) if (c != b && lane(c) == l && (pv(c) < pv(b) || (pv(c) == pv(b) && c < b))) k++;
    return k;
}
static int lat(int l, int k) { for (int b = 0; b < NI; b++) if (lane(b) == l && lrank(b) == k) return b; return -1; }
static int nall(void) { int n = 0; for (int b = 0; b < NI; b++) n += in_chain(b); return n; }
static int posof(int b)                                    /* the tile's place in the view's lane; -1: not shown (v58) */
{
    int l = lane(b);
    if (l < 0 || (sv ? l == 0 : l != 0)) return -1;
    return lrank(b);
}
static int at(int k) { return lat(0, k); }
static int nchain(void) { return lcount(0); }               /* (the main chain's tiles: the Split one) */
static int has_add(void) { return CH.free && CH.add && nall() < CH.max; }
static int ntiles(void) { return nchain() + has_add(); }
static int has_add0(void) { return has_add() && nchain() > 0; }   /* v59b: (an empty chain: just the one Add) */
static int is_add(int b) { return b == SEL_ADD || b == SEL_ADD0 || b == SEL_ADDA || b == SEL_ADDB; }
/* build 83: the Split view's knob stops: its title (the Split's page), the back arrow, row A's tiles and "+", row B's */
static int s_add(int l) { return CH.free && CH.add && nall() < CH.max && lcount(l) < SV_MAX; }
static int sv_n(void) { return 2 + lcount(1) + s_add(1) + lcount(2) + s_add(2); }
static int sv_at(int k)
{
    if (k == 0) return SP();
    if (k == 1) return SEL_BACK;
    k -= 2;
    for (int l = 1; l <= 2; l++) {
        int n = lcount(l);
        if (k < n) return lat(l, k);
        k -= n;
        if (s_add(l)) { if (!k) return l == 1 ? SEL_ADDA : SEL_ADDB; k--; }
    }
    return -1;
}
static int sv_pos(int b) { for (int k = 0, n = sv_n(); k < n; k++) if (sv_at(k) == b) return k; return -1; }
static int tpos(int b)                                     /* the knob's place: (+ before), the tiles, + after */
{
    if (sv) return sv_pos(b);
    int a0 = has_add0();
    if (b == SEL_ADD0) return a0 ? 0 : -1;
    if (b == SEL_ADD) return nchain() + a0;
    int p = posof(b);
    return p < 0 ? -1 : p + a0;
}
static int tile_at(int k)
{
    if (sv) return sv_at(k);
    if (has_add0()) { if (k == 0) return SEL_ADD0; k--; }
    return has_add() && k == nchain() ? SEL_ADD : at(k);
}
static int nstops(void) { return sv ? sv_n() : ntiles() + has_add0(); }
static void fix_sel(void)                                  /* Home's selection on a tile that is there */
{
    if (sv && SP() < 0) { sv = 0; need_full = 1; }         /* (the Split left the chain) */
    if (sv) {
        on_preset = 0;
        if (sv_pos(sel) < 0) { int b = sv_at(2); sel = b >= 0 ? b : SP(); }
        return;
    }
    if (on_preset || (tpos(sel) >= 0 && (sel != SEL_ADD || has_add()) && (sel != SEL_ADD0 || has_add0()))) return;
    int b = tile_at(0);
    if (b >= 0) sel = b; else on_preset = 1;
}

/* ---- drawing primitives -------------------------------------------------------------------------- */
static int text(int x, int y, const char *s, uint16_t fg, uint16_t bg, const struct lcd_font *f) { return lcd_text_aa(x, y, s, fg, bg, f); }
static void text_right(int xr, int y, const char *s, uint16_t fg, uint16_t bg, const struct lcd_font *f) { text(xr - lcd_text_width(s, f), y, s, fg, bg, f); }
static void frame(int x, int y, int w, int h, int t, uint16_t c)
{
    lcd_fill(x, y, w, t, c); lcd_fill(x, y + h - t, w, t, c);
    lcd_fill(x, y, t, h, c); lcd_fill(x + w - t, y, t, h, c);
}
/* a between b (k = 0) and c (k = 16), RGB565 */
static uint16_t mix(uint16_t b, uint16_t c, int k)
{
    int r = (b >> 11) + (((c >> 11) - (b >> 11)) * k >> 4);
    int g = ((b >> 5) & 63) + ((((c >> 5) & 63) - ((b >> 5) & 63)) * k >> 4);
    int l = (b & 31) + (((c & 31) - (b & 31)) * k >> 4);
    return (uint16_t)(r << 11 | g << 5 | l);
}
/* A box with anti-aliased rounded corners (radius r) in colour c on out; only its rows in [y0, y1) are drawn
 * (so a strip across the top can follow the corners). Every pixel of those rows is painted. */
static void rbox_rows(int x, int y, int w, int h, int r, uint16_t c, uint16_t out, int y0, int y1)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int i = 0; i < h; i++) {
        int Y = y + i;
        if (Y < y0 || Y >= y1) continue;
        int cy = i < r ? i : i >= h - r ? h - 1 - i : -1;  /* row within the corner, from the outer edge */
        int k = 0;
        if (cy >= 0)
            for (; k < r; k++) {                           /* coverage: 4 x 4 samples inside the circle (1/8 px units) */
                int cv = 0, R = 8 * r;
                for (int sy = 0; sy < 4; sy++)
                    for (int sx = 0; sx < 4; sx++) {
                        int dx = R - (8 * k + 2 * sx + 1), dy = R - (8 * cy + 2 * sy + 1);
                        cv += dx * dx + dy * dy <= R * R;
                    }
                if (cv == 16) break;
                uint16_t p = mix(out, c, cv);
                lcd_fill(x + k, Y, 1, 1, p);
                lcd_fill(x + w - 1 - k, Y, 1, 1, p);
            }
        lcd_fill(x + k, Y, w - 2 * k, 1, c);
    }
}
static void rbox(int x, int y, int w, int h, int r, uint16_t c, uint16_t out) { rbox_rows(x, y, w, h, r, c, out, y, y + h); }
/* a rounded panel with a t-pixel outline in colour f */
static void rframe(int x, int y, int w, int h, int r, int t, uint16_t f, uint16_t c, uint16_t out)
{
    rbox(x, y, w, h, r, f, out);
    rbox(x + t, y + t, w - 2 * t, h - 2 * t, r - t, c, f);
}
/* The Open Stomp mark (open-stomp-lib docs/public/logo.png), drawn from its geometry: a blue rounded square with
 * two linked dark rings (the union of two annuli), s x s pixels at (x, y), anti-aliased (4 x 4 samples). */
#define LOGO_BLUE RGB565(75, 141, 255)
#define LOGO_INK  RGB565(30, 31, 33)
static void logo(int x, int y, int s)
{
    rbox(x, y, s, s, (s * 55) >> 8, LOGO_BLUE, BG);
    float S = (float)s, cy = S * 0.5f, cl = S * 0.34375f, cr = S * 0.65625f, ro = S * 0.21875f, ri = S * 0.125f;
    float ro2 = ro * ro, ri2 = ri * ri;
    int x0 = (int)(S * 0.12f), x1 = (int)(S * 0.88f) + 1, y0 = (int)(cy - ro) - 1, y1 = (int)(cy + ro) + 2;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            int cv = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float fx = (float)px + ((float)sx + 0.5f) * 0.25f, fy = (float)py + ((float)sy + 0.5f) * 0.25f;
                    float dy2 = (fy - cy) * (fy - cy), dl = (fx - cl) * (fx - cl) + dy2, dr = (fx - cr) * (fx - cr) + dy2;
                    cv += (dl <= ro2 && dl >= ri2) || (dr <= ro2 && dr >= ri2);
                }
            if (cv) lcd_fill(x + px, y + py, 1, 1, cv == 16 ? LOGO_INK : mix(LOGO_BLUE, LOGO_INK, cv));
        }
}
/* ---- build 92 (#19): level meters --------------------------------------------------------------------------------
 * A bar from -48 dBFS (empty) to 0 dBFS (full): green, yellow from -12, red from -3; each zone's unlit part a faint
 * tint of it, the peak-hold a 1 px tick. Drawn over the region's own background (bg), dimmer for a block that's off. */
static const struct ui_meters *M;  /* NULL: off */
#define MTR_LO   (-480)            /* (tenths of a dB) */
#define MTR_YEL  RGB565(240, 196, 64)
static int mtr_px(int t10, int len) { return t10 <= MTR_LO ? 0 : t10 >= 0 ? len : (t10 - MTR_LO) * len / -MTR_LO; }
static uint16_t mtr_col(int i, int len) { return i < mtr_px(-120, len) ? GREEN : i < mtr_px(-30, len) ? MTR_YEL : RED; }
/* meter m along len px from (x, y) (vert: upward from y, the bottom), th px across */
static void meter(int x, int y, int len, int th, int vert, int m, uint16_t bg, int dim)
{
    int lv = mtr_px(M->lv[m], len), hd = mtr_px(M->hold[m], len), z[4] = {0, mtr_px(-120, len), mtr_px(-30, len), len};
    static const uint16_t zc[3] = {GREEN, MTR_YEL, RED};
    for (int k = 0; k < 3; k++)
        for (int part = 0; part < 2; part++) {             /* the lit part, then the rest */
            int a = part ? (lv > z[k] ? lv : z[k]) : z[k], b = part ? z[k + 1] : (lv < z[k + 1] ? lv : z[k + 1]);
            if (b <= a) continue;
            uint16_t c = part ? mix(bg, zc[k], dim ? 2 : 3) : dim ? mix(bg, zc[k], 7) : zc[k];
            if (vert) lcd_fill(x, y - b + 1, th, b - a, c); else lcd_fill(x + a, y, b - a, th, c);
        }
    if (hd > lv && hd > 1) {
        uint16_t c = dim ? mix(bg, mtr_col(hd - 1, len), 7) : mtr_col(hd - 1, len);
        if (vert) lcd_fill(x, y - hd + 1, th, 1, c); else lcd_fill(x + hd - 1, y, 1, th, c);
    }
}
static uint32_t mtr_hash(uint32_t h, int m, int len) { return hu(h, (uint32_t)mtr_px(M->lv[m], len) | (uint32_t)mtr_px(M->hold[m], len) << 12); }
static uint32_t mtr1_hash(int m, int len) { return mtr_hash(H0, m, len) | 1u; }   /* one meter (never 0: drawn) */
static uint32_t io_hash(int b, int len) { return mtr_hash(mtr_hash(H0, UI_MTR_B(b), len), UI_MTR_B(b) + 1, len) | 1u; }   /* a block's In, Out (never 0) */
void ui_set_meters(const struct ui_meters *m)
{
    if (!m != !M) need_full = 1;                           /* (the tiles' and the card's text make room for them) */
    M = m;
}
/* the selected row's marker: a small upright pill at the row's left */
static void row_mark(int y, int h) { rbox(7, y + 6, 3, h - 12, 1, ACCENT, SEL); }
static void sel_box(int y, int h)                          /* build 105: a Settings row's selection, inside the margins */
{
    rbox(SR_BX, y, SR_BW, h - 1, 6, SEL, BG);
    rbox(SR_BX + 4, y + 6, 3, h - 13, 1, ACCENT, SEL);
}
/* s cut to fit w pixels, with "..." when cut (at most 31 characters) */
static void fit(char *o, const char *s, const struct lcd_font *f, int w)
{
    int n = 0;
    for (; s[n] && n < 31; n++) o[n] = s[n];
    o[n] = 0;
    if (lcd_text_width(o, f) <= w) return;
    while (n > 0) {
        o[--n] = 0;
        while (n > 0 && o[n - 1] == ' ') o[--n] = 0;      /* no "Ampeg ..." */
        char t[36];
        put(put(t, o), "...");
        if (lcd_text_width(t, f) <= w) { put(o + n, "..."); return; }
    }
}
/* a chevron 5 x 9, pointing left (dir < 0) or right */
static void chev(int x, int y, int dir, uint16_t c)
{
    for (int r = 0; r < 9; r++) {
        int d = r < 4 ? 4 - r : r - 4;
        lcd_fill(dir < 0 ? x + d : x + 4 - d - 1, y + r, 2, 1, c);
    }
}

/* v62b: knob only: the Back button, top left of a list / Settings / a block page: a knob stop above the first row */
#define BACK_W 34
static void back_btn(int x, int y, int h, int s, uint16_t bg)
{
    rbox(x, y, BACK_W, h, 7, s ? ACCENT : PANEL, bg);
    for (int k = 0; k < 2; k++) chev(x + BACK_W / 2 - 3 + k, y + h / 2 - 4, -1, s ? BG : TEXT);
}
/* ---- status bar (every page) ------------------------------------------------------------------- */
static void battery(int x, int y)                         /* 21 x 11 */
{
    uint16_t fill = pw.charging ? GREEN : pw.pct < 0 ? DIM : pw.pct <= 10 ? RED : pw.pct <= 25 ? ACCENT : TEXT;
    frame(x, y, 19, 11, 1, DIM);
    lcd_fill(x + 19, y + 3, 2, 5, DIM);
    int fw = pw.pct < 0 ? 0 : (15 * pw.pct + 50) / 100;
    if (pw.pct > 0 && fw < 1) fw = 1;
    lcd_fill(x + 2, y + 2, fw, 7, fill);
}
static void battery_pct(int x, int y)                     /* 27 x 13: v60c, the % inside (as iOS): cut out of the fill */
{
    static const uint8_t dg[11][7] = {                     /* 4 x 7 digits, then '-' */
        {6, 9, 9, 9, 9, 9, 6}, {2, 6, 2, 2, 2, 2, 7}, {6, 9, 1, 2, 4, 8, 15}, {14, 1, 1, 6, 1, 1, 14}, {9, 9, 9, 15, 1, 1, 1},
        {15, 8, 14, 1, 1, 9, 6}, {6, 8, 14, 9, 9, 9, 6}, {15, 1, 2, 2, 4, 4, 4}, {6, 9, 9, 6, 9, 9, 6}, {6, 9, 9, 7, 1, 1, 6},
        {0, 0, 0, 15, 0, 0, 0}};
    uint16_t fill = pw.charging ? GREEN : pw.pct < 0 ? DIM : pw.pct <= 10 ? RED : pw.pct <= 25 ? ACCENT : TEXT;
    frame(x, y, 25, 13, 1, DIM);
    lcd_fill(x + 25, y + 4, 2, 5, DIM);
    int fw = pw.pct < 0 ? 0 : (21 * pw.pct + 50) / 100;
    if (pw.pct > 0 && fw < 1) fw = 1;
    lcd_fill(x + 2, y + 2, fw, 9, fill);
    int d[3], n = 0, v = pw.pct;
    if (v < 0) { d[0] = d[1] = 10; n = 2; }
    else { if (v >= 100) d[n++] = 1; if (v >= 10) d[n++] = v / 10 % 10; d[n++] = v % 10; }
    int sx = x + 2 + (21 - (5 * n - 1)) / 2, edge = x + 2 + fw;
    for (int i = 0; i < n; i++)
        for (int r = 0; r < 7; r++)
            for (int k = 0; k < 4; k++)
                if (dg[d[i]][r] >> (3 - k) & 1) {
                    int px = sx + 5 * i + k;
                    lcd_fill(px, y + 3 + r, 1, 1, px < edge ? BG : TEXT);
                }
}
static void bolt(int x, int y)                            /* 7 x 11 */
{
    static const uint8_t rows[11] = {0x07, 0x0E, 0x0C, 0x1C, 0x18, 0x3F, 0x7E, 0x0C, 0x18, 0x10, 0x20};
    for (int r = 0; r < 11; r++)
        for (int k = 0; k < 7; k++)
            if (rows[r] >> (6 - k) & 1) lcd_fill(x + k, y + r, 1, 1, BOLT);
}
static void bt_logo(int x, int y)                         /* 10 x 13: the Bluetooth rune (v49), strokes 2 wide */
{
    static const uint16_t rows[13] = {0x010, 0x018, 0x014, 0x092, 0x054, 0x038, 0x010, 0x038, 0x054, 0x092, 0x014, 0x018, 0x010};
    for (int r = 0; r < 13; r++)
        for (int k = 0; k < 9; k++)
            if (rows[r] >> (8 - k) & 1) lcd_fill(x + k, y + r, 2, 1, USBBLUE);
}
static void usb_logo(int x, int y)                        /* 11 x 13: v60d, the USB trident */
{
    static const uint16_t rows[13] = {32, 112, 248, 38, 806, 802, 290, 164, 104, 48, 32, 112, 112};
    for (int r = 0; r < 13; r++)
        for (int k = 0; k < 11; k++)
            if (rows[r] >> (10 - k) & 1) lcd_fill(x + k, y + r, 1, 1, USBBLUE);
}
/* build 104: in Settings, the way there: "Settings>MIDI" (> drawn as a chevron) */
static int set_crumb(void) { return !ppage && ((mode == MODE_SETTINGS && sgrp >= 0) || (mode == MODE_PICK && pick_ret == MODE_SETTINGS)); }
UI_COLD static void crumb(char *o)
{
    o = put(o, "Settings");
    int k0 = sdep > 2 ? sdep - 2 : 0;                      /* (the last two groups above at most) */
    for (int k = k0; k < sdep; k++) { *o++ = '>'; o = put(o, G[sstk_g[k]].name); }
    if (mode == MODE_PICK && sgrp >= 0) { *o++ = '>'; put(o, G[sgrp].name); }
}
UI_COLD static int text_crumb(int x, int y, const char *s, uint16_t c)
{
    char seg[40];
    for (;;) {
        int i = 0;
        while (*s && *s != '>' && i < 39) seg[i++] = *s++;
        seg[i] = 0;
        x = text(x, y, seg, c, BG, F_SMALL);
        if (*s != '>') return x;
        s++;
        chev(x + 5, y + 4, 1, c);
        x += 15;
    }
}
static void status_left(char *o)
{
    if (set_crumb()) { crumb(o); return; }
    int cur = P ? P->current() : -1;
    const char *nm = cur >= 0 ? P->name(cur) : 0;
    if (!nm) { put(o, ph() && !mode ? "" : "No preset"); return; }
    if (ph() && !mode) { *o = 0; return; }                 /* (#79: the number is big below) */
    two(o, cur + 1);
    if (page >= 0 || (mode && mode != MODE_MOVE)) { o += 2; *o++ = ' '; *o++ = ' '; fit(o, nm, F_SMALL, 120); }
}
static int st_menu(void) { return MICON() && !mode && page < 0 ? 1 + (on_preset == 5) : 0; }   /* v62c: 2 the knob's on it */
static void draw_status(void)
{
    char left[48], b[16];
    status_left(left);
    int edited = P && P->current() >= 0 && P->edited();
    lcd_fill(0, 0, LCD_W, ST_H, BG);
    int x0 = 8, sm = st_menu();
    if (sm) {                                              /* v62c: Home's menu icon, top left (the pedal's menu) */
        if (!at_last()) for (int k = 0; k < 2; k++) chev(14 + k, 5, -1, sm == 2 ? ACCENT : TEXT);   /* #79: the chain view: Back */
        else for (int k = 0; k < 3; k++) lcd_fill(10, 5 + k * 4, 16, 2, TEXT);   /* (build 113: centred on the text's digits) */   /* (build 111: 16 px, in from the screen's
                                                              rounded edge; selected: underlined, as the name and gear) */
        if (sm == 2) lcd_fill(10, ST_H - 2, 16, 2, ACCENT);
        x0 = 36;
    }
    int x = set_crumb() ? text_crumb(x0, 1, left, DIM) : text(x0, 1, left, DIM, BG, F_SMALL);
    if (set_crumb()) edited = 0;
    if (edited && PF.edited_word) x = text(x + 8, 1, "Edited", ACCENT, BG, F_SMALL);
    else if (edited && (page >= 0 || mode)) x = text(x + 1, 1, "*", ACCENT, BG, F_SMALL);   /* v60g (Home: by the big name) */
    int xr = 312;
    if (PF.battery == 0) { battery_pct(xr - 27, 3); xr -= 31; }   /* v60c */
    if (PF.battery == 1 || PF.battery == 3) { battery(xr - 21, 4); xr -= 25; }
    if (PF.battery >= 2) {
        if (pw.pct >= 0) { char *o = put_u(b, (uint32_t)pw.pct); put(o, "%"); }
        else put(b, "--%");
        text_right(xr, 1, b, pw.pct >= 0 && pw.pct <= 10 && !pw.charging ? RED : DIM, BG, F_SMALL);
        xr -= lcd_text_width(b, F_SMALL) + 5;
    }
    if (pw.charging) { bolt(xr - 7, 4); xr -= 12; }
    if (pw.bt) { bt_logo(xr - 10, 3); xr -= 15; }
    if (pw.host) { usb_logo(xr - 11, 3); xr -= 16 + 5; }   /* v60d: the logo (was "USB") */
    else xr -= 7;
    if (DRU.run) {                                         /* v51: the drums: their tempo, a light on the beat */
        put_u(b, DRU.bpm);
        rbox(xr - 8, 5, 8, 8, 4, DRU.beat == 1 ? GREEN : DRU.beat == 2 ? ACCENT : TRACK, BG);
        text_right(xr - 12, 1, b, TEXT, BG, F_SMALL);
        xr -= lcd_text_width(b, F_SMALL) + 12 + 12;
    }
    if (dsp_pct >= 0 && PF.show_dsp) {
        char *o = put_u(b, (uint32_t)dsp_pct);
        put(o, "%");
        if (xr - lcd_text_width(b, F_SMALL) - 4 - lcd_text_width("DSP", F_SMALL) < x + 8) return;   /* (v51: no room)*/
        text_right(xr, 1, b, dsp_pct >= 90 ? RED : TEXT, BG, F_SMALL);
        text_right(xr - lcd_text_width(b, F_SMALL) - 4, 1, "DSP", DIM, BG, F_SMALL);
        xr -= lcd_text_width(b, F_SMALL) + 4 + lcd_text_width("DSP", F_SMALL) + 12;
    }
    if (pw.exp) {                                          /* v60c: the expression pedal's slot (v60d: left of DSP) */
        static const char *const en[8] = {"", "VOL", "WAH", "EXP", "EXP 1", "EXP 2", "EXP 3", "EXP 4"};   /* (build 124) */
        const char *e = en[pw.exp < 8 ? pw.exp : 0];
        if (xr - lcd_text_width(e, F_SMALL) < x + 8) return;
        text_right(xr, 1, e, ACCENT, BG, F_SMALL);
    }
}
static uint32_t status_hash(void)
{
    char left[48];
    status_left(left);
    uint32_t h = hs(H0, left);
    h = hu(h, (uint32_t)dsp_pct); h = hu(h, (uint32_t)pw.pct); h = hu(h, pw.host | pw.charging << 1 | pw.bt << 2 | (uint32_t)pw.exp << 24 | (uint32_t)DRU.run << 3 | (uint32_t)DRU.beat << 4 | (uint32_t)DRU.bpm << 8);
    return hu(h, (uint32_t)(P && P->current() >= 0 && P->edited()) | (uint32_t)st_menu() << 1);
}

/* ---- the bottom bar: a message, else (Home) the footswitch targets or the block being moved -------- */
static int step_from(int cur, int dir)                     /* the preset after (dir +1) / before (-1) cur, or -1 */
{
    int n = P->count, i = cur < 0 ? (dir > 0 ? -1 : n) : cur;
    for (int k = 0; k < n; k++) {
        i += dir;
        if (i < 0 || i >= n) {                             /* past the end: wrap, or stop there */
            if (!PF.wrap && cur >= 0) return -1;
            i = (i + n) % n;
        }
        if (P->name(i)) return i;
    }
    return -1;
}
static int step_preset(int dir) { return P ? step_from(P->current(), dir) : -1; }   /* the preset that footswitch loads, or -1 */
/* v45: what a press of the looper's left (A) or right (B) footswitch does now */
static const char *loop_label(int right)
{
    static const char *const la[6] = {"Record", "Play", "Overdub", "Play", "Play", "Record"},
                      *const lb[6] = {"Stop", "Stop", "Stop", "Stop", "Play", "Cancel"};   /* (build 140: armed) */
    int st = LPU.state % 6;
    return right ? lb[st] : st == 1 && LPU.after_dub ? "Overdub" : la[st];
}
/* footswitch side s (0 left, 1 right): 0 = a preset (num, name), 1 = a block (name, *on), -1 = nothing to go to */
static int fs_text(int s, char *num, char *name, int *on)
{
    int a = PF.fs[s];
    *num = *name = 0; *on = 0;
    if (PF.fs_txt[s]) {                                    /* build 117 (#57): Per Preset: its text, the value in num */
        fit(name, PF.fs_txt[s], F_BODY, 110);
        fit(num, PF.fs_st[s] ? PF.fs_st[s] : "", F_SMALL, 60);
        return 3;
    }
    if (PF.fs_blk[s] && PF.fs_blk[s] <= NI) {             /* build 115: a block job (a copy's too): as Home names it */
        put(name, B[PF.fs_blk[s] - 1].name);
        *on = is_on(PF.fs_blk[s] - 1);
        return 1;
    }
    if (a == 2 + NB) {                                     /* tap tempo: "Tap" and the tempo */
        put(name, "Tap");
        if (PF.bpm) put_u(num, PF.bpm < 999 ? PF.bpm : 999);
        return 0;
    }
    if (loop_job(a)) { put(name, loop_label(a != UI_FS_LOOP_A(NB))); return 0; }   /* v45: the looper */
    if (a >= UI_FS_SCENE_PREV(NB) && a < UI_FS_SCENE_1(NB) + UI_SCENES) {   /* scenes: the one it goes to */
        int cur = PF.scene ? PF.scene - 1 : 0, to = a == UI_FS_SCENE_PREV(NB) ? (cur + UI_SCENES - 1) % UI_SCENES
                : a == UI_FS_SCENE_NEXT(NB) ? (cur + 1) % UI_SCENES : a - UI_FS_SCENE_1(NB);
        put(name, "Scene");
        put_u(num, (uint32_t)to + 1);
        if (a >= UI_FS_SCENE_1(NB)) { *on = to == cur; return 2; }
        return 0;
    }
    if (a >= 2) {
        int b = a - 2;
        if (b >= NB) return -1;                            /* (a job this UI doesn't know) */
        put(name, B[b].name);
        *on = is_on(b);
        return 1;
    }
    int i = step_preset(a ? 1 : -1);
    if (i < 0) return -1;
    two(num, i + 1);
    fit(name, P->name(i), F_BODY, PF.fs_mode ? (PF.fs_tag_bg ? 78 : 84) : 110);   /* (v43: room for the mode tag; v57: its box) */
    return 0;
}
static int any_preset(void) { if (P) for (int i = 0; i < P->count; i++) if (P->name(i)) return 1; return 0; }
static int bar_hint(void) { return KO(UI_KO_ON) && !mode && page < 0 && (on_preset == 4 || on_preset >= 7 || (on_preset == 5 && at_last())) ? on_preset : 0; }
static void draw_bar(void)
{
    lcd_fill(0, BAR_Y, LCD_W, BAR_H + 4, BG);
    int hint = bar_hint();                                 /* v62b: knob only: what the menu icon / the gear hold */
    if (!msg_ticks && mode != MODE_MOVE && !PF.show_bar && !hint) return;
    rbox(6, BAR_Y, LCD_W - 12, BAR_H, 8, PANEL, BG);
    if (msg_ticks) { char t[48]; fit(t, msg, F_BODY, LCD_W - 28); text(14, BAR_Y + 2, t, ACCENT, PANEL, F_BODY); return; }
    if (hint) {
        char t[48];
        fit(t, hint == 5 ? "Settings, Tuner, Looper, Drums" : hint == 7 ? "Global Settings" : hint == 8 ? "Save Preset"
               : "Preset Settings", F_BODY, LCD_W - 28);
        text(14, BAR_Y + 2, t, TEXT, PANEL, F_BODY);
        return;
    }
    if (mode == MODE_MOVE) {
        char t[48], *o = put(t, "Moving ");
        o = put(o, B[sel].name); o = put(o, ": ");
        if (sv && lane(sel) > 0) o = put(o, lane(sel) == 1 ? "A " : "B ");   /* build 83: in the Split's row */
        o = put_u(o, (uint32_t)posof(sel) + 1); o = put(o, " of "); put_u(o, (uint32_t)(sv ? lcount(lane(sel) > 0 ? lane(sel) : 1) : nchain()));   /* (v59h: a free chain can hold 12) */
        text(14, BAR_Y + 2, t, ACCENT, PANEL, F_BODY);
        return;
    }
    if ((PF.fs[0] < 2 || PF.fs[1] < 2) && !any_preset() && PF.fs[0] != 2 + NB && PF.fs[1] != 2 + NB) {
        text(14, BAR_Y + 2, KO(UI_KO_ON) ? "No presets yet: the gear > Save / rename" : "No presets saved yet: SAVE stores one", DIM, PANEL, F_BODY);
        return;
    }
    if (PF.fs_mode) {                                      /* v43: the footswitches' mode, between their two jobs */
        static const char *const tag[5] = {"", "PRESETS", "SCENES", "STOMP", "LOOPER"};
        static const char *const lst[6] = {"LOOPER", "REC ", "PLAY", "DUB", "STOPPED", "ARMED"};
        char tb[16];
        const char *tg = tag[PF.fs_mode % 5];
        if (PF.fs_mode == 4) {                             /* v45: the looper's state (recording: for how long) */
            char *o = put(tb, lst[LPU.state % 6]);
            if (LPU.state == 1) put(put_u(o, LPU.secs), " s");
            tg = tb;
        }
        int tw = lcd_text_width(tg, F_SMALL);
        if (PF.fs_tag_bg) {                                /* v57: on the footswitch lights' colour */
            rbox((LCD_W - tw) / 2 - 6, BAR_Y + 4, tw + 12, BAR_H - 8, 6, PF.fs_tag_bg, PANEL);
            text((LCD_W - tw) / 2, BAR_Y + 4 + (BAR_H - 8 - F_SMALL->height) / 2, tg, RGB565(16, 16, 20), PF.fs_tag_bg, F_SMALL);
        } else text((LCD_W - tw) / 2, BAR_Y + 4, tg, PF.fs_mode == 4 && LPU.state == 1 ? GREEN : ACCENT, PANEL, F_SMALL);
    }
    if ((loop_job(PF.fs[0]) || loop_job(PF.fs[1])) && (LPU.state == 2 || LPU.state == 3)) {   /* v45: where the loop is */
        int w = LCD_W - 28;                                /* (just under the bar, in its margin) */
        lcd_fill(14, BAR_Y + BAR_H + 1, w, 2, TRACK);
        lcd_fill(14, BAR_Y + BAR_H + 1, w * (LPU.pos + 1) / 256, 2, ACCENT);
    }
    for (int side = 0; side < 2; side++) {
        char n[16], t[36];
        int on, k = fs_text(side, n, t, &on);
        const char *st = k == 3 ? n : on ? "On" : "Off";
        uint16_t nc = DIM;
        if (k == 3) { k = 1; on = 0; }                    /* (build 117: Per Preset: a value, as a block's On / Off) */
        if (k == 2) { k = 0; if (on) nc = GREEN; }        /* a scene pick: as a preset, its number green when in it */
        if (side == 0) {
            chev(14, BAR_Y + 8, -1, DIM);
            if (k < 0) { text(26, BAR_Y + 2, "-", OFF, PANEL, F_BODY); continue; }
            int x = k ? 26 : text(26, BAR_Y + 4, n, nc, PANEL, F_SMALL) + 6;
            x = text(x, BAR_Y + 2, t, TEXT, PANEL, F_BODY);
            if (k) text(x + 6, BAR_Y + 4, st, on ? GREEN : DIM, PANEL, F_SMALL);
        } else {
            chev(LCD_W - 20, BAR_Y + 8, 1, DIM);
            if (k < 0) { text_right(LCD_W - 26, BAR_Y + 2, "-", OFF, PANEL, F_BODY); continue; }
            int xr = LCD_W - 26;
            if (k) { text_right(xr, BAR_Y + 4, st, on ? GREEN : DIM, PANEL, F_SMALL); xr -= lcd_text_width(st, F_SMALL) + 6; }
            else { text_right(xr, BAR_Y + 4, n, nc, PANEL, F_SMALL); xr -= lcd_text_width(n, F_SMALL) + 6; }
            text_right(xr, BAR_Y + 2, t, TEXT, PANEL, F_BODY);
        }
    }
}
static uint32_t bar_hash(void)
{
    uint32_t h = hu(hu(H0, (uint32_t)PF.show_bar | (uint32_t)any_preset() << 1 | (uint32_t)PF.fs_mode << 2
                          | (uint32_t)bar_hint() << 6), PF.fs_tag_bg);
    if (loop_job(PF.fs[0]) || loop_job(PF.fs[1]))          /* v45 */
        h = hu(hu(h, (uint32_t)LPU.state | (uint32_t)LPU.after_dub << 4 | (uint32_t)LPU.pos << 8), LPU.secs);
    for (int side = 0; side < 2; side++) {
        char n[16], t[36];
        int on, k = fs_text(side, n, t, &on);
        h = hs(hs(hu(h, (uint32_t)k | (uint32_t)on << 4), n), t);
    }
    h = hu(h, (uint32_t)msg_ticks > 0);
    if (msg_ticks) h = hs(h, msg);
    if (mode == MODE_MOVE) h = hu(hu(h, 0xAB), (uint32_t)posof(sel) | (uint32_t)sel << 8 | (uint32_t)lane(sel) << 16);
    return h;
}

/* ---- Home ------------------------------------------------------------------------------------------ */
#include "blkicons.h"                                      /* (the blocks' icons; the Tiny's Settings / Save) */
UI_COLD static void icon(int x, int y, const uint8_t *ic, uint16_t c, uint16_t bg);
/* v59: the Preset page's gear, 20 x 20, anti-aliased (4 x 4 samples a pixel): 8 teeth, a body, a hole */
#define GEAR_S 20
UI_COLD static void gear(int x, int y, uint16_t c, uint16_t bg)
{
    static const signed char ax[8] = {16, 11, 0, -11, -16, -11, 0, 11}, ay[8] = {0, 11, 16, 11, 0, -11, -16, -11};  /* x16 */
    for (int py = 0; py < GEAR_S; py++)
        for (int px = 0; px < GEAR_S; px++) {
            int cv = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    int dx = (px * 4 + sx) * 2 + 1 - GEAR_S * 4, dy = (py * 4 + sy) * 2 + 1 - GEAR_S * 4;   /* (1/8 px) */
                    int r2 = dx * dx + dy * dy, in = 0;
                    if (r2 < 23 * 23) continue;                                  /* the hole: r 2.9 */
                    if (r2 <= 54 * 54) in = 1;                                   /* the body: r 6.75 */
                    else if (r2 <= 78 * 78)                                      /* a tooth: out to r 9.75, 3.6 wide */
                        for (int k = 0; k < 8 && !in; k++) {
                            int along = dx * ax[k] + dy * ay[k], across = dx * ay[k] - dy * ax[k];
                            if (along > 0 && across < 15 * 16 && across > -15 * 16) in = 1;
                        }
                    cv += in;
                }
            if (cv) lcd_fill(x + px, y + py, 1, 1, cv >= 16 ? c : mix(bg, c, cv));
        }
}
static void draw_sv_head(void)                             /* build 83: the Split view's title: the Split's page */
{
    lcd_fill(0, NAME_Y, LCD_W, NAME_H + 6, BG);
    int b = SP(), s = sel == b && mode == 0 && page < 0, on = b >= 0 && is_on(b);
    int y = NAME_Y + (NAME_H - F_BIG->height) / 2, tw = text(12, y, "Split", on ? TEXT : OFF, BG, F_BIG) - 12;
    if (s) rbox(12, NAME_Y + NAME_H + 2, tw, 3, 1, ACCENT, BG);
    /* (the knob on the title: what a press opens, so the Split's page (and its Remove) can be found) */
    const char *l1 = s ? "Press: levels, pans," : on ? "Row A above" : "Off: the rows wait", *l2 = s ? "on / off, remove" : on ? "Row B below" : 0;
    text_right(LCD_W - 12, NAME_Y + 8, l1, s ? ACCENT : DIM, BG, F_SMALL);
    if (l2) text_right(LCD_W - 12, NAME_Y + 8 + F_SMALL->height + 2, l2, s ? ACCENT : DIM, BG, F_SMALL);
}
/* build 92 (#19): the preset's volume (the Mixer's This preset) by its name when it isn't 0 dB ("" otherwise) */
static void pvol_label(char *o)
{
    *o = 0;
    int cur = P ? P->current() : -1;
    if (cur < 0 || !P->vol) return;
    struct ui_param q = {0, 0, -24, 12, 0.5f, UI_DBH, 0, 0};
    float v = *P->vol;
    if (v > -0.25f && v < 0.25f) return;
    fmt_value(o, &q, v);
}
#define PMTR_Y (NAME_Y + NAME_H + 8)   /* build 92: the preset's output meter, under the name (and its underline); build
                                          113: midway between that and the tiles (it sat 1 px above them) */
#define PMTR_H 2
static uint32_t h_mname;
static void pname_meter(void)
{
    meter(12, PMTR_Y, LCD_W - 24, PMTR_H, 0, UI_MTR_OUT, BG, 0);
    h_mname = mtr1_hash(UI_MTR_OUT, LCD_W - 24);
}
#define SCN_W (UI_SCENES * 17 + 6)   /* the scenes' room, right of the name */
UI_COLD static void draw_scenes(void)                              /* v42: the scenes, 1..4, the one in use filled */
{
    int x0 = LCD_W - 12 - UI_SCENES * 17 + 3, y0 = NAME_Y + (NAME_H - 20) / 2, p = ph();
    uint16_t out = BG;
    if (p) {                                               /* #79: the Performance Home: top right; an outline, picking: filled */
        y0 = PH_TOP_Y;
        if (on_preset == 2 || on_preset == 3) {
            out = on_preset == 3 ? mix(BG, ACCENT, 5) : BG;
            rframe(x0 - 5, y0 - 3, UI_SCENES * 17 + 7, 26, 6, 2, ACCENT, out, BG);
        }
    } else if ((on_preset == 2 || on_preset == 3) && mode == 0 && page < 0) {     /* v43: the knob's on them (underline), picking (frame) */
        if (on_preset == 3) rbox(x0 - 4, y0 - 4, UI_SCENES * 17 + 5, 28, 6, ACCENT, BG), rbox(x0 - 2, y0 - 2, UI_SCENES * 17 + 1, 24, 5, BG, ACCENT);
        else rbox(x0, NAME_Y + NAME_H + 2, UI_SCENES * 17 - 3, 3, 1, ACCENT, BG);
    }
    for (int c = 0; c < UI_SCENES; c++) {
        int in = c + 1 == PF.scene;
        char d[2] = {(char)('1' + c), 0};
        uint16_t bg = in ? ACCENT : PANEL;
        rbox(x0 + c * 17, y0, 14, 20, 3, bg, out);
        text(x0 + c * 17 + (14 - lcd_text_width(d, F_SMALL)) / 2, y0 + (20 - F_SMALL->height) / 2, d, in ? BG : DIM, bg, F_SMALL);
    }
}
static void draw_pname(void)
{
    if (sv) { draw_sv_head(); if (M) pname_meter(); return; }
    lcd_fill(0, NAME_Y, LCD_W, NAME_H + 6, BG);
    int cur = P ? P->current() : -1;
    const char *nm = cur >= 0 ? P->name(cur) : 0;
    int star = nm && P->edited() && !PF.edited_word;     /* v60g: edited: a "*" after the name */
    if (!nm) nm = "No preset";
    char vl[16];
    pvol_label(vl);
    int w = LCD_W - 24 - (PG ? GEAR_S + 8 : 0) - (star ? lcd_text_width("*", F_HUGE) + 2 : 0) - (*vl ? lcd_text_width(vl, F_SMALL) + 8 : 0), tw;
    char t[36];
    int gx = LCD_W - 12 - GEAR_S;                          /* v59: the gear, right of the name (left of the scenes) */
    if (PF.scene) { w -= SCN_W; gx -= SCN_W; draw_scenes(); }
    const struct lcd_font *f = PF.name_size == 2 ? F_TITLE : PF.name_size == 1 ? F_BIG : F_HUGE;
    if (f == F_HUGE && lcd_text_width(nm, f) > w) f = F_BIG;   /* too long: smaller sizes, then cut */
    if (f == F_BIG && lcd_text_width(nm, f) > w) f = F_TITLE;
    fit(t, nm, f, w);
    int y = NAME_Y + (NAME_H - f->height) / 2;
    int nx = 12;                                           /* (v62c: the menu icon is in the status bar) */
    tw = text(nx, y, t, cur >= 0 ? TEXT : OFF, BG, f) - nx;
    int ex = nx + tw;
    if (star) ex = text(nx + tw + 2, y, "*", ACCENT, BG, f);
    if (*vl) text(ex + 8, y + f->base - F_SMALL->base, vl, DIM, BG, F_SMALL);   /* (build 92: on the name's baseline) */
    if (M) pname_meter();
    if (on_preset == 1 && mode == 0 && page < 0) rbox(nx, NAME_Y + NAME_H + 2, tw, 3, 1, ACCENT, BG);
    if (PG) {
        int gs = on_preset == 4 && mode == 0 && page < 0;
        gear(gx, NAME_Y + (NAME_H - GEAR_S) / 2, gs ? ACCENT : DIM, BG);
        if (gs) rbox(gx, NAME_Y + NAME_H + 2, GEAR_S, 3, 1, ACCENT, BG);
    }
}
static uint32_t pname_hash(void)
{
    int cur = P ? P->current() : -1;
    uint32_t h = hu(H0, (uint32_t)cur | (uint32_t)PF.scene << 8 | (uint32_t)(PG != 0) << 12 | (uint32_t)(MICON() != 0) << 13);
    if (cur >= 0 && P->name(cur)) h = hs(h, P->name(cur));
    h = hu(h, (uint32_t)(cur >= 0 && P->edited()) | (uint32_t)PF.edited_word << 1);   /* v60g */
    char vl[16];
    pvol_label(vl);
    h = hs(h, vl);                                         /* build 92 */
    if (sv) h = hu(hu(h, 0x5F00u | (uint32_t)(sel == SP())), (uint32_t)(SP() >= 0 && is_on(SP())));   /* build 83 */
    return hu(h, (uint32_t)(mode == 0 && page < 0 ? on_preset : 0) | (uint32_t)sv << 8);
}
/* ---- #79: the Performance Home: the preset's number, its name big, the scene; the chain as a strip of squares (one
 * button: the chain view, the Home before #79). The knob starts hidden: turning changes presets; a press shows it on
 * the name; turning left moves it to the scenes, the gear (the menu), right to the strip. -------------------------- */
UI_COLD static void ph_outline(int x, int y, int w, int h, int r)  /* the knob's outline, 2 px, around what it's on */
{
    if (x < 2) { w -= 2 - x; x = 2; }
    if (x + w > LCD_W - 2) w = LCD_W - 2 - x;
    rframe(x, y, w, h, r, 2, ACCENT, BG, BG);
}
UI_COLD static const struct lcd_font *ph_font(const char *nm, int w)
{
    const struct lcd_font *f = PF.name_size == 2 ? F_TITLE : PF.name_size == 1 ? F_BIG : F_HUGE;
    if (f == F_HUGE && lcd_text_width(nm, f) > w) f = F_BIG;
    if (f == F_BIG && lcd_text_width(nm, f) > w) f = F_TITLE;
    return f;
}
UI_COLD static void ph_top(void)                                   /* everything above the strip */
{
    lcd_fill(0, ST_H, LCD_W, PH_STRIP_Y - ST_H, BG);
    int cur = ph_pend >= 0 ? ph_pend : P ? P->current() : -1;   /* (turning: the one it'll load) */
    const char *nm = cur >= 0 ? P->name(cur) : 0;
    int star = nm && ph_pend < 0 && P->edited() && !PF.edited_word;
    if (!nm) nm = "No preset";
    if (PG) {
        int gx = LCD_W - 12 - GEAR_S - (PF.scene ? SCN_W : 0), gs = on_preset == 4;
        if (gs) ph_outline(gx - 4, PH_TOP_Y - 2, GEAR_S + 8, GEAR_S + 4, 6);
        gear(gx, PH_TOP_Y, gs ? ACCENT : DIM, BG);
    }
    if (PF.scene) draw_scenes();
    if (HBTNS())                                           /* the Tiny Stomp: SYS and SAVE, top left (18 px icons) */
        for (int k = 0; k < 2; k++) {
            int x = 10 + k * 30, s = on_preset == 7 + k;   /* (left edge as the menu icon above) */
            if (s) ph_outline(x - 5, PH_TOP_Y - 2, 28, GEAR_S + 4, 6);
            icon(x, PH_TOP_Y + 1, k ? bi_save : bi_wrench, s ? ACCENT : DIM, BG);
        }
    char t[40];
    if (cur >= 0) { two(t, cur + 1); text((LCD_W - lcd_text_width(t, F_TITLE)) / 2, PH_NUM_Y, t, ACCENT, BG, F_TITLE); }
    int sw = star ? lcd_text_width("*", F_HUGE) + 2 : 0, w = LCD_W - 24 - sw;
    const struct lcd_font *f = ph_font(nm, w);
    fit(t, nm, f, w);
    int tw = lcd_text_width(t, f) + (star ? lcd_text_width("*", f) + 2 : 0), x = (LCD_W - tw) / 2;
    if (on_preset == 1) ph_outline(x - 12, PH_NAME_Y, tw + 24, PH_NAME_H, 10);
    int y = PH_NAME_Y + (PH_NAME_H - f->height) / 2 + (f == F_HUGE ? 0 : 3);   /* (smaller: on about the same middle) */
    int ex = text(x, y, t, cur >= 0 ? TEXT : OFF, BG, f);
    if (star) text(ex + 2, y, "*", ACCENT, BG, f);
    char vl[16], *o = t;                                   /* the scene; the preset's level (not 0 dB) */
    pvol_label(vl);
    *o = 0;
    if (ph_pend >= 0) *vl = 0;                             /* (not loaded yet: neither) */
    else if (PF.scene) { o = put(t, "Scene "); *o++ = (char)('0' + PF.scene); *o = 0; }
    int lw = lcd_text_width(t, F_BODY) + (*vl ? lcd_text_width(vl, F_BODY) + (*t ? 16 : 0) : 0), lx = (LCD_W - lw) / 2;
    if (*t) lx = text(lx, PH_SCN_Y, t, DIM, BG, F_BODY);
    if (*t && *vl) { rbox(lx + 6, PH_SCN_Y + F_BODY->base - 7, 4, 4, 2, DIM, BG); lx += 16; }
    if (*vl) text(lx, PH_SCN_Y, vl, DIM, BG, F_BODY);
}
static uint32_t ph_top_hash(void) { return hu(pname_hash(), 0x7E00u | (uint32_t)PF.name_size | (uint32_t)(ph_pend + 1) << 16); }
/* the strip: lane 0's blocks in order; at the Split, row A above and row B below, parting and meeting again */
UI_COLD static void ph_seg(int x0, int y0, int x1, int y1, uint16_t c)   /* a line 2 px wide */
{
    int dx = x1 - x0, dy = y1 - y0, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    if (!n) { lcd_fill(x0, y0, 2, 2, c); return; }
    for (int i = 0; i <= n; i++) lcd_fill(x0 + dx * i / n, y0 + dy * i / n, 2, 2, c);
}
UI_COLD static void ph_sq(int b, int x, int y, int z, int dead)    /* dead: in a Split that's off (its rows wait) */
{
    if (is_on(b) && !placeholder(b) && !dead) rbox(x, y, z, z, z / 4, bcol(b), PANEL);
    else rframe(x, y, z, z, z / 4, 1, OFF, BG, PANEL);
}
UI_COLD static void ph_row(int l, int k0, int k1, int x, int ym, int z, int g, uint16_t lc, int dead)   /* lane l's blocks k0..k1-1 */
{
    for (int k = k0; k < k1; k++) {
        int b = lat(l, k);
        if (b < 0) continue;
        ph_sq(b, x, ym - z / 2, z, dead);
        if (k + 1 < k1) lcd_fill(x + z + 1, ym - 1, g - 2, 2, lc);
        x += z + g;
    }
}
UI_COLD static void ph_strip(void)
{
    int y = PH_STRIP_Y, s = on_preset == 6, ym = y + PH_STRIP_H / 2;
    lcd_fill(0, y, LCD_W, PH_STRIP_H, BG);
    if (s) rframe(PH_STRIP_X, y, PH_STRIP_W, PH_STRIP_H, 10, 2, ACCENT, PANEL, BG);
    else rbox(PH_STRIP_X, y, PH_STRIP_W, PH_STRIP_H, 10, PANEL, BG);
    for (int k = 0; k < 2; k++) chev(LCD_W - 26 + k, ym - 4, 1, s ? ACCENT : DIM);
    uint16_t lc = mix(OFF, DIM, 8);
    int sp = SP(), n0 = lcount(0), W = PH_STRIP_W - 40, x0 = PH_STRIP_X + 12;   /* (the squares: left of the chevron) */
    if (!n0) { const char *e = "No blocks"; text(x0 + (W - lcd_text_width(e, F_SMALL)) / 2, ym - F_SMALL->height / 2, e, DIM, PANEL, F_SMALL); return; }
    int pre = sp >= 0 ? lrank(sp) : n0, post = sp >= 0 ? n0 - 1 - pre : 0, a = lcount(1), bb = lcount(2);
    int lanes = sp < 0 ? 0 : a > bb ? a : bb > 0 ? bb : 1;
    int units = pre + lanes + post, gaps = (pre ? pre - 1 : 0) + (lanes ? lanes - 1 : 0) + (post ? post - 1 : 0);
    int fork = sp < 0 ? 0 : 16 + (pre ? 4 : 0) + (post ? 4 : 0), z = sp < 0 ? 16 : 14, g = 8;
    while (units * z + gaps * g + fork > W && g > 4) g--;  /* too many: closer, then smaller */
    while (units * z + gaps * g + fork > W && z > 6) z--;
    int x = x0 + (W - (units * z + gaps * g + fork)) / 2;
    ph_row(0, 0, pre, x, ym, z, g, lc, 0);
    if (sp < 0) return;
    int off = !is_on(sp);                                  /* the Split off: the rows wait, the signal goes straight by */
    uint16_t rc = off ? mix(OFF, PANEL, 8) : lc;
    x += pre ? pre * (z + g) - g : 0;                      /* (the last block's right edge) */
    int xs = x + (pre ? 4 : 0), xr = xs + 8, xe = xr + lanes * (z + g) - g, xm = xe + 8;   /* split, rows, merge */
    if (pre) lcd_fill(x + 1, ym - 1, xs - x, 2, lc);
    for (int l = 1; l <= 2; l++) {                         /* each row: out of the split, its blocks, into the merge */
        int yy = l == 1 ? ym - 3 - z / 2 : ym + 3 + z / 2, n = l == 1 ? a : bb, xx = n ? xr + n * (z + g) - g : xr;
        ph_seg(xs, ym - 1, xr - 1, yy - 1, rc);
        ph_row(l, 0, n, xr, yy, z, g, rc, off);
        if (xx < xe) lcd_fill(xx + (n ? 1 : -1), yy - 1, xe - xx - (n ? 1 : -1), 2, rc);
        ph_seg(xe, yy - 1, xm, ym - 1, rc);
    }
    if (off) lcd_fill(xs, ym - 1, xm - xs + 2, 2, lc);
    if (post) { lcd_fill(xm + 1, ym - 1, 4, 2, lc); ph_row(0, pre + 1, n0, xm + 5, ym, z, g, lc, 0); }
}
static uint32_t ph_strip_hash(void)
{
    uint32_t h = hu(H0, (uint32_t)(on_preset == 6) | (uint32_t)SP() << 4);
    for (int b = 0; b < NI; b++) h = hu(h, (uint32_t)(lane(b) + 1) | (uint32_t)(lane(b) >= 0 ? lrank(b) : 0) << 4
                                           | (uint32_t)(is_on(b) && !placeholder(b)) << 12 | (uint32_t)bcol(b) << 16);
    return h;
}
static void ph_track(void)                                 /* another preset: the knob hides again */
{
    int cur = P ? P->current() : -1;
    if (cur == ph_cur) return;
    ph_cur = cur;
    ph_pend = -1;                                          /* (a footswitch, MIDI: that one, not the knob's) */
    if (ph() && mode == 0 && on_preset != 3 && on_preset) { on_preset = 0; need_full = 1; }
}
/* ---- response curves (EQ): the page's panel and the Home tile's small one ---------------------------------- */
#define CURVE_Y   68            /* block page: the curve panel, between the card and the rows */
#define CURVE_H   74
#define CV_X      14            /* the plot: 20 Hz .. 20 kHz across (log), +-CV_DB dB */
#define CV_W      292
#define CV_Y      (CURVE_Y + 4)
#define CV_H      (CURVE_H - 8)
#define CV_DB     18.0f
static float cv_hz[CV_W] UI_OCRAM, cv_db[CV_W] UI_OCRAM, cv_ys[CV_W] UI_OCRAM;
static void cv_init(void)
{
    if (cv_hz[0] > 0) return;
    float f = 20.0f;
    for (int i = 0; i < CV_W; i++) { cv_hz[i] = f; f *= 1.02402198f; }   /* 1000^(1/(CV_W-1)) */
}
static int has_curve(int b) { return B[b].curve && B[b].curve->response; }
static float cv_x(float hz) { return (log2_(hz) - log2_(20.0f)) * 0.100343332f * (float)(CV_W - 1); }   /* 1/log2(1000) */
static int cv_dby(float db) { return (int)((float)CV_Y + (float)(CV_H - 1) * 0.5f * (1.0f - db / CV_DB) + 0.5f); }
/* db[0..w-1] in the box (x, y, w, h), +-range dB: the area between 0 dB and the curve in fc (fc == bg: none), then an
 * anti-aliased line th px thick in lc, over bg. ys: the line's y per column (for the handles). */
static void plot(int x, int y, int w, int h, const float *db, float range, uint16_t lc, uint16_t fc, uint16_t bg, float th,
                 float *ys)
{
    float mid = (float)y + (float)(h - 1) * 0.5f, sc = (float)(h - 1) * 0.5f / range;
    int m = (int)(mid + 0.5f);
    for (int i = 0; i < w; i++) {
        float v = mid - db[i] * sc;
        ys[i] = !(v >= (float)y) ? (float)y : v > (float)(y + h - 1) ? (float)(y + h - 1) : v;
    }
    for (int i = 0; i < w; i++) {
        int a = (int)(ys[i] + 0.5f), lo = a < m ? a : m, hi = a < m ? m : a;
        if (fc != bg && hi > lo) lcd_fill(x + i, lo, 1, hi - lo, fc);
        float yc = ys[i], l = i ? 0.5f * (ys[i - 1] + yc) : yc, r = i < w - 1 ? 0.5f * (ys[i + 1] + yc) : yc;
        float t = yc < l ? yc : l, bt = yc > l ? yc : l;
        if (r < t) t = r;
        if (r > bt) bt = r;
        t -= th * 0.5f; bt += th * 0.5f;                   /* pixel p covers [p - 0.5, p + 0.5] */
        for (int p = (int)(t + 0.5f); p <= (int)(bt + 0.5f); p++) {
            if (p < y || p >= y + h) continue;
            float pa = (float)p - 0.5f, pb = (float)p + 0.5f, cov = (bt < pb ? bt : pb) - (t > pa ? t : pa);
            if (cov <= 0.0f) continue;
            uint16_t under = fc != bg && p >= lo && p < hi ? fc : bg;
            lcd_fill(x + i, p, 1, 1, cov >= 1.0f ? lc : mix(under, lc, (int)(cov * 16.0f + 0.5f)));
        }
    }
}
/* an anti-aliased dot of radius r + 0.5 (4 x 4 samples per pixel) over `under` */
static void dot(int cx, int cy, int r, uint16_t c, uint16_t under)
{
    int R = 8 * r + 4;
    for (int dy = -r - 1; dy <= r + 1; dy++)
        for (int dx = -r - 1; dx <= r + 1; dx++) {
            int cv = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    int px = 8 * dx + 2 * sx - 3, py = 8 * dy + 2 * sy - 3;
                    cv += px * px + py * py <= R * R;
                }
            if (cv) lcd_fill(cx + dx, cy + dy, 1, 1, cv == 16 ? c : mix(under, c, cv));
        }
}
static uint32_t curve_hash(int b)                          /* what the curve depends on */
{
    uint32_t h = hu(H0, (uint32_t)is_on(b));
    const struct ui_param *p = PRM(b);
    for (int i = 0, n = NP(b); i < n; i++) h = hf(h, *p[i].v);
    return h;
}
/* the page's panel: grid (0 / +-6 / +-12 dB; 100 Hz, 1 kHz, 10 kHz), the area, the curve, every band's handle; the
 * band the selected row edits is the accent dot */
static void draw_curve(void)
{
    int b = page, on = is_on(b), sp = sel - (B[b].on ? 1 : 0);
    const struct ui_curve *cv = B[b].curve;
    uint16_t lc = on ? bcol(b) : OFF, fc = mix(PANEL, lc, on ? 4 : 2), g1 = mix(PANEL, DIM, 3), g0 = mix(PANEL, DIM, 6);
    cv_init();
    lcd_fill(0, CURVE_Y, LCD_W, CURVE_H + 2, BG);
    rbox(6, CURVE_Y, LCD_W - 12, CURVE_H, 9, PANEL, BG);
    for (int d = -12; d <= 12; d += 6) lcd_fill(CV_X, cv_dby((float)d), CV_W, 1, d ? g1 : g0);
    static const float vf[3] = {100.0f, 1000.0f, 10000.0f};
    static const char *const vl[3] = {"100", "1k", "10k"};
    for (int i = 0; i < 3; i++) {
        int x = CV_X + (int)(cv_x(vf[i]) + 0.5f);
        lcd_fill(x, CV_Y, 1, CV_H, g1);
        text(x + 3, CV_Y - 1, vl[i], g0, PANEL, F_SMALL);   /* at the top: cuts fill the bottom corners */
    }
    static uint32_t resp_h;                                /* the response, again only when the values change */
    static int resp_b = -1;                                /* (not when the selected row moves: scrolling) */
    uint32_t h = curve_hash(b);
    if (b != resp_b || h != resp_h) { cv->response(cv_hz, CV_W, cv_db); resp_b = b; resp_h = h; }
    plot(CV_X, CV_Y, CV_W, CV_H, cv_db, CV_DB, lc, fc, PANEL, 2.0f, cv_ys);
    if (!cv->band) return;
    float hz;
    uint8_t p0, p1;
    int hx = -1;
    for (int i = 0; cv->band(i, &hz, &p0, &p1); i++) {
        int x = (int)(cv_x(hz) + 0.5f);
        x = x < 0 ? 0 : x > CV_W - 1 ? CV_W - 1 : x;
        if (sp >= p0 && sp <= p1) hx = x;
        else dot(CV_X + x, (int)(cv_ys[x] + 0.5f), 2, on ? mix(PANEL, TEXT, 9) : OFF, PANEL);
    }
    if (hx >= 0) {
        int y = (int)(cv_ys[hx] + 0.5f);
        dot(CV_X + hx, y, 5, PANEL, PANEL);
        dot(CV_X + hx, y, 4, ACCENT, PANEL);
    }
}
static uint32_t page_curve_hash(void) { return hu(hu(curve_hash(page), (uint32_t)sel), (uint32_t)NP(page)); }
static uint32_t panel_hash(void)                           /* (v52: the curve's, or the Looper / Drums panel's) */
{
    if (has_curve(page)) return page_curve_hash();
    uint32_t h = hu(H0, (uint32_t)is_on(page) | (uint32_t)B[page].panel << 1);
    if (B[page].panel == UI_PANEL_LOOPER)
        return hu(hu(hu(h, (uint32_t)LPU.state | (uint32_t)LPU.after_dub << 4 | (uint32_t)LPU.pos << 8), (uint32_t)LPU.tenths | (uint32_t)LPU.max << 16),
                  (uint32_t)LPU.peak_gen | (uint32_t)LPU.flags << 16);   /* (build 140: the waveform) */
    return hu(h, (uint32_t)DRU.run | (uint32_t)DRU.pat << 8 | (uint32_t)DRU.steps << 16 | (uint32_t)(DRU.run ? DRU.now : 0) << 24);
}
/* Home: the tile's setting line as a small curve */
static int tile_has_curve(int b) { return has_curve(b) && PF.tiles == 0 && is_on(b) && !placeholder(b); }
static void tile_curve(int b, int x, int y, int w, int h)
{
    float hz[64], db[64], ys[64];
    if (w > 64) w = 64;
    cv_init();
    for (int i = 0; i < w; i++) hz[i] = cv_hz[i * (CV_W - 1) / (w - 1)];
    B[b].curve->response(hz, w, db);
    lcd_fill(x, y + (h - 1) / 2, w, 1, mix(PANEL, DIM, 4));
    plot(x, y, w, h, db, 15.0f, bcol(b), PANEL, PANEL, 1.5f, ys);
}

/* v58: the tiles' layout by how many there are: 4 x 2 as before (the fixed chain is always 8); a free chain of up to 4:
 * 2 x 2, up to 6: 3 x 2 (both taller, two lines each); 9..12: 4 x 3, just the name on the block's colour.
 * Returns the detail: 0 the name only, 1 a line, 2 two lines. */
#define ADD1_W 26               /* v59c: the "+ after" box */
static int add1_col;            /* (tile_geom: the last row is full, so the "+ after" has its own column, right) */
static int tile_geom(int k, int *x, int *y, int *w, int *h)
{
    int n = nchain(), a1 = has_add() && n > 0, t = n + has_add(), cols = 4, rws = 2, d = 1;
    if (CH.free && t <= 4) { cols = 2; d = 2; }
    else if (CH.free && t <= 6) { cols = 3; }              /* (v59: one line under the name: two crowd it) */
    else if (!CH.free && t == 9) cols = 5;                 /* v60e: the fixed chain with the Wah: 5 x 2 */
    else if (t > 8 && !(a1 && n == 8)) { rws = 3; d = 0; }
    if (a1 && n % cols == 0 && cols < 4) { cols++; d = cols == 2 ? 2 : 1; }   /* v59c: the "+ after" on the last block's
                                                              row, not alone on the next: one more column */
    add1_col = a1 && n % cols == 0;                         /* (no room left: its own narrow column) */
    int x0 = TILE_X + (has_add0() ? ADD0_W + LINK_GAP : 0);   /* (v59b: the "+ before" column) */
    *w = (LCD_W - x0 - TILE_X - (add1_col ? ADD1_W + LINK_GAP : 0) - (cols - 1) * LINK_GAP) / cols;
    *h = rws == 3 ? 34 : cols < 4 ? 54 : TILE_H;          /* (build 113: 56; the tiles 3 px lower) */
    *x = x0 + (k % cols) * (*w + LINK_GAP);
    *y = TILE_Y + (k / cols) * (*h + LINK_GAP);
    return d;
}
/* build 83: the Split view: the back arrow's column (left, both rows high), then row A's tiles above, B's below, as
 * many columns as the longer row has blocks (2..4; a narrow "+" after each row's last); 4: just the names */
#define SV_X (TILE_X + ADD0_W + LINK_GAP)
static int sgeom(int l, int k, int *x, int *y, int *w, int *h)
{
    int a = lcount(1), b = lcount(2), cols = a > b ? a : b;
    if (cols < 2) cols = 2;
    *w = (LCD_W - SV_X - TILE_X - ADD1_W - LINK_GAP - (cols - 1) * LINK_GAP) / cols;
    *h = TILE_H;
    *x = SV_X + k * (*w + LINK_GAP);
    *y = TILE_Y + (l - 1) * (TILE_H + LINK_GAP);
    return cols < 4 ? 1 : 0;
}
static int geom(int b, int *x, int *y, int *w, int *h) { return sv ? sgeom(lane(b), posof(b), x, y, w, h) : tile_geom(posof(b), x, y, w, h); }
/* v59: the signal's path between the tiles, in chain order: an arrow across each gap in a row; at a row's end a line
 * down from the last tile, back along the gap under the row, and down into the next row's first tile */
static void link_across(int x, int w, int x2, int ym, uint16_t c)   /* --> from a tile's right edge to the next's left */
{
    int xa = x + w + 1, xb = x2 - 1;
    lcd_fill(xa, ym - 1, xb - xa - 2, 2, c);
    for (int d = 0; d < 3; d++) lcd_fill(xb - 3 + d, ym - 3 + d, 1, 6 - 2 * d, c);
}
static void draw_links(void)
{
    int n = nchain();
    uint16_t c = mix(OFF, DIM, 8);
    if (sv) {                                              /* build 83: along each row */
        for (int l = 1; l <= 2; l++)
            for (int k = 0; k + 1 < lcount(l); k++) {
                int x, y, w, h, x2, y2, w2, h2;
                sgeom(l, k, &x, &y, &w, &h);
                sgeom(l, k + 1, &x2, &y2, &w2, &h2);
                link_across(x, w, x2, y + h / 2, c);
            }
        return;
    }
    if (has_add0()) {                                      /* v59b: the "+ before" -> the first tile */
        int x, y, w, h;
        tile_geom(0, &x, &y, &w, &h);
        int ym = y + h / 2, xa = TILE_X + ADD0_W + 1, xb = x - 1;
        lcd_fill(xa, ym - 1, xb - xa - 2, 2, c);
        for (int d = 0; d < 3; d++) lcd_fill(xb - 3 + d, ym - 3 + d, 1, 6 - 2 * d, c);
    }
    for (int k = 0; k + 1 < n; k++) {
        int x, y, w, h, x2, y2, w2, h2;
        tile_geom(k, &x, &y, &w, &h);
        tile_geom(k + 1, &x2, &y2, &w2, &h2);
        if (y2 == y) {                                     /* the same row: --> across the gap */
            int ym = y + h / 2, xa = x + w + 1, xb = x2 - 1;
            lcd_fill(xa, ym - 1, xb - xa - 2, 2, c);
            for (int d = 0; d < 3; d++) lcd_fill(xb - 3 + d, ym - 3 + d, 1, 6 - 2 * d, c);
        } else {                                           /* the next row: down, back, down */
            int xa = x + w / 2, xb = x2 + w2 / 2, ym = y + h + LINK_GAP / 2 - 1;
            lcd_fill(xa - 1, y + h + 1, 2, ym - y - h, c);
            lcd_fill(xb - 1, ym, xa - xb + 1, 2, c);
            lcd_fill(xb - 1, ym, 2, y2 - 1 - ym, c);
        }
    }
}
#define MTW_TILE 5                /* build 92: a tile's meters, 3 px in from its right (in, out: 3 px each, 1 apart): the
                                   text gives up 5 px (its 7 px margin, then 5: 2 px from the bars) */
static int tile_tw(int w) { return M ? w - MTW_TILE : w; }   /* the width a tile's text may use */
static void tile_info(int b, char *o, int w)
{
    if (placeholder(b)) { put(o, "-"); return; }
    if (b == SP() && is_on(b) && PF.tiles != 2) {           /* build 83: the Split: its rows' blocks */
        char *q = put(o, "A ");
        q = put_u(q, (uint32_t)lcount(1)); q = put(q, ", B "); put_u(q, (uint32_t)lcount(2));
        return;
    }
    if (PF.tiles == 2) { *o = 0; return; }
    if (!is_on(b)) { put(o, "Off"); return; }
    if (PF.tiles == 1) { put(o, "On"); return; }
    if (!NP(b)) { put(o, "On"); return; }
    char v[36];
    fmt_value(v, &PRM(b)[0], *PRM(b)[0].v);
    fit(o, v, F_SMALL, w - 14);
}
static void tile_info2(int b, char *o, int w)              /* v58: a big tile's second line: the next control */
{
    *o = 0;
    if (placeholder(b) || PF.tiles || !is_on(b) || NP(b) < 2 || b == SP()) return;
    const struct ui_param *p = &PRM(b)[1];
    char v[36], t[48], *q = put(t, p->name);
    *q++ = ' ';
    fmt_value(v, p, *p->v);
    put(q, v);
    fit(o, t, F_SMALL, w - 14);
}
static void draw_sv_tile(int which)                      /* build 83: the Split view's back arrow, a row's "+" */
{
    int x, y, w, h, s = page < 0 && sel == which && !on_preset && mode == 0;
    uint16_t c = s ? ACCENT : DIM;
    if (which == SEL_BACK) {
        x = TILE_X; y = TILE_Y; w = ADD0_W; h = 2 * TILE_H + LINK_GAP;
        lcd_fill(x, y, w, h, BG);
        rframe(x, y, w, h, 6, s ? 2 : 1, s ? ACCENT : OFF, BG, BG);
        chev(x + w / 2 - 3, y + h / 2 - 4, -1, c);
        return;
    }
    int l = which == SEL_ADDA ? 1 : 2, n = lcount(l);
    sgeom(l, n ? n - 1 : 0, &x, &y, &w, &h);
    if (n) { x += w + LINK_GAP; w = ADD1_W; }
    lcd_fill(x, y, w, h, BG);
    rframe(x, y, w, h, 6, s ? 2 : 1, s ? ACCENT : OFF, BG, BG);
    if (n) {
        int cx = x + w / 2, cy = y + h / 2;
        lcd_fill(cx - 5, cy - 1, 10, 2, c); lcd_fill(cx - 1, cy - 5, 2, 10, c);
    } else {
        const char *t = l == 1 ? "+ Row A" : "+ Row B";
        text(x + (w - lcd_text_width(t, F_SMALL)) / 2, y + (h - F_SMALL->height) / 2 + 1, t, c, BG, F_SMALL);
    }
}
static void draw_add_tile(int which)                      /* v59b: small: "+" before / after the chain (empty: one) */
{
    if (which >= SEL_ADDA) { draw_sv_tile(which); return; }
    int x, y, w, h;
    tile_geom(which == SEL_ADD0 ? 0 : nchain() ? nchain() - 1 : 0, &x, &y, &w, &h);
    if (which == SEL_ADD0) { x = TILE_X; w = ADD0_W; }
    else if (nchain()) { x += w + LINK_GAP; w = ADD1_W; }   /* (v59c: right after the last block, on its row) */
    int s = page < 0 && sel == which && !on_preset && mode == 0;
    lcd_fill(x, y, w, h, BG);
    rframe(x, y, w, h, 6, s ? 2 : 1, s ? ACCENT : OFF, BG, BG);
    uint16_t c = s ? ACCENT : DIM;
    if (nchain()) {                                        /* a cross, 10 x 10, 2 wide */
        int cx = x + w / 2, cy = y + h / 2;
        lcd_fill(cx - 5, cy - 1, 10, 2, c); lcd_fill(cx - 1, cy - 5, 2, 10, c);
    } else text(x + (w - lcd_text_width("+ Add a block", F_BODY)) / 2, y + (h - F_BODY->height) / 2 + 1, "+ Add a block", c, BG, F_BODY);
}
static int tile_mtr(int b) { return M && b < NI && !placeholder(b); }
/* #79: a block's icon (the chain view's tiles, unless prefs.names), the number of a copy ("Delay 2") in a badge */
static const uint8_t *bicon(int b)
{
    int i = B[b].icon ? B[b].icon : kindof(b) < 8 ? kindof(b) + 1 : 0;
    return !PF.names && i > 0 && i <= (int)(sizeof blk_icon / sizeof blk_icon[0]) ? blk_icon[i - 1] : 0;
}
UI_COLD static int copy_no(int b)
{
    const char *n = B[b].name;
    int l = 0;
    while (n[l]) l++;
    return l >= 2 && n[l - 2] == ' ' && n[l - 1] >= '1' && n[l - 1] <= '9' ? n[l - 1] - '0' : 0;
}
UI_COLD static void badge(int cx, int cy, int k, uint16_t under)  /* a copy's number, 1..9, on a dark dot (r 6) */
{
    static const uint8_t dg[9][7] = {{4, 12, 4, 4, 4, 4, 14}, {14, 17, 1, 2, 4, 8, 31}, {30, 1, 1, 14, 1, 1, 30},
                                     {2, 6, 10, 18, 31, 2, 2}, {31, 16, 30, 1, 1, 17, 14}, {6, 8, 16, 30, 17, 17, 14},
                                     {31, 1, 2, 4, 8, 8, 8}, {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 2, 12}};
    dot(cx, cy, 6, BG, under);
    for (int r = 0; r < 7; r++)
        for (int c = 0; c < 5; c++) if (dg[k - 1][r] >> (4 - c) & 1) lcd_fill(cx - 2 + c, cy - 3 + r, 1, 1, TEXT);
}
UI_COLD static int tile_icon(int b, int x, int y, uint16_t c, uint16_t bg)   /* the icon (and badge) at x, y; its width (0: none) */
{
    const uint8_t *ic = bicon(b);
    if (!ic) return 0;
    icon(x, y, ic, c, bg);
    int k = copy_no(b);
    if (k) badge(x + 20, y + 1, k, bg);
    return k ? 27 : 18;
}
static uint16_t tile_bg(int b, int d, int mv, int on)    /* (a tile's own colour) */
{
    return mv ? ACCENT : d == 0 ? (on ? mix(BG, bcol(b), 10) : TRACK) : on ? PANEL : TRACK;
}
static int tile_sel(int b) { return page < 0 && sel == b && !on_preset && (mode == 0 || mode == MODE_MOVE); }   /* (Home's) */
static uint32_t h_mtile[UI_MAXB + 1];
static void tile_meters(int b)                             /* build 92: input, output, at the tile's right */
{
    int x, y, w, hh, d = geom(b, &x, &y, &w, &hh);
    int mv = tile_sel(b) && mode == MODE_MOVE, on = is_on(b);
    uint16_t bg = tile_bg(b, d, mv, on);
    int y0 = y + (d == 0 ? 7 : 10), y1 = y + hh - 7, xr = x + w - 3;
    meter(xr - 7, y1 - 1, y1 - y0, 3, 1, UI_MTR_B(b), bg, !on || mv);
    meter(xr - 3, y1 - 1, y1 - y0, 3, 1, UI_MTR_B(b) + 1, bg, !on || mv);
    h_mtile[b] = io_hash(b, y1 - y0);
}
static uint32_t tile_mhash(int b) { int x, y, w, hh, d = geom(b, &x, &y, &w, &hh); return io_hash(b, hh - 7 - (d == 0 ? 7 : 10)); }
static void draw_tile(int b)
{
    if (is_add(b) || b == SEL_BACK) { draw_add_tile(b); return; }
    int x, y, w, hh;
    int d = geom(b, &x, &y, &w, &hh);
    int s = tile_sel(b), mv = s && mode == MODE_MOVE, on = is_on(b) && !placeholder(b);
    uint16_t bg = tile_bg(b, d, mv, on), out = BG;      /* (v59: the small tiles' colour darker: the selection frame
                                                              shows) */
    int tw = tile_tw(w);                                   /* (build 92: the meters' room) */
    int ix = x, iy = y, iw = w, ih = hh, r = 7;
    if (s && !mv) { rbox(x, y, w, hh, r, ACCENT, BG); ix += 2; iy += 2; iw -= 4; ih -= 4; r -= 2; out = ACCENT; }
    rbox(ix, iy, iw, ih, r, bg, out);
    char info[36], nm[24];
    if (d == 0) {                                          /* v58: many blocks: the name on the block's colour */
        if (bicon(b)) {                                    /* #79: its icon */
            tile_icon(b, x + (w - (M ? 8 : 0) - 18) / 2, y + (hh - 18) / 2, mv ? BG : on ? TEXT : OFF, bg);
            if (tile_mtr(b)) tile_meters(b);
            return;
        }
        fit(nm, B[b].abbr && lcd_text_width(B[b].name, F_BODY) > tw - 12 ? B[b].abbr : B[b].name, F_BODY, tw - 12);
        text(x + (w - (M ? 8 : 0) - lcd_text_width(nm, F_BODY)) / 2, y + (hh - F_BODY->height) / 2 + 1, nm, mv ? BG : on ? TEXT : OFF, bg, F_BODY);
        if (tile_mtr(b)) tile_meters(b);
        return;
    }
    rbox_rows(ix, iy, iw, ih, r, mv ? ACCENT : on ? bcol(b) : OFF, out, iy, iy + 4);   /* the colour strip */
    tile_info(b, info, tw);
    fit(nm, B[b].abbr && lcd_text_width(B[b].name, F_BODY) > tw - 14 ? B[b].abbr : B[b].name, F_BODY, tw - 14);
    char i2[36];
    if (d == 2) tile_info2(b, i2, tw); else *i2 = 0;
    int two = *i2 && !(tile_has_curve(b) && !mv);          /* v58: a big tile: the name and the first setting on one line
                                                              (it at the right), the second setting under them */
    int ny = PF.tiles == 2 ? y + (hh - F_BODY->height) / 2 + 1 : two ? y + 8 : y + 7, nx;
    if (bicon(b)) nx = x + 7 + tile_icon(b, x + 7, ny + 1, mv ? BG : on ? TEXT : OFF, bg);   /* #79: its icon */
    else nx = text(x + 7, ny, nm, mv ? BG : on ? TEXT : OFF, bg, F_BODY);
    if (tile_has_curve(b) && !mv) tile_curve(b, x + 7, y + 29, tw - 14, hh - 35);
    else if (two) {
        char i1[36];
        fit(i1, info, F_SMALL, x + tw - 7 - nx - 10);
        text_right(x + tw - 7, y + 11, i1, mv ? BG : on ? DIM : OFF, bg, F_SMALL);
        text(x + 7, y + 33, i2, mv ? BG : DIM, bg, F_SMALL);
    } else text(x + 7, y + 30, info, mv ? BG : on ? DIM : OFF, bg, F_SMALL);
    if (tile_mtr(b)) tile_meters(b);
}
static uint32_t tile_hash(int b)
{
    int s = page < 0 && sel == b && !on_preset;
    if (is_add(b) || b == SEL_BACK)
        return hu(hu(H0, (uint32_t)nchain() | 0x5A00u | (uint32_t)b << 16 | (uint32_t)lcount(1) << 24 | (uint32_t)lcount(2) << 28),
                  (uint32_t)s);
    char info[36];
    int x, y, w, hh;
    geom(b, &x, &y, &w, &hh);
    w = tile_tw(w);
    tile_info(b, info, w);
    uint32_t h = hs(hs(hu(H0, (uint32_t)posof(b) | (uint32_t)is_on(b) << 5 | (uint32_t)w << 8), info), B[b].name);
    tile_info2(b, info, w);
    h = hs(h, info);
    if (tile_has_curve(b)) h = hu(h, curve_hash(b));
    return hu(h, (uint32_t)s | (uint32_t)(mode == MODE_MOVE) << 1);
}
static void draw_tiles(int all)                            /* every tile in the chain, then the Add tile */
{
    for (int b = 0; b < NI; b++) {
        if (posof(b) < 0) continue;
        uint32_t h = tile_hash(b);
        if (all || h != h_tile[b]) { draw_tile(b); h_tile[b] = h; }
        else if (tile_mtr(b) && tile_mhash(b) != h_mtile[b]) tile_meters(b);   /* build 92: just the meters */
    }
    for (int a = SEL_ADD; a <= SEL_BACK; a++) {
        if (sv ? a < SEL_ADDA || (a != SEL_BACK && !s_add(a == SEL_ADDA ? 1 : 2)) : a > SEL_ADD0 || (a == SEL_ADD ? !has_add() : !has_add0())) continue;
        uint32_t h = tile_hash(a);
        if (all || h != h_tile[a]) { draw_tile(a); h_tile[a] = h; }
    }
}

/* ---- block page ----------------------------------------------------------------------------------- */
static int has_on(int b) { return B[b].on != 0; }
static int has_rm(int b) { return CH.free && CH.remove && b < NI && in_chain(b); }   /* v58: "Remove from chain" */
static int rows(int b) { return (has_on(b) ? 1 : 0) + NP(b) + has_rm(b); }
static int has_panel(int b) { return has_curve(b) || B[b].panel; }   /* (v52: the Looper / Drums status panel too) */
/* build 154: the block pages' dials (Settings > Appearance > Block Controls: Dials): the sliding controls as a strip
 * of dials in one line, fixed at the top (under the card and any panel) or the bottom of the screen; the other rows
 * (lists, switches, Remove) scroll in the space left. DL: the page's layout, from dl_update (draw_all, ui_refresh,
 * page_input). Knob order: Back, the card, then the dials left to right and the rows (top), or the rows, the dials. */
static struct {
    int8_t on, pg, nd, nl, narrow, bottom;   /* on: this page shows dials; nd dials, nl rows (Remove counted); narrow:
                                                1 the dials only, 2 each its name and value at its right (a panel
                                                above: lower), 0 under it; 0 and 1: a line under them for one */
    int16_t sy, sh, x0, cell, R, ry0, nvis;  /* the strip's top and height, its first cell and their width, the dial's
                                                radius; the rows' top and how many show */
    int8_t di[PRM_MAX + 1], li[PRM_MAX + 1];  /* by parameter (then Remove): its dial (-1: a row), its row (-1: a dial) */
} DL = {0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {0}, {0}};
static int dl_last = -1;                      /* (narrow: the dial the line under them shows when the knob is away) */
UI_COLD static int dl_on(void) { return DL.on && DL.pg == page; }
UI_COLD static int row_y0(void) { return dl_on() ? DL.ry0 : has_panel(page) ? CURVE_Y + CURVE_H + 4 : ROW_Y; }   /* below the panel: 3 rows */
UI_COLD static int vis_rows(void) { return dl_on() ? DL.nvis : has_panel(page) ? 3 : VIS_ROWS; }
UI_COLD static int dl_dial(int pi) { return dl_on() && pi >= 0 && pi <= PRM_MAX && DL.di[pi] >= 0; }   /* parameter pi is a dial */
UI_COLD static int dl_li(int pi) { return dl_on() && pi >= 0 && pi <= PRM_MAX ? DL.li[pi] : pi; }      /* its place among the rows */

/* ---- v52: the Looper and Drums pages' panels (in the curve's place) ------------------------------------------ */
static const char *const loop_st[6] = {"Empty", "Recording", "Playing", "Overdubbing", "Stopped", "Armed"};
static void tenths_s(char *o, unsigned t) { put(put_d1(o, (int)t), " s"); }
static void draw_looper_panel(void)
{
    int b = page, on = is_on(b), st = LPU.state % 6, y = CURVE_Y;
    uint16_t sc = st == 1 || st == 5 ? RED : st == 2 ? GREEN : st == 3 ? ACCENT : DIM;
    lcd_fill(0, y, LCD_W, CURVE_H + 2, BG);
    rbox(6, y, LCD_W - 12, CURVE_H, 9, PANEL, BG);
    int cx = 24, cy = y + 17;                              /* the state's sign: a dot, a triangle, a square, a ring */
    if (st == 1 || st == 3) { dot(cx, cy, 6, sc, PANEL); if (st == 3) dot(cx, cy, 3, PANEL, sc); }
    else if (st == 2) for (int r = 0; r < 14; r++) { int d = r < 7 ? r : 13 - r; lcd_fill(cx - 5, cy - 7 + r, 2 * d + 1, 1, sc); }
    else if (st == 4) rbox(cx - 6, cy - 6, 12, 12, 2, sc, PANEL);
    else if (st == 5) { dot(cx, cy, 6, sc, PANEL); dot(cx, cy, 4, PANEL, sc); }   /* (build 140: armed: a ring) */
    else { dot(cx, cy, 6, OFF, PANEL); dot(cx, cy, 4, PANEL, OFF); }
    text(38, y + 3, loop_st[st], st ? TEXT : DIM, PANEL, F_TITLE);
    char t[24];
    if (st == 5) text_right(302, y + 11, "waits to record", DIM, PANEL, F_SMALL);
    else if (st) {
        char *o = t;
        if (LPU.flags & 3) { o = put(o, LPU.flags & 1 ? "rev " : ""); o = put(o, LPU.flags & 2 ? "1/2 " : ""); }
        tenths_s(o, LPU.tenths);
        text_right(302, y + 9, t, st == 1 ? RED : TEXT, PANEL, F_BODY);
    }
    else { char *o = put(t, "up to "); o = put_u(o, LPU.max); put(o, " s"); text_right(302, y + 11, t, DIM, PANEL, F_SMALL); }
    int bx = 18, bw = LCD_W - 36, by = y + 37;              /* where it plays (recording: how full it is) */
    int f = st == 1 ? (LPU.max ? (int)((uint32_t)bw * LPU.tenths / (10u * LPU.max)) : 0) : st && st != 5 ? bw * (LPU.pos + 1) / 256 : 0;
    if (f > bw) f = bw;
    if (LPU.peak && LPU.npeak && st >= 1 && st <= 4) {     /* build 140: the loop's waveform, the part played lit */
        int mid = y + 39, hh = 6;
        uint16_t lit = st == 1 ? RED : st == 4 ? DIM : bcol(b);
        lcd_fill(bx, mid - hh, bw, 2 * hh + 1, PANEL);
        for (int x = 0; x < bw; x++) {
            int p = LPU.peak[(uint32_t)x * LPU.npeak / (uint32_t)bw], h = (p * hh + 127) / 255;
            lcd_fill(bx + x, mid - h, 1, 2 * h + 1, x < f ? lit : TRACK);
        }
    } else {
        rbox(bx, by, bw, 6, 3, TRACK, PANEL);
        if (f >= 6) rbox(bx, by, f, 6, 3, st == 1 ? RED : st == 4 ? DIM : bcol(b), TRACK);
    }
    char l[32], r[32];
    put(put(l, "Left: "), loop_label(0));
    put(put(r, "Right: "), loop_label(1));
    uint16_t hc = on ? TEXT : DIM;                         /* what the footswitches do (dim: not in Looper mode) */
    int xl = text(18, y + 50, l, hc, PANEL, F_SMALL), wr = lcd_text_width(r, F_SMALL);
    text(302 - wr, y + 50, r, hc, PANEL, F_SMALL);
    const char *m = "hold: undo / clear";                  /* (between them, where it fits) */
    int wm = lcd_text_width(m, F_SMALL), xm = (xl + 302 - wr - wm) / 2;
    if (on && xm >= xl + 10) text(xm, y + 50, m, DIM, PANEL, F_SMALL);
}
static const char *const voice_nm[UI_DRUM_VOICES] = {"Kick", "Snare", "Hat", "Open", "Rim"};
static void draw_drums_panel(void)
{
    int b = page, y = CURVE_Y, n = DRU.steps;
    lcd_fill(0, y, LCD_W, CURVE_H + 2, BG);
    rbox(6, y, LCD_W - 12, CURVE_H, 9, PANEL, BG);
    if (!DRU.mark || !n) return;
    int used[UI_DRUM_VOICES], nv = 0;
    for (int v = 0; v < UI_DRUM_VOICES; v++) {
        int any = 0;
        for (int i = 0; i < n && !any; i++) any = DRU.mark(DRU.pat, v, i) != '.';
        if (any) used[nv++] = v;
    }
    if (!nv) return;
    int gx = 62, gw = LCD_W - 16 - gx, rh = 58 / nv > 16 ? 16 : 58 / nv, gy = y + (CURVE_H - rh * nv) / 2;
    int live = DRU.run && is_on(b), pb = DRU.per_beat ? DRU.per_beat : 4;
    uint16_t col = is_on(b) ? bcol(b) : DIM;
    if (live) {                                            /* the step playing: a column behind it */
        int x0 = gx + DRU.now % n * gw / n, x1 = gx + (DRU.now % n + 1) * gw / n;
        rbox(x0 - 1, gy - 3, x1 - x0 + 1, rh * nv + 5, 3, SEL, PANEL);
    }
    for (int k = 0; k < nv; k++) {
        int v = used[k], ry = gy + k * rh;
        text(16, ry + rh / 2 - 9, voice_nm[v], DIM, PANEL, F_SMALL);
        for (int i = 0; i < n; i++) {
            int x0 = gx + i * gw / n, x1 = gx + (i + 1) * gw / n, w = x1 - x0 - 2, cur = live && i == DRU.now % n;
            uint16_t under = cur ? SEL : PANEL;
            char m = DRU.mark(DRU.pat, v, i);
            if (m == '.') {
                uint16_t c = i % pb ? mix(under, TRACK, 12) : mix(under, DIM, 6);   /* (each beat's first step: lighter) */
                lcd_fill(x0 + w / 2, ry + rh / 2 - 1, 2, 2, c);
                continue;
            }
            int h = m == 'o' ? rh / 2 : rh - 3;
            uint16_t c = m == 'X' ? col : m == 'x' ? mix(under, col, 11) : mix(under, col, 6);
            if (cur) c = mix(c, TEXT, 8);
            rbox(x0, ry + (rh - h) / 2, w > 2 ? w : 2, h, w > 6 ? 2 : 1, c, under);
        }
    }
}
static void draw_panel(void)
{
    if (has_curve(page)) draw_curve();
    else if (B[page].panel == UI_PANEL_LOOPER) draw_looper_panel();
    else if (B[page].panel == UI_PANEL_DRUMS) draw_drums_panel();
}
static int row_param(int b, int r) { return r - (has_on(b) ? 1 : 0); }   /* < 0: the header card */
/* build 92 (#19): a chain block's page: its In and Out meters in the card, left of On / Off */
#define CM_LEN 52               /* (the bars) */
static int card_mtr(int b) { return M && b < NI && in_chain(b); }
static int card_mx(int b) { return (has_on(b) ? LCD_W - 14 - 44 - 12 : LCD_W - 16) - CM_LEN; }   /* the bars' left */
static int card_tw(int b, int w) { return card_mtr(b) ? card_mx(b) - lcd_text_width("Out", F_SMALL) - 6 - 12 - (28 + (KO(UI_KO_ON) ? BACK_W + 6 : 0)) : w; }
static uint32_t h_mcard;
static uint32_t card_mhash(int b) { return io_hash(b, CM_LEN); }
static void card_meters(int b)
{
    int x = card_mx(b), on = is_on(b);
    for (int k = 0; k < 2; k++) {
        int ty = CARD_Y + 4 + k * 17;
        meter(x, ty + 8, CM_LEN, 3, 0, UI_MTR_B(b) + k, PANEL, !on);
    }
    h_mcard = card_mhash(b);
}
static void card_title(int b, char *o)                     /* the card's big line: a type / model / IR, else "" */
{
    *o = 0;
    if (NP(b) && PRM(b)[0].fmt == UI_LIST) { char v[36]; fmt_value(v, &PRM(b)[0], *PRM(b)[0].v); fit(o, v, F_BODY, card_tw(b, KO(UI_KO_ON) ? 160 : 200)); }
}
UI_COLD static void draw_card(void)
{
    int b = page, s = sel == 0 && has_on(b) && !editing, o = KO(UI_KO_ON) ? BACK_W + 6 : 0;   /* v62b: Back, left */
    lcd_fill(0, CARD_Y, LCD_W, CARD_H + 2, BG);
    if (o) back_btn(6, CARD_Y, CARD_H, sel < 0, BG);
    if (s) rframe(6 + o, CARD_Y, LCD_W - 12 - o, CARD_H, 9, 2, ACCENT, PANEL, BG);
    else rbox(6 + o, CARD_Y, LCD_W - 12 - o, CARD_H, 9, PANEL, BG);
    rbox(14 + o, CARD_Y + 8, 5, CARD_H - 16, 2, is_on(b) ? bcol(b) : OFF, PANEL);
    char t[36];
    card_title(b, t);
    if (t[0]) {
        text(28 + o, CARD_Y + 3, B[b].name, DIM, PANEL, F_SMALL);
        text(28 + o, CARD_Y + 19, t, TEXT, PANEL, F_BODY);
    } else {
        char nm[36];
        fit(nm, B[b].name, F_TITLE, card_tw(b, 260));      /* (build 92: the meters' room) */
        text(28 + o, CARD_Y + 7, nm, TEXT, PANEL, F_TITLE);
    }
    if (card_mtr(b)) {                                     /* build 92 */
        int x = card_mx(b);
        text_right(x - 6, CARD_Y + 4, "In", DIM, PANEL, F_SMALL);
        text_right(x - 6, CARD_Y + 21, "Out", DIM, PANEL, F_SMALL);
        card_meters(b);
    }
    if (has_on(b)) {
        int on = is_on(b), w = 44, x = LCD_W - 14 - w, y = CARD_Y + 11;
        rbox(x, y, w, 20, 10, on ? bcol(b) : OFF, PANEL);
        const char *l = on ? "On" : "Off";
        text(x + (w - lcd_text_width(l, F_SMALL)) / 2, y + 2, l, on ? BG : TEXT, on ? bcol(b) : OFF, F_SMALL);
    }
}
UI_COLD static uint32_t card_hash(void)
{
    char t[36];
    card_title(page, t);
    return hs(hu(hs(hu(H0, (uint32_t)is_on(page)), t), (uint32_t)(sel == 0 && !editing) | (uint32_t)(sel < 0) << 1), B[page].name);
}
/* build 92 (#19): a page of rows with meters (the Mixer): row pi's meter, under its bar (-1: none) */
static int row_mtr(int pi)
{
    if (!M || !M->rows || !M->row_mtr || page < 0 || PRM0(page) != M->rows || pi < 0 || pi >= NP(page)) return -1;
    return M->row_mtr[pi];
}
#define RM_X 112
#define RM_W 116
static uint32_t h_mrow[32];
UI_COLD static void row_meter(int r)
{
    int pi = row_param(page, r), vis = pi - rtop, m = row_mtr(pi);
    if (m < 0 || vis < 0 || vis >= vis_rows()) return;
    int y = row_y0() + vis * ROW_H;
    meter(RM_X, y + 16, RM_W, 3, 0, m, sel == r ? SEL : BG, 0);
    h_mrow[r & 31] = mtr1_hash(m, RM_W);
}
UI_COLD static void draw_dial(int r, int pi);
UI_COLD static void draw_prow(int r)                               /* a control row (r: page row, >= 1 with on/off) */
{
    int b = page, pi = row_param(b, r), vis = dl_li(pi) - rtop;
    if (pi >= 0 && pi < NP(b) && dl_dial(pi)) { draw_dial(r, pi); return; }   /* build 154 */
    if (pi < 0 || vis < 0 || vis >= vis_rows() || pi >= NP(b) + has_rm(b)) return;
    int y = row_y0() + vis * ROW_H, s = sel == r, ed = s && editing;
    uint16_t bg = s ? SEL : BG;
    lcd_fill(0, y, LCD_W - 4, ROW_H - 2, BG);
    if (s) { rbox(3, y, LCD_W - 10, ROW_H - 2, 7, SEL, BG); row_mark(y, ROW_H - 2); }
    if (pi == NP(b)) {                                     /* v58: the Remove row */
        text(14, y + 3, "Remove from chain", TEXT, bg, F_BODY);
        text_right(308, y + 3, "Remove", RED, bg, F_BODY);
        return;
    }
    const struct ui_param *p = &PRM(b)[pi];
    if (p->fmt == UI_ACTION) {                             /* #98: a button (Learn Normalize): its text at the right */
        char t[36];
        const char *l = rlab(p, 0);
        fit(t, l ? l : "", F_BODY, 170);
        text(14, y + 3, p->name, TEXT, bg, F_BODY);
        text_right(308, y + 3, t, TEXT, bg, F_BODY);
        return;
    }
    float v = *p->v;
    char buf[36];
    fmt_value(buf, p, v);
    text(14, y + 3, p->name, p->readonly & UI_RO ? DIM : TEXT, bg, F_BODY);
    if (p->fmt == UI_LIST || p->fmt == UI_ONOFF) {
        char t[36];
        fit(t, buf, F_BODY, 170);
        int xr = p->fmt == UI_LIST ? 296 : 308;
        text_right(xr, y + 3, t, ed ? ACCENT : TEXT, bg, F_BODY);
        if (p->fmt == UI_LIST) {
            chev(xr - lcd_text_width(t, F_BODY) - 12, y + 9, -1, ed ? ACCENT : OFF);
            chev(303, y + 9, 1, ed ? ACCENT : OFF);
        }
        return;
    }
    int w = 116, h = ed ? 6 : 4, fw = (int)(frac(p, v) * (float)w + 0.5f), my = row_mtr(pi) >= 0;
    int by = y + 13 - (my ? 2 : 0);                        /* (build 92: a meter under it: both centred) */
    lcd_fill(112, by - h / 2, fw, h, ed ? ACCENT : (p->readonly & UI_RO ? DIM : bcol(b)));
    lcd_fill(112 + fw, by - h / 2, w - fw, h, TRACK);
    text_right(308, y + 3, buf, ed ? ACCENT : TEXT, bg, F_BODY);
    if (my) row_meter(r);
}
UI_COLD static uint32_t prow_hash(int r)
{
    int pi = row_param(page, r), li = dl_li(pi);
    if (pi < 0 || pi > NP(page)) return 0;
    if (pi == NP(page)) return hu(hu(H0, 0x52u | (uint32_t)(sel == r) << 8), (uint32_t)(li - rtop));   /* (Remove) */
    const struct ui_param *p = &PRM(page)[pi];
    if (dl_dial(pi)) li = 0x1000 + DL.di[pi];              /* (build 154: a dial: its place in the strip) */
    if (p->fmt == UI_ACTION) {                             /* (#98: a button: its text, which changes by itself) */
        const char *l = rlab(p, 0);
        return hu(hu(hs(hs(H0, p->name), l ? l : ""), (uint32_t)(sel == r)), (uint32_t)(li - rtop));
    }
    return hu(hu(hf(hs(H0, p->name), *p->v), (uint32_t)(sel == r) | (uint32_t)editing << 1), (uint32_t)(li - rtop));
}
UI_COLD static void page_scrollbar(void)
{
    int vr = vis_rows(), y0 = row_y0(), n = dl_on() ? DL.nl : NP(page), h = vr * ROW_H - 2;
    lcd_fill(LCD_W - 3, y0, 3, h, BG);
    if (n <= vr) return;
    int th = h * vr / n, ty = y0 + (h - th) * rtop / (n - vr);
    lcd_fill(LCD_W - 3, ty, 3, th, DIM);
}

/* ---- lists: presets (SYS: load) and SAVE ------------------------------------------------------------ */
#define LO() (KO(UI_KO_ON) ? -1 : 0)                      /* v62b: the first knob stop: Back (knob only) or row 0 */

/* ---- build 154: the dials (see DL above) ------------------------------------------------------------------------- */
UI_COLD static int is_dialf(int fmt) { return fmt != UI_LIST && fmt != UI_ONOFF && fmt != UI_ACTION && fmt != UI_HEAD && fmt != UI_GO; }
UI_COLD static void dl_update(void)
{
    if (DL.pg != page) dl_last = -1;
    DL.on = 0; DL.nd = 0; DL.pg = (int8_t)page;
    if (page < 0 || mode) return;
    int n = NP(page), rm = has_rm(page), nd = 0, nl = 0;
    const struct ui_param *p = PRM(page);
    int mixer = M && M->rows && PRM0(page) == M->rows;    /* (the Mixer keeps its rows: a meter under each) */
    if (n + rm > PRM_MAX + 1) return;
    for (int i = 0; i < n + rm; i++) {
        int d = PF.dials && !mixer && i < n && is_dialf(p[i].fmt);
        DL.di[i] = (int8_t)(d ? nd++ : -1);
        DL.li[i] = (int8_t)(d ? -1 : nl++);
    }
    if (!nd) return;
    DL.nd = (int8_t)nd; DL.nl = (int8_t)nl; DL.bottom = (int8_t)(PF.dial_pos != 0);
    int top = has_panel(page) ? CURVE_Y + CURVE_H + 4 : ROW_Y, cell = (LCD_W - 20) / nd;
    if (cell < 46) return;                                 /* (build 155: too many to fit (the EQs): sliders) */
    int nar = has_panel(page) ? (cell >= 96 ? 2 : 1) : 0;  /* (a panel: little room left) */
    int R = nar ? 12 : cell / 2 - 5, mr = nar ? 12 : 13;
    if (R > mr) R = mr;
    DL.cell = (int16_t)cell; DL.R = (int16_t)R; DL.narrow = (int8_t)nar;
    DL.sh = (int16_t)(nar == 2 ? 42 : nar ? 2 * R + 27 : 2 * R + 60);   /* (build 155: the line under them, all) */
    if (nar != 2 && dl_last < 0) for (int i = 0; i < n && dl_last < 0; i++) if (DL.di[i] >= 0) dl_last = i;
    DL.x0 = (int16_t)(10 + (LCD_W - 20 - cell * nd) / 2);
    if (DL.bottom) { DL.sy = (int16_t)(LCD_H - DL.sh - 2); DL.ry0 = (int16_t)top; DL.nvis = (int16_t)((DL.sy - top) / ROW_H); }
    else { DL.sy = (int16_t)(top - 2); DL.ry0 = (int16_t)(DL.sy + DL.sh + 3); DL.nvis = (int16_t)((LCD_H - DL.ry0 + 2) / ROW_H); }
    if (DL.nvis < 1) DL.nvis = 1;
    DL.on = 1;
}
/* the knob's next stop on a page with dials: Back, the card, then the dials and the rows (top) or the rows, the dials */
UI_COLD static int dl_step(int s, int turn)
{
    int8_t o[PRM_MAX + 4];
    int n = 0, h = has_on(page), np = NP(page) + has_rm(page);
    if (LO() < 0) o[n++] = -1;
    if (h) o[n++] = 0;
    for (int g = 0; g < 2; g++)
        for (int i = 0; i < np && i <= PRM_MAX; i++)
            if ((DL.di[i] >= 0) == (g == DL.bottom)) o[n++] = (int8_t)(i + h);
    int k = 0;
    while (k < n - 1 && o[k] != s) k++;
    k += turn;
    return o[k < 0 ? 0 : k >= n ? n - 1 : k];
}
UI_COLD static float sqrt_(float x)                                /* (no libm: a guess from the bits, two Newton steps) */
{
    if (x <= 0) return 0;
    union { float f; uint32_t i; } u = {x};
    u.i = 0x1fbd1df5u + (u.i >> 1);
    float r = u.f;
    r = 0.5f * (r + x / r);
    return 0.5f * (r + x / r);
}
UI_COLD static float atan2_(float y, float x)                      /* (about 1e-5 rad) */
{
    float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, mx = ax > ay ? ax : ay, mn = ax > ay ? ay : ax;
    if (mx == 0) return 0;
    float a = mn / mx, q = a * a, r = ((-0.0464964749f * q + 0.15931422f) * q - 0.327622764f) * q * a + a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0) r = 3.14159274f - r;
    return y < 0 ? -r : r;
}
UI_COLD static float sin_(float a)                                 /* (about 1e-3) */
{
    while (a > 3.14159274f) a -= 6.28318548f;
    while (a < -3.14159274f) a += 6.28318548f;
    float y = 1.27323954f * a - 0.405284735f * a * (a < 0 ? -a : a);
    return 0.225f * (y * (y < 0 ? -y : y) - y) + y;
}
UI_COLD static int cov16(float c) { return c <= 0 ? 0 : c >= 1 ? 16 : (int)(c * 16.0f + 0.5f); }
/* a dial, as the Manager's: a ring (270 degrees, open at the bottom) lit from f0 (its start, or the middle of a control
 * either side of 0: pan, a boost / cut) to f in colour arc, a face and a pointer; anti-aliased, on bg */
UI_COLD static void dial(int cx, int cy, int R, float f, float f0, uint16_t arc, uint16_t bg)
{
    float lo = f < f0 ? f : f0, hi = f < f0 ? f0 : f;
    float t = R >= 10 ? 3.0f : 2.0f, ri = (float)R - t, rb = ri - (R >= 10 ? 2.5f : 1.5f), hw = R >= 10 ? 0.9f : 0.6f;
    float a = 2.35619449f + f * 4.71238898f, px = sin_(a + 1.57079637f), py = sin_(a);   /* (y down: clockwise) */
    uint16_t face = mix(bg, TEXT, 2);
    for (int y = -R - 1; y <= R + 1; y++)
        for (int x = -R - 1; x <= R + 1; x++) {
            float fx = (float)x, fy = (float)y, r = sqrt_(fx * fx + fy * fy);
            if (r > (float)R + 0.6f) continue;
            uint16_t c = bg;
            int k = cov16(rb + 0.5f - r);                  /* the face */
            if (k) c = mix(c, face, k);
            float pr = fx * px + fy * py, pp = fx * py - fy * px;   /* the pointer: along, across */
            if (pp < 0) pp = -pp;
            if (pr > rb * 0.15f && pr < rb - 0.3f && (k = cov16(hw + 0.5f - pp))) c = mix(c, TEXT, k);
            float d = r - ri < (float)R - r ? r - ri : (float)R - r;   /* the ring */
            if ((k = cov16(d + 0.5f))) {
                float u = atan2_(fy, fx) - 2.35619449f;
                if (u < 0) u += 6.28318548f;
                u *= 0.212206591f;                         /* (/ 270 degrees) */
                if (u <= 1.0f) c = mix(c, u >= lo && u <= hi && hi > lo ? arc : TRACK, k);
            }
            lcd_fill(cx + x, cy + y, 1, 1, c);
        }
}
UI_COLD static void draw_dial(int r, int pi)
{
    const struct ui_param *p = &PRM(page)[pi];
    int x = DL.x0 + DL.di[pi] * DL.cell, w = DL.cell, R = DL.R, s = sel == r, ed = s && editing, nar = DL.narrow;
    int y = DL.sy + 2, h = nar == 1 ? 2 * R + 6 : nar ? DL.sh - 4 : 2 * R + 40;   /* (wide: the line under them apart) */
    uint16_t bg = ed ? SEL : PANEL, vc = ed ? ACCENT : p->readonly & UI_RO ? DIM : TEXT;
    if (s) dl_last = pi;
    lcd_fill(x, y, w, h, PANEL);
    if (s) rframe(x + 1, y, w - 2, h, w > 30 ? 7 : 4, 2, ACCENT, bg, PANEL);
    float f0 = p->min < 0 && p->max > 0 && !is_log(p->fmt) ? frac(p, 0) : 0.0f;   /* (either side of 0: from the middle) */
    dial(nar == 2 ? x + 8 + R : x + w / 2, nar == 2 ? y + h / 2 : y + 3 + R, R, frac(p, *p->v), f0, ed ? ACCENT : p->readonly & UI_RO ? DIM : bcol(page), bg);
    if (nar == 1) return;
    char v[36], t[36];
    fmt_value(v, p, *p->v);
    if (nar == 2) {                                        /* (beside it: the name, the value) */
        int tx = x + 2 * R + 16, tw = x + w - 6 - tx;
        fit(t, p->name, F_SMALL, tw);
        text(tx, y + 2, t, DIM, bg, F_SMALL);
        fit(t, v, F_SMALL, tw);
        text(tx, y + 19, t, vc, bg, F_SMALL);
        return;
    }
    if (lcd_text_width(v, F_SMALL) > w - 6) for (char *c = v; *c; c++) if (*c == ' ' && c != v) { *c = 0; break; }   /* (no room: no unit) */
    fit(t, v, F_SMALL, w - 6);
    text(x + (w - lcd_text_width(t, F_SMALL)) / 2, y + 2 * R + 6, t, vc, bg, F_SMALL);
    fit(t, p->name, F_SMALL, w - 6);
    text(x + (w - lcd_text_width(t, F_SMALL)) / 2, y + 2 * R + 21, t, DIM, bg, F_SMALL);
}
/* the line under the dials (build 155: all but the side layout): the full name and value of the one the knob is on */
static uint32_t h_dro;
UI_COLD static int dro_pi(void)                           /* the dial the line shows: the knob's, else the last (-1) */
{
    int pi = row_param(page, sel);
    if (sel >= 0 && dl_dial(pi) && pi < NP(page)) return pi;
    return dl_dial(dl_last) && dl_last < NP(page) ? dl_last : -1;
}
UI_COLD static uint32_t dro_hash(void)
{
    int pi = dro_pi();
    if (pi < 0) return 1;
    const struct ui_param *p = &PRM(page)[pi];
    return hu(hf(hs(H0, p->name), *p->v), (uint32_t)editing | (uint32_t)(row_param(page, sel) == pi) << 1);
}
UI_COLD static void dl_readout(void)
{
    int y = DL.sy + DL.sh - 18, pi = dro_pi();
    lcd_fill(10, y, LCD_W - 20, 17, PANEL);
    h_dro = dro_hash();
    if (pi < 0) return;
    const struct ui_param *p = &PRM(page)[pi];
    int on = row_param(page, sel) == pi;
    char v[36], t[36];
    fmt_value(v, p, *p->v);
    int vw = lcd_text_width(v, F_SMALL);
    fit(t, p->name, F_SMALL, LCD_W - 44 - vw);
    int xe = text(16, y, t, DIM, PANEL, F_SMALL);
    if (p->readonly & UI_MODEL) {                          /* #98: kept by the model, not the preset: said so */
        fit(t, " - saved to the model", F_SMALL, LCD_W - 44 - vw - (xe - 16));
        text(xe, y, t, OFF, PANEL, F_SMALL);
    }
    text_right(LCD_W - 16, y, v, on && editing ? ACCENT : on ? TEXT : DIM, PANEL, F_SMALL);
}
UI_COLD static void dl_strip(void)                         /* the strip's panel (draw_all; the dials: draw_prow) */
{
    rbox(6, DL.sy, LCD_W - 12, DL.sh, 8, PANEL, BG);
    if (DL.narrow != 2) dl_readout();
}
static int back_on(void)                                   /* the knob is on Back */
{
    if (mode == MODE_SETTINGS) return ssel < 0;
    if (mode == MODE_PICK || mode == MODE_LOAD || mode == MODE_SAVE) return lsel < 0;
    return !mode && page >= 0 && sel < 0;
}
static uint16_t lrow_bg(int y, int s)                      /* a list row's background (selected: a box, a mark); its colour */
{
    lcd_fill(0, y, LCD_W - 8, LROW_H - 2, BG);
    if (s) { rbox(3, y, LCD_W - 12, LROW_H - 2, 7, SEL, BG); row_mark(y, LROW_H - 2); }
    return s ? SEL : BG;
}
static int title_line(const char *t, const char *right)   /* returns where the title ends */
{
    lcd_fill(0, ST_H, LCD_W, LROW_Y - ST_H, BG);
    int x0 = 12;
    if (KO(UI_KO_ON) && mode != MODE_NAME) { back_btn(6, TITLE_Y - 1, 28, back_on(), BG); x0 = 6 + BACK_W + 8; }   /* v62b */
    int x = text(x0, TITLE_Y, t, TEXT, BG, F_TITLE);
    if ((mode == MODE_SETTINGS || mode == MODE_PICK) && msg_ticks) {   /* messages here, not over the rows */
        char m[48];
        fit(m, msg, F_SMALL, 308 - x - 12);
        text_right(308, TITLE_Y + 9, m, ACCENT, BG, F_SMALL);
    } else if (right && x + 10 + lcd_text_width(right, F_SMALL) <= 308)   /* (v62b: if it fits; build 104: always) */
        text_right(308, TITLE_Y + 9, right, DIM, BG, F_SMALL);
    lcd_fill(12, LROW_Y - 4, LCD_W - 24, 1, PANEL);
    return x;
}
static void list_row(int i)
{
    int r = i - ltop;
    if (r < 0 || r >= LIST_ROWS || i >= P->count) return;
    int y = LROW_Y + r * LROW_H, s = lsel == i;
    uint16_t bg = lrow_bg(y, s);
    char num[4], buf[36];
    two(num, i + 1);
    text(14, y + 6, num, s ? ACCENT : DIM, bg, F_SMALL);
    const char *nm = P->name(i);
    int star = nm && P->current() == i && P->edited() && !PF.edited_word;   /* v60g */
    if (nm) {
        fit(buf, nm, F_BODY, star ? 180 : 190);
        int x = text(42, y + 4, buf, TEXT, bg, F_BODY);
        if (star) text(x + 2, y + 4, "*", ACCENT, bg, F_BODY);
    } else text(42, y + 4, "Empty", OFF, bg, F_BODY);
    if (P->current() == i) {
        if (P->edited() && PF.edited_word) text_right(288, y + 6, "edited", ACCENT, bg, F_SMALL);
        lcd_fill(296, y + 11, 6, 6, ACCENT);
    }
}
/* a list's scrollbar: n rows, `rows` of them shown from top (rh high each, from y0) */
static void scrollbar(int n, int rows, int top, int y0, int rh)
{
    int x = LCD_W - 5, h = rows * rh - 2;
    lcd_fill(x, y0, 3, h, n > rows ? TRACK : BG);
    if (n <= rows) return;
    int th = h * rows / n, ty = y0 + (h - th) * top / (n - rows);
    lcd_fill(x, ty, 3, th, DIM);
}
static int lrows(void);
static void list_centre(int n)                             /* ltop: the list (n rows) around lsel */
{
    ltop = lsel - lrows() / 2;
    if (ltop > n - lrows()) ltop = n - lrows();
    if (ltop < 0) ltop = 0;
}
static void draw_list(void)
{
    char right[24], *o = right;
    if (mode == MODE_LOAD) { int cur = P->current(); if (cur >= 0) { o = put_u(o, (uint32_t)cur + 1); o = put(o, " of "); put_u(o, (uint32_t)P->count); }   /* (v59h: was a fixed 20) */ else right[0] = 0; }
    else put(o, KO(UI_KO_ON) ? "Press: name it" : "SAVE again: store here");
    title_line(mode == MODE_LOAD ? "Presets" : "Save to", right);
    lcd_fill(0, LROW_Y, LCD_W, LCD_H - LROW_Y, BG);
    for (int i = ltop; i < ltop + LIST_ROWS; i++) list_row(i);
    scrollbar(P->count, LIST_ROWS, ltop, LROW_Y, LROW_H);
}
static uint32_t list_hash(void)
{
    uint32_t h = hu(hu(hu(H0, (uint32_t)lsel), (uint32_t)ltop), (uint32_t)P->current() | (uint32_t)P->edited() << 8);
    h = hu(h, P->gen());
    return h;
}

/* ---- Name page ------------------------------------------------------------------------------------- */
static int name_len(void) { int n = NAME_LEN; while (n > 0 && nbuf[n - 1] == ' ') n--; return n; }
static void name_cell(int i)
{
    int x = NCELL_X + i * NCELL, c = i == ncur;
    uint16_t bg = c ? ACCENT : i < name_len() ? SEL : PANEL;
    rbox(x, NAME_CELL_Y, NCELL - 1, 26, 3, bg, BG);
    char s[2] = {nbuf[i], 0};
    if (nbuf[i] != ' ') text(x + (NCELL - 1 - lcd_text_width(s, F_BODY)) / 2, NAME_CELL_Y + 3, s, c ? BG : TEXT, bg, F_BODY);
}
static void name_preview(void)
{
    char buf[NAME_LEN + 1];
    int n = name_len();
    for (int i = 0; i < n; i++) buf[i] = nbuf[i];
    buf[n] = 0;
    lcd_fill(0, 54, LCD_W, F_TITLE->height, BG);
    text(NCELL_X, 54, n ? buf : "(no name)", n ? TEXT : OFF, BG, F_TITLE);
}
static void draw_name(void)
{
    char t[24] = "Name for ";
    two(t + 9, nslot + 1);
    int ko = KO(UI_KO_ON) != 0;
    title_line(t, ko ? "Hold: store" : "SAVE: store");
    lcd_fill(0, LROW_Y, LCD_W, LCD_H - LROW_Y, BG);
    name_preview();
    for (int i = 0; i < NAME_LEN; i++) name_cell(i);
    text(NCELL_X, 132, "Turn: letter   Press: next letter", DIM, BG, F_SMALL);
    text(NCELL_X, 152, ko ? "Footswitches: move the cursor" : "Footswitches: move   SYS: delete letter", DIM, BG, F_SMALL);
    text(NCELL_X, 172, ko ? "Hold: store, delete a letter, back" : "SAVE: store   HOME: back", DIM, BG, F_SMALL);
}

/* ---- the picker: a list setting of a block page (amp model, cab IR, OD/FX type) as a scrolling list -------- */
static void message(const char *a, const char *b);
/* v59c: an empty slot in the preset list: "New preset NN": a free chain (empty) or the fixed chain */
static volatile float new_v;
static int new_slot;
static char new_title[24];
static const char *lab_new(int i) { return i ? "Fixed chain (the eight blocks)" : "Free chain (empty)"; }
static const struct ui_param new_p = {new_title, &new_v, 0, 1, 1, UI_LIST, 0, lab_new};
static void pick_open(const struct ui_param *p, int ret);
/* v62: knob only: a hold on the Name page: Store / Delete letter / Back (SAVE, SYS and HOME there) */
static volatile float nopt_v;
static const char *lab_nopt(int i) { static const char *const t[3] = {"Store the preset", "Delete letter", "Back to the list"}; return t[i < 0 || i > 2 ? 0 : i]; }
static const struct ui_param nopt_p = {"Preset name", &nopt_v, 0, 2, 1, UI_LIST, 0, lab_nopt};
static void name_opts(void) { nopt_v = -1.0f; pick_open(&nopt_p, MODE_NAME); }   /* (-1: none marked as in use) */
static void name_commit(void);
static void name_cut(void);
static void save_list_back(void)                           /* the Name page -> the save list, on its slot (the picker
                                                              may have had lsel) */
{
    mode = MODE_SAVE; lsel = nslot; list_centre(P->count);
    need_full = 1;
}
static const struct ui_param *pick_param;                  /* the setting; lsel / ltop: the list */
static int pick_ret;                                       /* the mode to go back to: 0 (block page) or Settings */
static const struct ui_param *pick_p(void) { return pick_param; }
static int pick_set(void) { return pick_ret == MODE_SETTINGS; }   /* build 104: a Settings list: rows as Settings' */
static int lrows(void) { return mode == MODE_PICK && pick_set() ? (s_bottom() - SR_Y) / SR_H : LIST_ROWS; }
static int pick_n(void) { return iround(pick_p()->max - pick_p()->min) + 1; }
static int pick_empty(int i) { ui_label_p = pick_p(); const char *l = pick_p()->label ? pick_p()->label(i) : "?"; return l[0] == 'N' && l[1] == 'o' && l[2] == 'n' && l[3] == 'e' && !l[4]; }
/* build 104: a Settings list's row i at y: its label (a tick: the value now; "Default") */
UI_COLD static void pick_srow(int i, int y)
{
    const struct ui_param *p = pick_p();
    int s = lsel == i;
    uint16_t bg = BG;
    lcd_fill(0, y, LCD_W - 8, SR_H, BG);
    if (s) { sel_box(y, SR_H); bg = SEL; }
    y += SR_TY;
    ui_label_p = p;
    char b[36];
    lab_cut(b, p->label ? p->label(i + iround(p->min)) : "?");
    int x = text(SR_TX, y + 1, b, s ? ACCENT : TEXT, bg, F_BODY);
    if (ISDEF && ISDEF(p->v, p->min + (float)i) == 1) text(x + 8, y + 3, "Default", DIM, bg, F_SMALL);
    if (iround(*p->v - p->min) == i) tick(SR_VR - 10, y + 7, ACCENT);
}
static void pick_row(int i)
{
    int r = i - ltop;
    if (r < 0 || r >= lrows() || i >= pick_n()) return;
    if (pick_set()) { pick_srow(i, SR_Y + r * SR_H); return; }
    const struct ui_param *p = pick_p();
    int y = LROW_Y + r * LROW_H, s = lsel == i, cur = iround(*p->v - p->min) == i;
    uint16_t bg = lrow_bg(y, s);
    ui_label_p = p;
    const char *l = p->label ? p->label(i + iround(p->min)) : "?";
    char num[4], buf[36];
    if (l[0] == 'U' && l[1] == 'S' && l[2] == 'B') put(num, "U");   /* the USB upload */
    else two(num, i + 1);
    text(14, y + 6, num, s ? ACCENT : DIM, bg, F_SMALL);
    if (pick_empty(i)) text(42, y + 4, "Empty", OFF, bg, F_BODY);
    else { fit(buf, l, F_BODY, 230); text(42, y + 4, buf, TEXT, bg, F_BODY); }
    if (cur) lcd_fill(296, y + 11, 6, 6, ACCENT);
}
static void draw_pick(void)
{
    title_line(pick_p()->name, pick_set() ? (KO(UI_KO_ON) ? "Hold: back" : "HOME: cancel")
                                          : page >= 0 && pick_ret != MODE_NAME ? B[page].name : "");
    lcd_fill(0, LROW_Y, LCD_W, LCD_H - LROW_Y, BG);
    for (int i = ltop; i < ltop + lrows(); i++) pick_row(i);
    if (pick_set()) {                                      /* build 104: the option's help line */
        scrollbar(pick_n(), lrows(), ltop, SR_Y, SR_H);
        if (lsel >= 0 && s_helpbar()) { ui_label_p = pick_p(); const char *l = pick_p()->label(lsel + iround(pick_p()->min)); char b[36]; lab_cut(b, l); help_bar(b, lab_help(l)); }
        return;
    }
    scrollbar(pick_n(), LIST_ROWS, ltop, LROW_Y, LROW_H);
}
static uint32_t pick_hash(void)
{
    uint32_t h = hu(hu(hu(H0, (uint32_t)lsel), (uint32_t)ltop), (uint32_t)iround(*pick_p()->v));
    return msg_ticks ? hs(h, msg) : h;
}
static void pick_open(const struct ui_param *p, int ret)
{
    pick_param = p; pick_ret = ret; mode = MODE_PICK; editing = 0; sedit = 0;
    lsel = iround(*p->v - p->min);
    if (lsel < 0) lsel = 0;                                /* a value outside the list (an EQ's "Custom") */
    if (lsel > pick_n() - 1) lsel = pick_n() - 1;
    list_centre(pick_n());
    need_full = 1;
}
static void pick_close(void) { mode = pick_ret; editing = 0; need_full = 1; }
static void pick_input(int turn, int press, int back)
{
    if (back || (press && lsel < 0)) {                     /* (v62b: Back pressed) */
        pick_close();
        if (pick_param == &new_p) {                        /* v59c: back to the preset list, on that slot */
            lsel = new_slot; list_centre(P->count);
        }
        return;
    }
    if (turn) {
        lsel += turn;
        if (lsel < LO()) lsel = LO();
        if (lsel >= pick_n()) lsel = pick_n() - 1;
        if (lsel < ltop) ltop = lsel < 0 ? 0 : lsel;
        if (lsel >= ltop + lrows()) ltop = lsel - lrows() + 1;
    }
    if (press) {
        if (pick_param == &nopt_p) {                       /* v62: the Name page's options */
            mode = MODE_NAME; editing = 0; need_full = 1;
            if (lsel == 0) name_commit();
            else if (lsel == 1) name_cut();
            else save_list_back();
            return;
        }
        if (pick_empty(lsel)) { message("Nothing saved there", ""); return; }
        *pick_p()->v = pick_p()->min + (float)lsel;
        if (pick_param == &new_p) {                        /* v59c: make it, then Home */
            int fr = lsel == 0;
            char num[4];
            two(num, new_slot + 1);
            mode = 0; page = -1; editing = 0; on_preset = 1; need_full = 1;
            if (P->create(new_slot, fr)) message("Could not create preset ", num);
            else message(num, fr ? " new: a free chain, empty: + adds blocks" : " new: the fixed chain");
            return;
        }
        pick_close();
    }
}
/* the selected row, if a hold turns it into a list: a list setting (block page or Settings), not being edited */
static const struct ui_param *pick_row_held(void)
{
    const struct ui_param *p = 0;
    if (mode == MODE_SETTINGS && sgrp >= 0 && G[sgrp].p && !sedit && ssel >= 0 && ssel < G[sgrp].n) p = &G[sgrp].p[ssel];
    else if (!mode && page >= 0 && !editing && sel >= 0) {
        int pi = row_param(page, sel);
        if (pi >= 0 && pi < NP(page)) p = &PRM(page)[pi];
    }
    return p && p->fmt == UI_LIST && !(p->readonly & UI_RO) ? p : 0;
}

/* ---- Settings (build 104): the home (cards, or a list), a group's page of rows (section headings, a help bar), a page
 * of lines (Info, the monitors). Only the main loop draws it and it needn't be fast: UI_COLD (it runs from flash). */
#define INFO_ROWS 7
#define INFO_H    24
#define SH_H      21            /* a section heading (build 104: room above it) */
#define HELP_H    38            /* the help bar at the bottom */
#define SV_N      12            /* rows drawn at most (their hashes) */
#define LIGHT     mix(DIM, TEXT, 9)   /* values, rows that belong to the one above */
#define SCARD_X   9             /* the home's cards: 3 a row, 3 rows on screen (more: it scrolls by a row; stop = the top row) */
#define SCARD_W   96
#define SCARD_Y   54
#define SCARD_H   52
#define SCARD_GAP 4
#define SCARD_C   3
#define SCARD_R   3
static int xret_s;                                         /* a page opened from Settings: the row to come back to */
static const char *rlab(const struct ui_param *p, int k) { ui_label_p = p; return p->label ? p->label(k) : 0; }   /* (build 104:
                                                              actions and UI_GO rows too) */
static int G_lines(int g) { return g >= 0 && !G[g].p && !G[g].page; }
static int is_info(void) { return G_lines(sgrp); }
static int (*s_line(void))(int, char *, char *) { return G[sgrp].line ? G[sgrp].line : INFO; }
static int is_card(int g) { return G[g].icon != 0; }
UI_COLD static int ncards(void) { int n = 0; for (int g = 0; g < NG; g++) n += is_card(g); return n; }
UI_COLD static int card_g(int k) { for (int g = 0; g < NG; g++) if (is_card(g) && !k--) return g; return -1; }
UI_COLD static int card_of(int g) { int k = 0; for (int i = 0; i < g && i < NG; i++) k += is_card(i); return k; }
static int s_grid(void) { return sgrp < 0 && !ppage && !PF.set_list; }
UI_COLD static int info_count(void)
{
    char l[48], v[48];
    int n = 0;
    while (s_line() && n < 128 && s_line()(n, l, v) != UI_INFO_END) n++;
    return n;
}
UI_COLD static int s_rows(void) { return sgrp < 0 ? ncards() : is_info() ? info_count() : G[sgrp].n; }
static const struct ui_param *s_param(int r) { return &G[sgrp].p[r]; }
static int s_head(int r) { return sgrp >= 0 && G[sgrp].p && G[sgrp].p[r].fmt == UI_HEAD; }
static int s_rh(int r) { return s_head(r) ? SH_H : SR_H; }
/* a list's label, up to a help line after a tab (copied: 31 characters at most) */
UI_COLD static void lab_cut(char *o, const char *l)
{
    int i = 0;
    for (; l[i] && l[i] != '\t' && i < 31; i++) o[i] = l[i];
    o[i] = 0;
}
UI_COLD static const char *lab_help(const char *l) { while (*l && *l != '\t') l++; return *l ? l + 1 : 0; }
/* the help bar: Settings rows of a group with help, a Settings list whose labels have it */
UI_COLD static int s_helpbar(void)
{
    if (mode == MODE_PICK) { ui_label_p = pick_param; return pick_param->label && lab_help(pick_param->label(iround(pick_param->min))); }
    return sgrp >= 0 && G[sgrp].p && G[sgrp].help;
}
static int s_bottom(void) { return s_helpbar() ? LCD_H - HELP_H : LCD_H - 2; }   /* (build 109: rows down to the help
                                                              bar: 1 px apart, as rows are; it was 2 px short of a row) */
UI_COLD static const char *line_of(char *b, const char *t, int w)   /* as much of t as fits w px (to a space) into b;
                                                              returns the rest */
{
    int n = 0, cut = -1;
    for (; t[n] && n < 47; n++) {
        b[n] = t[n]; b[n + 1] = 0;
        if (lcd_text_width(b, F_SMALL) > w) break;
        if (t[n] == ' ') cut = n;
    }
    b[n] = 0;
    if (!t[n]) return t + n;
    if (cut < 0) cut = n;
    b[cut] = 0;
    return t + cut + (t[cut] == ' ');
}
UI_COLD static void help_bar(const char *title, const char *t)   /* the selected row's help, on two lines at most */
{
    int y = LCD_H - HELP_H;
    char b[48];
    lcd_fill(0, y, LCD_W, HELP_H, BG);
    rbox(SR_BX, y, LCD_W - 2 * SR_BX, HELP_H - 3, 7, PANEL, BG);
    t = line_of(b, t ? t : title, LCD_W - 2 * SR_TX);
    text(SR_TX, *t ? y + 3 : y + 10, b, TEXT, PANEL, F_SMALL);
    if (*t) { line_of(b, t, LCD_W - 2 * SR_TX); text(SR_TX, y + 18, b, TEXT, PANEL, F_SMALL); }
}
/* a parent row (the one a UI_DEP row belongs to) is 0 / Off: the row is dimmed */
UI_COLD static int s_dim(int r)
{
    const struct ui_param *p = s_param(r);
    int f = p->readonly & (UI_DEP | UI_DEPN), q = r - 1;
    if (!f) return 0;
    while (q >= 0 && ((G[sgrp].p[q].readonly & (UI_DEP | UI_DEPN)) || G[sgrp].p[q].fmt == UI_HEAD)) q--;
    if (q < 0 || !G[sgrp].p[q].v) return 0;
    int on = *G[sgrp].p[q].v - G[sgrp].p[q].min > 0.5f;
    return f & UI_DEP ? !on : on;
}
UI_COLD static void s_scroll(void)
{
    if (sgrp < 0 && !PF.set_list) {                        /* the cards: ssel's row on screen */
        int r = ssel < 0 ? 0 : ssel / SCARD_C;
        if (r < stop) stop = r;
        if (r >= stop + SCARD_R) stop = r - SCARD_R + 1;
        return;
    }
    if (is_info() || ssel < 0) { if (ssel < 0) stop = 0; return; }
    int top = ssel > 0 && s_head(ssel - 1) ? ssel - 1 : ssel;   /* (its heading with it) */
    if (top < stop) stop = top;
    for (;;) {
        int y = SR_Y;
        for (int r = stop; r <= ssel; r++) y += s_rh(r);
        if (y <= s_bottom() || stop >= top) break;
        stop++;
    }
}
/* the first row a stop from r in direction d (headings are no stop); r if none */
UI_COLD static int s_step(int r, int d)
{
    int n = s_rows();
    for (int q = r + d; q >= 0 && q < n; q += d) if (!s_head(q)) return q;
    return r;
}
static void tick(int x, int y, uint16_t c)                  /* a check mark, 10 x 8 */
{
    for (int k = 0; k < 3; k++) lcd_fill(x + k, y + 4 + k, 2, 2, c);
    for (int k = 0; k < 6; k++) lcd_fill(x + 3 + k, y + 6 - k, 2, 2, c);
}
/* an 18 x 18 icon of 2-bit coverage in colour c over bg (the cards, a group's title) */
UI_COLD static void icon(int x, int y, const uint8_t *ic, uint16_t c, uint16_t bg)
{
    lcd_window(x, y, 18, 18);
    for (int i = 0; i < 18 * 18; i++) { int a = ic[i >> 2] >> (2 * (i & 3)) & 3; lcd_put(a ? mix(bg, c, a == 3 ? 16 : a * 6) : bg); }
}
/* one row at y: in a group (a heading, a setting, a button, a row that opens a group) or the home's list */
UI_COLD static void set_row(int r, int y)
{
    int h = s_rh(r), s = ssel == r, ed = s && sedit;
    lcd_fill(0, y, LCD_W - 8, h, BG);
    if (s_head(r)) { text(SR_TX, y + 5, s_param(r)->name, DIM, BG, F_SMALL); return; }
    uint16_t bg = BG;
    if (s) { sel_box(y, h); bg = SEL; }
    y += SR_TY;
    if (sgrp < 0) {                                        /* the home as a list */
        int g = card_g(r);
        text(SR_TX, y + 1, G[g].name, TEXT, bg, F_BODY);
        if (G[g].page && G[g].page->on) {                 /* a page (global EQ): its On / Off */
            int on = *G[g].page->on > 0.5f;
            text_right(SR_VR - 13, y + 3, on ? "On" : "Off", on ? GREEN : DIM, bg, F_SMALL);
        }
        chev(SR_VR - 5, y + 7, 1, s ? ACCENT : OFF);
        return;
    }
    const struct ui_param *p = s_param(r);
    int dim = s_dim(r), x = SR_TX, dep = p->readonly & (UI_DEP | UI_DEPN);
    if (dep) { lcd_fill(SR_TX + 2, y + 3, 1, 8, OFF); lcd_fill(SR_TX + 2, y + 10, 7, 1, OFF); x = SR_TX + 14; }
    int info = p->fmt == UI_ACTION && (p->readonly & UI_RO);   /* (a line of text: MIDI > Incoming's built-ins) */
    dim |= info && p->max > 0.5f;
    int xe = text(x, y + 1, p->name, dim ? OFF : p->readonly & UI_RO && !info ? DIM : dep ? LIGHT : TEXT, bg, F_BODY);
    if (ISDEF && p->v && p->fmt != UI_ACTION && p->fmt != UI_GO && ISDEF(p->v, *p->v) == 0) rbox(xe + 5, y + 9, 5, 5, 2, ACCENT, bg);
    char buf[36], t[36];
    if (p->fmt == UI_ACTION || p->fmt == UI_GO) { const char *l = rlab(p, 0); put(buf, l ? l : ""); }
    else fmt_value(buf, p, *p->v);
    int xr = SR_VR, go = (p->fmt == UI_GO || p->fmt == UI_ACTION) && !info;
    if (go || ed) { chev(SR_VR - 5, y + 7, 1, ed || s ? ACCENT : OFF); xr = SR_VR - 13; }
    fit(t, buf, F_BODY, xr - xe - (ed ? 22 : 10));
    text_right(xr, y + 1, t, dim ? OFF : ed || s ? ACCENT : LIGHT, bg, F_BODY);
    if (ed) chev(xr - lcd_text_width(t, F_BODY) - 11, y + 7, -1, ACCENT);
}
UI_COLD static uint32_t row_hash(int r)
{
    uint32_t h = hu(hu(H0, (uint32_t)r), (uint32_t)(ssel == r) | (uint32_t)(ssel == r && sedit) << 1);
    if (sgrp < 0) { int g = card_g(r); return G[g].page && G[g].page->on ? hu(h, *G[g].page->on > 0.5f) : h; }
    const struct ui_param *p = s_param(r);
    if (p->fmt == UI_HEAD) return h;
    h = hu(h, (uint32_t)s_dim(r));
    if (p->fmt == UI_ACTION || p->fmt == UI_GO) { const char *l = rlab(p, 0); return l ? hs(h, l) : h; }
    if (ISDEF) h = hu(h, (uint32_t)ISDEF(p->v, *p->v));
    if (p->fmt == UI_LIST) { char b[36]; fmt_value(b, p, *p->v); h = hs(h, b); }   /* (a label that changes: Outgoing's count) */
    return hf(h, *p->v);
}
static uint16_t info_colour(int c)
{
    return c == UI_INFO_DIM ? DIM : c == UI_INFO_GOOD ? GREEN : c == UI_INFO_WARN ? ACCENT : c == UI_INFO_USB ? USBBLUE : TEXT;
}
UI_COLD static void info_row(int i)
{
    int vis = i - stop, y = LROW_Y + vis * INFO_H;
    if (vis < 0 || vis >= INFO_ROWS) return;
    char l[48], v[48], t[48];
    lcd_fill(0, y, LCD_W - 8, INFO_H, BG);
    int c = s_line() ? s_line()(i, l, v) : UI_INFO_END;
    if (c == UI_INFO_END) return;
    text(SR_TX, y + 1, l, DIM, BG, F_BODY);
    fit(t, v, F_BODY, SR_VR - SR_TX - lcd_text_width(l, F_BODY) - 10);
    text_right(SR_VR, y + 1, t, info_colour(c), BG, F_BODY);
}
UI_COLD static uint32_t info_hash(int i)
{
    char l[48], v[48];
    int c = s_line() ? s_line()(i, l, v) : UI_INFO_END;
    return c == UI_INFO_END ? 0 : hs(hs(hu(H0, (uint32_t)c), l), v);
}
/* a card of the home: k (its icon in its colour, its text on one or two lines) */
UI_COLD static void card(int k)
{
    int g = card_g(k), row = k / SCARD_C - stop, s = ssel == k;
    if (g < 0 || row < 0 || row >= SCARD_R) return;
    int x = SCARD_X + k % SCARD_C * (SCARD_W + SCARD_GAP), y = SCARD_Y + row * (SCARD_H + SCARD_GAP);
    uint16_t c = G[g].color ? G[g].color : ACCENT, bg = s ? mix(PANEL, c, 4) : PANEL;
    rbox(x, y, SCARD_W, SCARD_H, 8, bg, BG);
    icon(x + (SCARD_W - 18) / 2, y + 3, G[g].icon, c, bg);
    char ln[2][48];                                        /* its name, on two lines if it needs them */
    const char *t = line_of(ln[0], G[g].name, SCARD_W - 10);
    int n = *t ? 2 : 1;
    if (*t) line_of(ln[1], t, SCARD_W - 10);
    for (int j = 0; j < n; j++)
        text(x + (SCARD_W - lcd_text_width(ln[j], F_SMALL)) / 2, y + (n == 1 ? 27 : 19 + 16 * j), ln[j], s ? c : TEXT, bg, F_SMALL);
}
static uint32_t h_srow[SV_N], h_sbot;                     /* (h_sbot: the help bar, the cards' line under them) */
UI_COLD static uint32_t set_hash(void)                     /* what the page is (rows are hashed one by one) */
{
    uint32_t h = hu(hu(hu(H0, ((uint32_t)sgrp + 1u) | (uint32_t)(ssel < 0) << 16 | (uint32_t)sdep << 20), (uint32_t)stop), (uint32_t)s_rows());
    return msg_ticks ? hs(h, msg) : h;                     /* (a message is shown in the title line) */
}
UI_COLD static void settings_rows(int all)
{
    if (s_grid()) {                                        /* the cards (only those that changed: a turn is quick) */
        for (int k = stop * SCARD_C, v = 0, n = ncards(); k < n && v < SCARD_C * SCARD_R; k++, v++) {
            uint32_t h = hu(hu(H0, (uint32_t)k), (uint32_t)(ssel == k));
            if (all || h != h_srow[v]) { card(k); h_srow[v] = h; }
        }
        int g = ssel >= 0 ? card_g(ssel) : -1;
        if (!all && (uint32_t)g == h_sbot) return;
        h_sbot = (uint32_t)g;
        char tb[48];
        lcd_fill(0, LCD_H - 20, LCD_W, 20, BG);
        if (g >= 0 && G[g].desc) { line_of(tb, G[g].desc, LCD_W - 24); text(12, LCD_H - 19, tb, DIM, BG, F_SMALL); }
        return;
    }
    if (is_info()) {
        for (int v = 0; v < INFO_ROWS; v++) {
            uint32_t h = info_hash(stop + v);
            if (all || h != h_srow[v]) { info_row(stop + v); h_srow[v] = h; }
        }
        return;
    }
    int y = SR_Y, n = s_rows(), v = 0;
    for (int r = stop; r < n && v < SV_N && y + s_rh(r) + (s_head(r) ? SR_H : 0) <= s_bottom(); r++, v++) {   /* (a
                                                              heading only with its first row: build 106) */
        uint32_t h = hu(row_hash(r), (uint32_t)y);
        if (all || h != h_srow[v]) { set_row(r, y); h_srow[v] = h; }
        y += s_rh(r);
    }
    if (all) lcd_fill(0, y, LCD_W - 8, s_bottom() - y, BG);
    if (s_helpbar() && ssel < n) {                         /* the selected row's help (build 109: the back button's too,
                                                              not an empty space) */
        uint32_t h = hu(hu(H0, (uint32_t)ssel), (uint32_t)sgrp);
        if (all || h != h_sbot) {
            char b[40];
            if (ssel < 0) put(put(b, "Back to "), sdep > 0 ? G[sstk_g[sdep - 1]].name : "Settings");
            help_bar(ssel < 0 ? b : s_param(ssel)->name, ssel < 0 ? 0 : G[sgrp].help[ssel]);
            h_sbot = h;
        }
    }
}
UI_COLD static void s_scrollbar(void)                      /* build 108: a page taller than the screen: where it is
                                                              (in pixels: headings are lower than rows) */
{
    int n = s_rows(), tot = 0, off = 0, vis = s_bottom() - SR_Y, x = LCD_W - 5;
    for (int r = 0; r < n; r++) { if (r == stop) off = tot; tot += s_rh(r); }
    if (tot <= vis) return;
    if (off > tot - vis) off = tot - vis;
    int th = vis * vis / tot;
    lcd_fill(x, SR_Y, 3, vis, TRACK);
    lcd_fill(x, SR_Y + (vis - th) * off / (tot - vis), 3, th, DIM);
}
UI_COLD static void draw_settings(void)
{
    const char *tt = sgrp < 0 ? "Settings" : G[sgrp].name;
    char tb[48];                                           /* (line_of: 48) */
    if (ppage == 2) tt = "Menu";
    else if (ppage && sgrp <= 0) { int cur = P ? P->current() : -1; fit(tb, cur >= 0 && P->name(cur) ? P->name(cur) : "No preset", F_TITLE, 196); tt = tb; }
    int ic = !ppage && sgrp >= 0 && G[sgrp].icon;          /* a card's page: its icon by the title */
    if (ic) { put(tb, "     "); put(tb + 5, tt); tt = tb; }   /* (room for it) */
    int tx = title_line(tt, KO(UI_KO_ON) ? (sgrp < 0 || (ppage && sdep == 0) ? "Hold: close" : "Hold: back") : sgrp < 0 ? "SYS: close" : "HOME: back");
    if (ic) icon(KO(UI_KO_ON) ? 48 : 12, TITLE_Y + 5, G[sgrp].icon, G[sgrp].color ? G[sgrp].color : ACCENT, BG);
    if (sgrp >= 0 && G[sgrp].line == 0 && is_info()) logo(tx + 10, TITLE_Y + 1, 24);   /* Info: the mark */
    lcd_fill(0, LROW_Y - 2, LCD_W, LCD_H - LROW_Y + 2, BG);
    settings_rows(1);
    if (!s_grid() && !is_info()) s_scrollbar();
    if (s_grid()) { int n = (ncards() + SCARD_C - 1) / SCARD_C; scrollbar(n, SCARD_R, stop, SCARD_Y, SCARD_H + SCARD_GAP); return; }
    if (is_info()) {
        scrollbar(s_rows(), INFO_ROWS, stop, LROW_Y, INFO_H);
        if (G[sgrp].help && G[sgrp].help[0]) { line_of(tb, G[sgrp].help[0], LCD_W - 24); text(12, LCD_H - 18, tb, DIM, BG, F_SMALL); }
        return;
    }
}

/* ---- whole screens ----------------------------------------------------------------------------------- */
static void draw_toast(void)                              /* a message on pages without the bottom bar */
{
    if (!msg_ticks || mode == MODE_SETTINGS || mode == MODE_PICK || (page < 0 && (mode == 0 || mode == MODE_MOVE))) return;
    char t[48];
    fit(t, msg, F_BODY, LCD_W - 28);
    rbox(6, BAR_Y, LCD_W - 12, BAR_H, 8, PANEL, BG);
    text(14, BAR_Y + 2, t, ACCENT, PANEL, F_BODY);
}

static void page_clamp(void)                               /* a block page with fewer rows than before: on the last */
{
    if (mode || page < 0) return;
    int r = rows(page);
    if (sel >= r) { sel = r > 0 ? r - 1 : 0; editing = 0; need_full = 1; }
}
static int layout_sig(void)                                /* Home's layout (tiles and their places) */
{
    int g = ntiles() | CH.free << 8 | sv << 9 | ph() << 22 | PF.names << 23;
    if (SP() >= 0) g |= lcount(1) << 10 | lcount(2) << 13 | s_add(1) << 16 | s_add(2) << 17 | (nall() & 15) << 18;
    return g;
}
static void draw_all(void)
{
    page_clamp();
    if (ppage && mode != MODE_SETTINGS && !(mode == MODE_PICK && pick_ret == MODE_SETTINGS)) pp_end();
    lcd_fill(0, 0, LCD_W, LCD_H, BG);
    draw_status(); h_status = status_hash();
    if (mode == MODE_NAME) draw_name();
    else if (mode == MODE_SETTINGS) { draw_settings(); h_info = set_hash(); }   /* (rows: h_srow) */
    else if (mode == MODE_PICK) { draw_pick(); h_list = pick_hash(); }
    else if (mode == MODE_LOAD || mode == MODE_SAVE) { draw_list(); h_list = list_hash(); }
    else if (page < 0) {                                  /* Home (and moving a block) */
        ph_track();
        if (ph()) { ph_top(); h_name = ph_top_hash(); ph_strip(); h_strip = ph_strip_hash(); h_ntiles = layout_sig(); }
        else { fix_sel(); draw_pname(); h_name = pname_hash(); draw_tiles(1); draw_links(); h_ntiles = layout_sig(); }
        draw_bar(); h_bar = bar_hash();
    } else {
        dl_update();                                       /* (build 154: the dials) */
        int pi = row_param(page, sel), li = dl_li(pi);
        if (pi < 0) rtop = 0;                              /* (the card, Back: the rows from the top) */
        else if (li >= 0) {                                /* (a row: shown; a dial: they stay) */
            if (li < rtop) rtop = li;
            if (li >= rtop + vis_rows()) rtop = li - vis_rows() + 1;
        }
        if (rtop < 0) rtop = 0;
        draw_card(); h_row[0] = card_hash();
        if (has_panel(page)) { draw_panel(); h_curve = panel_hash(); }
        if (dl_on()) dl_strip();
        for (int r = has_on(page) ? 1 : 0; r < rows(page); r++) { draw_prow(r); h_row[r & 31] = prow_hash(r); }
        page_scrollbar();
    }
    draw_toast();
    need_full = 0;
}

static void message(const char *a, const char *b)
{
    char *o = put(msg, a);
    put(o, b);
    msg_ticks = PF.msg_ticks ? PF.msg_ticks : 1;          /* (refreshes: 50 ms each) */
    if (suspended) return;                                 /* (shown when the UI is back) */
    if (page < 0 && (mode == 0 || mode == MODE_MOVE)) { draw_bar(); h_bar = bar_hash(); }
    else draw_toast();
}
static void not_built(const char *name) { message(name, ": not built yet"); }

/* ---- behaviour ------------------------------------------------------------------------------------- */
void ui_init(const struct ui_block *blocks, int n)
{
    NI = n > UI_MAXB ? UI_MAXB : n;
    NB = NI > 8 ? 8 : NI;
    for (int i = 0; i < NI; i++) BB[i] = blocks[i];
    page = -1; sel = 0; editing = 0; need_full = 1; on_preset = 1; rtop = 0;
}

static void list_open(int m)
{
    int cur = P->current();
    mode = m; editing = 0;
    lsel = cur >= 0 ? cur : 0;
    if (m == MODE_SAVE && cur < 0)
        for (int i = 0; i < P->count; i++) if (!P->name(i)) { lsel = i; break; }
    list_centre(P->count);
    need_full = 1;
    draw_all();
}
static void to_home(void) { mode = 0; page = -1; editing = 0; need_full = 1; }   /* Home, as it was (sel kept) */
static void list_close(void) { to_home(); draw_all(); }
static void list_move(int turn)
{
    lsel += turn;
    if (lsel < LO()) lsel = LO();
    if (lsel >= P->count) lsel = P->count - 1;
    if (lsel < ltop) ltop = lsel < 0 ? 0 : lsel;
    if (lsel >= ltop + LIST_ROWS) ltop = lsel - LIST_ROWS + 1;
    if (mode == MODE_LOAD && PF.list_load && lsel >= 0 && P->name(lsel) && lsel != P->current()) P->load(lsel);   /* as you turn */
    draw_list(); h_list = list_hash();
}

static void name_open(int i)
{
    const char *nm = P->current() >= 0 ? P->name(P->current()) : 0;
    char def[12] = "Preset ";
    if (!nm) nm = P->name(i);
    if (!nm) { two(def + 7, i + 1); nm = def; }
    int k = 0;
    for (; k < NAME_LEN && nm[k]; k++) nbuf[k] = nm[k] >= 32 && nm[k] < 127 ? nm[k] : '?';
    for (; k < NAME_LEN; k++) nbuf[k] = ' ';
    nbuf[NAME_LEN] = 0;
    nslot = i; ncur = 0; mode = MODE_NAME; need_full = 1;
    draw_all();
}
static void name_move(int to)
{
    if (to < 0) to = 0;
    if (to > NAME_LEN - 1) to = NAME_LEN - 1;
    int old = ncur;
    ncur = to;
    name_cell(old); name_cell(ncur);
}
static void name_turn(int turn)
{
    int t = turn > 2 || turn < -2 ? turn * 3 : turn, n = (int)sizeof charset - 1, k = 0;
    while (k < n && charset[k] != nbuf[ncur]) k++;
    if (k == n) k = 0;
    k = ((k + t) % n + n) % n;
    nbuf[ncur] = charset[k];
    for (int i = 0; i < NAME_LEN; i++) name_cell(i);
    name_preview();
}
static void name_cut(void)                                 /* the letter at the cursor goes (the rest move left) */
{
    for (int i = ncur; i < NAME_LEN - 1; i++) nbuf[i] = nbuf[i + 1];
    nbuf[NAME_LEN - 1] = ' ';
}
static void name_delete(void)
{
    name_cut();
    for (int i = 0; i < NAME_LEN; i++) name_cell(i);
    name_preview();
}
static void name_commit(void)
{
    char buf[NAME_LEN + 1], num[4];
    int n = name_len(), s = 0;
    while (s < n && nbuf[s] == ' ') s++;
    int k = 0;
    for (int i = s; i < n; i++) buf[k++] = nbuf[i];
    buf[k] = 0;
    two(num, nslot + 1);
    if (!k) { char *o = put(buf, "Preset "); put(o, num); }
    int e = P->save(nslot, buf);
    if (e == UI_SAVE_SCENE_FULL) { message("Not saved: the scenes change too many values", ""); return; }
    if (e) { message("Could not save to ", num); return; }
    list_close();
    char m[48], *o = put(m, "Saved to ");
    o = put(o, num); o = put(o, ": ");
    o = put(o, buf);
    if (PF.scene) { o = put(o, ", scene "); put_u(o, PF.scene); }
    message(m, "");
}
static void list_press(void)
{
    char num[4];
    two(num, lsel + 1);
    if (mode == MODE_LOAD) {
        if (!P->name(lsel) && P->create) {
            new_slot = lsel; new_v = 0;
            put(put(new_title, "New preset "), num);
            pick_open(&new_p, MODE_LOAD);
            return;
        }
        if (!P->name(lsel)) { message(num, KO(UI_KO_ON) ? " is empty: the gear > Save / rename" : " is empty: SAVE stores a preset"); return; }
        if (P->load(lsel)) { message("Could not load preset ", num); return; }
        list_close();                                      /* loaded: back to Home */
        char m[40], *o = put(m, num);
        *o++ = ' '; *o = 0;
        message(m, P->name(lsel));
        return;
    }
    name_open(lsel);
}

static void open_page(int b) { page = b; sel = 0; rtop = 0; editing = 0; need_full = 1; }
static void settings_back(void);
static void go_home(void)
{
    if (page == XP && xret >= 0) { settings_back(); return; }   /* a Settings page: back to Settings */
    if (page == XP) { page = -1; editing = 0; need_full = 1; return; }
    if (page >= 0) { sel = page; on_preset = 0; sv = lane(page) > 0 || (page == SP() && sv); }   /* (build 83) */
    page = -1; editing = 0; need_full = 1;
}

static void move_turn(int turn)
{
    if (sv) {                                              /* build 83: along row A, on into row B (and back) */
        for (int d = turn < 0 ? -turn : turn; d > 0; d--) {
            int l = lane(sel), k = posof(sel), t = k + (turn > 0 ? 1 : -1), o = lat(l, t);
            if (!POS || !CH.row || l < 1) break;
            if (t >= 0 && t < lcount(l) && o >= 0) { float p = POS[sel]; POS[sel] = POS[o]; POS[o] = p; continue; }
            int to = l == 1 && turn > 0 ? 2 : l == 2 && turn < 0 ? 1 : 0;
            if (!to || lcount(to) >= SV_MAX) break;
            CH.row[sel] = (float)to;                       /* (main.c: by its place, the other row's start / end) */
            if (to == 2 && lcount(2) > 1) { int f = lat(2, 0); if (f >= 0 && POS[f] <= POS[sel]) POS[sel] = POS[f] - 0.5f; }
            if (to == 1 && lcount(1) > 1) { int e = lat(1, lcount(1) - 1); if (e >= 0 && POS[e] >= POS[sel]) POS[sel] = POS[e] + 0.5f; }
        }
        return;
    }
    for (int d = turn < 0 ? -turn : turn; d > 0; d--) {
        int k = posof(sel), t = k + (turn > 0 ? 1 : -1), o = at(t);
        if (t < 0 || t >= nchain() || o < 0 || !POS) break;
        float pv = POS[sel];
        POS[sel] = POS[o];
        POS[o] = pv;
    }
}
static float move_from[UI_MAXB], move_row[UI_MAXB];
static void move_done(void) { to_home(); draw_all(); }
static void move_cancel(void)
{
    for (int b = 0; b < NI; b++) { POS[b] = move_from[b]; if (CH.row) CH.row[b] = move_row[b]; }
    move_done();
}

static void pp_end(void)                                   /* v59: the Preset page is gone: Settings' groups back */
{
    if (!ppage) return;
    ppage = 0; G = Gsv; NG = NGsv; sgrp = -1; ssel = 0; stop = 0; sedit = 0;
}
static int pg_ret;                                         /* v62: Home's stop before the menu opened */
static void pg_open(const struct ui_group *g, int which)   /* the Preset page (1) or the menu (2, v62): a group of rows */
{
    if (!g) return;
    if (!ppage) { Gsv = G; NGsv = NG; }
    if (which == 2) pg_ret = on_preset;
    G = g; NG = which == 1 ? PGn : 1; ppage = which;
    mode = MODE_SETTINGS; page = -1; editing = 0; sgrp = 0; ssel = 0; stop = 0; sedit = 0; sdep = 0; need_full = 1;
}
static void pp_open(void) { pg_open(PG, 1); }
static void menu_open(void) { pg_open(MG, 2); }
static void settings_open(void) { mode = MODE_SETTINGS; page = -1; editing = 0; sgrp = -1; ssel = 0; stop = 0; sedit = 0; sdep = 0; need_full = 1; }
static void settings_close(void) { if (ppage) { on_preset = ppage == 2 ? pg_ret : 4; pp_end(); } mode = 0; page = -1; editing = 0; sedit = 0; sgrp = -1; sdep = 0; need_full = 1; }
UI_COLD static void settings_up(void)                      /* HOME: the group above (its row), or the home (its card) */
{
    if (ppage && sdep == 0) { settings_close(); return; }   /* (build 122: a page the Preset page opened: back to it) */
    if (sdep > 0) { sdep--; sgrp = sstk_g[sdep]; ssel = sstk_s[sdep]; stop = sstk_t[sdep]; }
    else { ssel = card_of(sgrp); sgrp = -1; stop = 0; }
    sedit = 0; s_scroll(); need_full = 1;
}
UI_COLD static void settings_page(int g)                   /* a group that is a page (global EQ, the Mixer) */
{
    BB[XP] = *G[g].page; xret = sgrp + 1; xret_s = ssel;
    mode = 0; page = XP; sel = 0; rtop = 0; editing = 0; sedit = 0; need_full = 1;
}
UI_COLD static void settings_back(void)                    /* HOME on such a page: Settings, where it was opened */
{
    mode = MODE_SETTINGS; page = -1; editing = 0; sgrp = xret - 1; ssel = xret_s; sedit = 0; s_scroll(); need_full = 1;
}
UI_COLD static void settings_enter(int g)                  /* open group g from where Settings is */
{
    if (g < 0 || g >= NG) return;
    if (G[g].page) { settings_page(g); return; }
    if (sgrp >= 0 && sdep < 6) { sstk_g[sdep] = (int8_t)sgrp; sstk_s[sdep] = (int8_t)ssel; sstk_t[sdep] = (int8_t)stop; sdep++; }
    sgrp = g; stop = 0; sedit = 0;
    ssel = G[g].p ? s_step(-1, 1) : 0;
    if (ssel < 0) ssel = 0;
    need_full = 1;
}
void ui_settings_up(void) { if (mode == MODE_SETTINGS && sgrp >= 0) settings_up(); }
void ui_settings_go(int g) { if (mode == MODE_SETTINGS || mode == MODE_PICK) { mode = MODE_SETTINGS; settings_enter(g); } }
void ui_settings_go_rows(const struct ui_param *p)        /* build 122: the group with these rows, in Settings or the Preset page */
{
    for (int g = 0; g < NG; g++) if (G[g].p == p) { ui_settings_go(g); return; }
}
const struct ui_param *ui_settings_rows(void) { return mode == MODE_SETTINGS && sgrp >= 0 ? G[sgrp].p : 0; }
/* build 123: open the group with rows p (pre: on the Preset page, else in Settings) with row `row` selected (-1: its
 * first), from wherever the screen is */
UI_COLD void ui_settings_at(const struct ui_param *p, int pre, int row)
{
    if (pre) { if (ppage != 1) { if (ppage) settings_close(); pp_open(); } }
    else { if (ppage) settings_close(); if (mode != MODE_SETTINGS) settings_open(); }
    mode = MODE_SETTINGS; sedit = 0;
    if (sgrp < 0 || G[sgrp].p != p) {                      /* (build 124: from elsewhere: opened from the home, as a
                                                              card is: HOME goes up from there, not to where it was) */
        sgrp = -1; sdep = 0;
        for (int g = 0; g < NG; g++) if (G[g].p == p) { settings_enter(g); break; }
    }
    if (sgrp >= 0 && G[sgrp].p == p && row >= 0 && row < s_rows()) { ssel = row; s_scroll(); }
    need_full = 1;
}
static int (*press_hook)(void);
void ui_set_press_hook(int (*h)(void)) { press_hook = h; }
static int (*default_hook)(const volatile float *v, float *def);   /* build 156 (edit_input) */
void ui_set_default_hook(int (*h)(const volatile float *v, float *def)) { default_hook = h; }
int ui_settings_editing(void) { return mode == MODE_SETTINGS && sedit; }
static void run_action(const struct ui_param *p)
{
    const char *m = rlab(p, 1);
    if (m) message(m, "");
}
UI_COLD static void settings_input(int turn, int press, int back)
{
    if (is_info()) {                                       /* a page of lines: turn scrolls */
        if (back || (press && !G[sgrp].line)) { settings_up(); return; }
        if (press) { char m[48], w[48]; m[0] = w[0] = 0; G[sgrp].line(-1, m, w); if (m[0]) message(m, ""); need_full = 1; }
                                                          /* (build 109: a value buffer too: build 108's Crash Log wrote
                                                             through the null one when pressed) */
        int n = s_rows(), mx = n > INFO_ROWS ? n - INFO_ROWS : 0;
        stop += turn;
        if (stop > mx) stop = mx;
        if (stop < 0) stop = 0;
        return;
    }
    if (sedit) {
        const struct ui_param *p = s_param(ssel);
        if (back || press) { sedit = 0; return; }
        if (turn) { float v = *p->v + (float)turn * p->step; *p->v = v < p->min ? p->min : v > p->max ? p->max : v; }
        return;
    }
    if (back || (press && ssel < 0)) { if (sgrp < 0) settings_close(); else settings_up(); return; }   /* (v62b: Back) */
    if (turn) {
        if (sgrp < 0 || ssel < 0) {
            ssel += turn;
            if (ssel > s_rows() - 1) ssel = s_rows() - 1;
            if (ssel < LO()) ssel = LO();
            if (ssel >= 0 && s_head(ssel)) ssel = s_step(ssel, 1);
        } else
            for (int k = turn < 0 ? -turn : turn; k > 0; k--) {
                int q = s_step(ssel, turn < 0 ? -1 : 1);
                if (q == ssel) { if (turn < 0 && LO() < 0) ssel = -1; break; }   /* (knob only: on to Back) */
                ssel = q;
            }
        s_scroll();
    }
    if (!press) return;
    if (sgrp < 0) { settings_enter(card_g(ssel)); return; }
    const struct ui_param *p = s_param(ssel);
    if (p->readonly & UI_RO || p->fmt == UI_HEAD) return;
    if (p->fmt == UI_GO) settings_enter((int)p->min);
    else if (p->fmt == UI_ACTION) run_action(p);
    else if (p->fmt == UI_ONOFF) flip(p->v);
    else if (p->fmt == UI_LIST && !PF.list_hold) pick_open(p, MODE_SETTINGS);   /* v43: a press opens the list */
    else sedit = 1;
}

static void redraw(void) { if (need_full) draw_all(); else ui_refresh(); }   /* (what changed, or everything) */

/* Home with a scene being picked: turn = the scene, press / Back = done */
static void scene_input(int turn, int press, int back)
{
    if (!PF.scene) on_preset = 1;
    else {
        if (turn) {
            scene_sel += turn;
            if (scene_sel < 0) scene_sel = 0;
            if (scene_sel > UI_SCENES - 1) scene_sel = UI_SCENES - 1;
            if (scene_go) scene_go(scene_sel);
        }
        if (press || back) on_preset = 2;
        need_full = 1;
    }
}

/* build 83: the Split view (its two rows) */
static void split_view_input(int turn, int press, int back)
{
    fix_sel();
    if (back && sv) { sv = 0; if (SP() >= 0) sel = SP(); need_full = 1; press = 0; turn = 0; }
    if (turn && sv) {
        int k = sv_pos(sel) + turn, n = sv_n();
        if (k < 0) k = 0;
        if (k > n - 1) k = n - 1;
        int b = sv_at(k);
        if (b >= 0) sel = b;
    }
    if (press && sv) {
        if (sel == SEL_BACK) { sv = 0; if (SP() >= 0) sel = SP(); need_full = 1; }
        else if (sel == SEL_ADDA || sel == SEL_ADDB) { add_where = sel == SEL_ADDA ? 2 : 3; pick_open(CH.add, 0); }
        else if (sel >= 0 && sel < NI) open_page(sel);   /* (its title: the Split's page) */
    }
}

/* #79: the Performance Home: the knob hidden (0): turning loads the next / previous preset, a press shows it on the
 * name; shown: turning moves it along (the menu 5, the gear 4, the scenes 2,) the name 1, the strip 6 */
UI_COLD static void ph_load(void)                          /* the preset the knob rests on: load it */
{
    int c = ph_pend;
    ph_pend = -1;
    if (c >= 0 && P && c != P->current() && P->load(c) == 0) ph_cur = c;   /* (the knob stays hidden) */
}
UI_COLD static void ph_input(int turn, int press, int back)
{
    int quiet = !on_preset && ph_pend < 0;                /* (the knob hidden, nothing waiting to load) */
    if ((press || back) && ph_pend >= 0) ph_load();       /* (turned, then pressed: that one, now) */
    if (back) {                                            /* Back (the HOME button): hides the knob; already hidden: the
                                                              chain view, whose Back comes back here (a toggle) */
        if (quiet) { cv = 1; need_full = 1; }
        on_preset = 0;
        return;
    }
    if (!on_preset) {
        if (press) on_preset = 1;
        else if (turn && P) {
            int c = ph_pend >= 0 ? ph_pend : P->current(), d = turn > 0 ? 1 : -1;
            for (int k = turn * d; k > 0; k--) { int i = step_from(c, d); if (i < 0) break; c = i; }
            if (c < 0) return;
            if (PF.load_each) { if (c != P->current() && P->load(c) == 0) ph_cur = c; }   /* (as before) */
            else if (c == P->current()) ph_pend = -1;      /* (back where it was) */
            else { ph_pend = c; ph_wait = PH_REST; }       /* shown now, loaded when the knob rests */
        }
        return;
    }
    if (turn) {
        int st[7], n = 0, k = 0;
        if (MICON()) st[n++] = 5;                      /* (as on the screen, up from the name: the scenes, the gear,
                                                          Save, Settings, the menu; down: the chain) */
        if (HBTNS()) { st[n++] = 7; st[n++] = 8; }
        if (PG) st[n++] = 4;
        if (PF.scene) st[n++] = 2;
        st[n++] = 1;
        st[n++] = 6;
        while (k < n - 1 && st[k] != on_preset) k++;
        k += turn;
        on_preset = st[k < 0 ? 0 : k >= n ? n - 1 : k];
    }
    if (press) {
        if (on_preset == 1) { if (P) list_open(MODE_LOAD); }
        else if (on_preset == 4) pp_open();
        else if (on_preset == 5) menu_open();
        else if (on_preset == 7) { if (G && NG) settings_open(); else message("Settings: not available", ""); }   /* (SYS) */
        else if (on_preset == 8) { if (P) list_open(MODE_SAVE); }                                                 /* (SAVE) */
        else if (on_preset == 2) { on_preset = 3; scene_sel = PF.scene ? PF.scene - 1 : 0; }
        else if (on_preset == 6) { cv = 1; on_preset = 0; }   /* the chain view (the tile selected last time) */
        need_full = 1;
    }
}
/* Home: the preset name, the menu, the gear, the scenes, then the chain's tiles */
static void home_input(int turn, int press)
{
    if (turn) {                                        /* the preset name, the menu (v62), its gear (v59), the scenes (if
                                                          shown), then the chain (v62c: the icon: top left) */
        int m = MICON() != 0, mi = m ? 0 : -9, gi = PG ? 1 + m : -9, si = PF.scene ? 1 + m + (PG != 0) : -9;
        int nh = 1 + m + (PG != 0) + (PF.scene != 0);    /* (v62b: the menu icon first, left of the name) */
        fix_sel();
        int k = (on_preset == 1 ? m : on_preset == 5 ? mi : on_preset == 4 ? gi : on_preset == 2 ? si : nh + tpos(sel)) + turn;
        if (k < 0) k = 0;
        int nt = nstops();                             /* (v59b: the "+ before" too) */
        if (k >= nh + nt) k = nh + nt - 1;
        if (k == m) on_preset = 1;
        else if (k == mi) on_preset = 5;
        else if (k == gi) on_preset = 4;
        else if (k == si) on_preset = 2;
        else { int nb = tile_at(k - nh); if (nb >= 0) sel = nb; on_preset = 0; }
    }
    if (press) {
        if (on_preset == 1) { if (P) list_open(MODE_LOAD); }
        else if (on_preset == 4) pp_open();            /* v59: the Preset page */
        else if (on_preset == 5 && !at_last()) { cv = 0; on_preset = 0; need_full = 1; }   /* #79: the chain view's Back */
        else if (on_preset == 5) menu_open();          /* v62: the menu */
        else if (on_preset == 2) { on_preset = 3; scene_sel = PF.scene ? PF.scene - 1 : 0; need_full = 1; }
        else if (is_add(sel)) { if (has_add()) { add_where = sel == SEL_ADD; pick_open(CH.add, 0); } }   /* v58: the
                                                          block list (v59b: added before / after the chain) */
        else if (placeholder(sel)) not_built(B[sel].name);
        else if (sel == SP()) {                        /* build 83: the Split: its view (the rows) */
            sv = 1; on_preset = 0;
            int b = sv_at(2);
            sel = b >= 0 ? b : SP();
            need_full = 1;
        }
        else open_page(sel);
    }
}

/* build 156: a double press on a dial or slider: its default. The first press starts editing (dp_sel, dp_tick); a
 * second one soon after, no turn between, sets the default and is done (Settings: Double Press Resets) */
static uint32_t ui_ticks, dp_tick;                        /* (ui_refresh calls: 50 ms each) */
static int dp_sel = -9, dp_page = -9;
#define DP_TICKS 8                                         /* (400 ms) */

/* a block page's row being edited: turn = the value, press = done */
static void edit_input(int turn, int press)
{
    const struct ui_param *p = &PRM(page)[row_param(page, sel)];
    if (turn) {
        int a = turn < 0 ? -turn : turn;               /* fast turns go further (Settings: Fast turning) */
        int t = PF.accel == 2 && a > 1 ? turn * 5 : PF.accel && a > 2 ? turn * 3 : turn;
        float v = *p->v + (float)t * p->step;
        if (is_log(p->fmt)) {
            v = *p->v;
            for (int k = 0; k < (t < 0 ? -t : t); k++) v = t > 0 ? v * (1.0f + p->step) : v / (1.0f + p->step);
        }
        if (v < p->min) v = p->min;
        if (v > p->max) v = p->max;
        *p->v = v;
        dp_sel = -9;
    }
    if (press) {
        float d;
        if (PF.dbl_def && default_hook && dp_sel == sel && dp_page == page && ui_ticks - dp_tick <= DP_TICKS
            && default_hook(p->v, &d)) {
            if (d < p->min) d = p->min;
            if (d > p->max) d = p->max;
            *p->v = d;
        }
        dp_sel = -9;
        editing = 0;
    }
}

/* a block page: turn = the row, press = act on it. 1: drawn already (it went Home) */
static int page_input(int turn, int press)
{
    if (turn) {
        dl_update();
        if (dl_on()) sel = dl_step(sel, turn);             /* build 154: the dials, then the rows (or the rows first) */
        else {
            sel += turn;
            if (sel < LO()) sel = LO();
            if (sel >= rows(page)) sel = rows(page) - 1;
        }
        int pi = row_param(page, sel), li = dl_li(pi);
        if (li >= 0 && (li < rtop || li >= rtop + vis_rows())) need_full = 1;   /* scrolls */
    }
    if (press && sel < 0) { go_home(); press = 0; }   /* v62b: Back */
    if (press) {
        int pi = row_param(page, sel);
        if (pi == NP(page) && has_rm(page)) {          /* v58: Remove from chain: Home, then the app removes it */
            int b = page, k = tpos(b);
            page = -1; editing = 0; on_preset = 0; need_full = 1;
            CH.remove(b);
            sel = b;                                   /* (sel held the page's row; fix_sel moves it to a tile) */
            fix_sel();
            if (!on_preset && k >= 0) {                /* the tile that took its place (or the last) */
                int nt = nstops(), t = tile_at(k < nt ? k : nt - 1);
                if (t >= 0) sel = t;
            }
            draw_all();
            return 1;
        }
        if (pi < 0) flip(B[page].on);
        else if (PRM(page)[pi].readonly & UI_RO) { }
        else if (PRM(page)[pi].fmt == UI_ONOFF) flip(PRM(page)[pi].v);
        else if (PRM(page)[pi].fmt == UI_ACTION) { run_action(&PRM(page)[pi]); need_full = 1; }   /* (#98) */
        else if (PRM(page)[pi].fmt == UI_LIST && !PF.list_hold) { pick_open(&PRM(page)[pi], mode); need_full = 1; }   /* v43 */
        else { editing = 1; dp_sel = sel; dp_page = page; dp_tick = ui_ticks; }   /* (build 156: a double press) */
    }
    return 0;
}

void ui_input(int turn, int press, int back)
{
    if (suspended) return;
    if (press && press_hook && !editing && !sedit && (mode == MODE_SETTINGS || (mode == 0 && page >= 0)) && press_hook()) {
        redraw();                                          /* (build 123: a control picked, Add Control) */
        return;
    }
    if (mode == MODE_SETTINGS) { settings_input(turn, press, back); redraw(); return; }
    if (mode == MODE_PICK) { pick_input(turn, press, back); redraw(); return; }
    if (mode == MODE_MOVE) {
        if (turn) move_turn(turn);
        if (back) move_cancel();
        else if (press) move_done();
        else ui_refresh();
        return;
    }
    if (mode == MODE_NAME) {
        if (back) { save_list_back(); draw_all(); return; }
        if (turn) name_turn(turn);
        if (press) name_move(ncur + 1);
        return;
    }
    if (mode) {
        if (back || (press && lsel < 0)) { list_close(); return; }   /* (v62b: Back pressed) */
        if (turn) list_move(turn);
        if (press) list_press();
        return;
    }
    {                                                      /* (rows may have gone since the last input) */
        int r0 = page >= 0 ? rows(page) : 0;
        if (page >= 0 && sel >= r0) { page_clamp(); draw_all(); return; }
    }
    if (back) { if (editing) editing = 0; else if (page >= 0) { go_home(); back = 0; } }   /* (build 83: once: not the Split
                                                              view's back too) */
    if (page < 0 && on_preset == 3) scene_input(turn, press, back);
    else if (page < 0 && sv) split_view_input(turn, press, back);
    else if (ph()) ph_input(turn, press, back);            /* #79 */
    else if (page < 0 && back && !at_last()) { cv = 0; on_preset = 0; need_full = 1; }   /* the chain view: Back */
    else if (page < 0) home_input(turn, press);
    else if (editing) edit_input(turn, press);
    else if (page >= 0 && page_input(turn, press)) return;
    redraw();
}

void ui_splash(const char *line)
{
    lcd_fill(0, 0, LCD_W, LCD_H, BG);
    logo((LCD_W - 116) / 2, 34, 116);
    const char *t = "Open Stomp";
    text((LCD_W - lcd_text_width(t, F_TITLE)) / 2, 164, t, TEXT, BG, F_TITLE);
    if (line) text((LCD_W - lcd_text_width(line, F_SMALL)) / 2, 196, line, DIM, BG, F_SMALL);
    need_full = 1;
}

void ui_page_button(const struct ui_block *b)
{
    if (suspended) return;
    if (mode == MODE_NAME || !b) return;                    /* don't lose a name being typed */
    if (mode == MODE_PICK) pick_close();
    if (PF.module_toggle && b->on) {
        flip(b->on);
        message(b->name, *b->on > 0.5f ? " on" : " off");
        ui_refresh();
        return;
    }
    if (page == XP && mode == 0 && BB[XP].on == b->on && !editing) {   /* on its page: on / off */
        if (b->on) flip(b->on);
        ui_refresh();
        return;
    }
    if (mode == MODE_SETTINGS) {                           /* from Settings: HOME comes back to its group list */
        int g = -1;
        for (int i = 0; i < NG; i++) if (G[i].page && G[i].page->on == b->on) g = i;
        if (g >= 0) { settings_page(g); draw_all(); return; }
    }
    BB[XP] = *b; xret = -1;
    mode = 0; page = XP; sel = 0; rtop = 0; editing = 0; need_full = 1;
    draw_all();
}

UI_COLD int ui_param_text(volatile float *v, char *name, char *value)   /* build 117 (ui.h) */
{
    name[0] = value[0] = 0;
    for (int b = 0; b < NI; b++) {
        char t[64], *o = put(t, B[b].name);
        if (B[b].on == v) { fit(name, t, F_BODY, 200); put(value, *v > 0.5f ? "On" : "Off"); return 1; }
        const struct ui_param *p = PRM0(b);
        for (int i = 0, n = NP0(b); i < n; i++)
            if (p[i].v == v && p[i].fmt != UI_HEAD) {
                *o++ = ' '; put(o, p[i].name);
                fit(name, t, F_BODY, 200);
                char w[64];
                fmt_value(w, &p[i], *v);
                fit(value, w, F_SMALL, 120);
                return 1;
            }
    }
    return 0;
}
int ui_selected(volatile float **v, char *label)
{
    const struct ui_param *p = 0;
    const char *head = 0;
    *v = 0; label[0] = 0;
    if (mode == MODE_PICK) { p = pick_param; head = pick_ret == 0 && page >= 0 ? B[page].name : sgrp >= 0 ? G[sgrp].name : 0; }
    else if (mode == 0 && page >= 0) {
        if (sel < 0) return 0;                             /* (v62b: on Back) */
        head = B[page].name;
        int pi = row_param(page, sel);
        if (pi < 0) {                                      /* the card: On / Off */
            if (!B[page].on) return 0;
            *v = B[page].on;
            fit(label, head, F_SMALL, 300);
            return 1;
        }
        if (pi < NP(page)) p = &PRM(page)[pi];
    } else if (mode == MODE_SETTINGS && sgrp >= 0 && !is_info() && ssel >= 0 && ssel < s_rows()) { p = s_param(ssel); head = G[sgrp].name; }
    if (!p || !p->v || p->fmt == UI_ACTION) return 0;
    *v = p->v;
    char t[48], *o = t;
    if (head) { o = put(o, head); o = put(o, ": "); }
    put(o, p->name);
    fit(label, t, F_SMALL, 300);
    return 1;
}
void ui_settings_changed(void)
{
    if (mode == MODE_SETTINGS && sgrp >= 0) {
        int n = s_rows();
        if (ssel >= n) ssel = n > 0 ? n - 1 : 0;
        if (ssel >= 0 && s_head(ssel)) ssel = s_step(ssel, 1) != ssel ? s_step(ssel, 1) : s_step(ssel, -1);
        sedit = 0; s_scroll();
    }
    need_full = 1;
}
void ui_set_defaults(int (*isdef)(volatile float *v, float x)) { ISDEF = isdef; }
int ui_on_page(const struct ui_block *b)
{
    return b && page == XP && BB[XP].on == b->on && (mode == 0 || (mode == MODE_PICK && pick_ret == 0));
}
void ui_page_chord(const struct ui_block *b, int start)   /* v52: the Looper / Drums button pairs */
{
    if (!b || !b->on) return;
    int on = *b->on > 0.5f;
    if (suspended || mode == MODE_NAME) {                  /* (the tuner, a name being typed: just switch it) */
        flip(b->on);
        message(b->name, on ? " off" : " on");
        ui_refresh();
        return;
    }
    if (mode == MODE_PICK) pick_close();
    if (page == XP && mode == 0 && BB[XP].on == b->on) {   /* on its page: on / off */
        flip(b->on);
        editing = 0;
        ui_refresh();
        return;
    }
    BB[XP] = *b; xret = -1;                                /* elsewhere: its page (HOME: Home); start: on if it was off */
    mode = 0; page = XP; sel = 0; rtop = 0; editing = 0; sedit = 0; need_full = 1;
    if (start && !on) *b->on = 1.0f;
    draw_all();
}

void ui_block_button(int b, const char *name)
{
    if (suspended) return;
    if (mode == MODE_NAME) return;                           /* don't lose a name being typed */
    if (mode == MODE_PICK) pick_close();
    if (b >= 0 && b < NB && NI > NB) {                       /* v58: its blocks in the chain (copies too), in order */
        int list[UI_MAXB], n = 0, cur = -1;
        for (int k = 0; k < NI; k++) { int i = at(k); if (i >= 0 && kindof(i) == b) { if (i == page) cur = n; list[n++] = i; } }
        if (!n) {
            if (mode) to_home();
            message(name, CH.free ? ": not in the chain" : ": not built yet");
            if (need_full) draw_all();
            return;
        }
        if (cur >= 0 && n > 1 && !editing && mode == 0 && !PF.module_toggle) {   /* pressed again: the next one */
            open_page(list[(cur + 1) % n]);
            draw_all();
            return;
        }
        b = cur >= 0 ? list[cur] : list[0];
    }
    if (PF.module_toggle && b >= 0 && b < NI && !placeholder(b) && B[b].on) {   /* just switch it */
        flip(B[b].on);
        message(B[b].name, is_on(b) ? " on" : " off");
        ui_refresh();
        return;
    }
    if (mode) to_home();
    if (b < 0 || b >= NI || placeholder(b)) {
        if (page < 0 && b >= 0 && b < NI) { sel = b; on_preset = 0; }
        not_built(name);
        if (need_full) draw_all();
        return;
    }
    if (page == b && !editing) {
        if (B[b].on) flip(B[b].on);
        ui_refresh();
        return;
    }
    page = b; sel = 0; rtop = 0; editing = 0;
    draw_all();
}

void ui_set_presets(const struct ui_presets *p) { P = p; need_full = 1; }
void ui_set_scene_go(void (*go)(int c)) { scene_go = go; }
void ui_set_looper(const struct ui_looper *l) { LPU = *l; }
void ui_set_drums(const struct ui_drums *d) { DRU = *d; }
void ui_message(const char *a, const char *b) { message(a, b); }
/* v43c: a preset / scene change: no message while Home shows it anyway (the name, the scene boxes); elsewhere one */
void ui_note(const char *a, const char *b, int scene)
{
    if (!suspended && mode == 0 && page < 0 && (!scene || PF.scene)) return;
    message(a, b);
}
void ui_set_chain(volatile float *pos) { POS = pos; need_full = 1; }
void ui_set_chain_mode(const struct ui_chain *c)
{
    if (c->free != CH.free || c->max != CH.max) need_full = 1;
    CH = *c;
}
void ui_select(int b)
{
    if (suspended || b < 0 || b >= NI) return;
    if (mode == MODE_PICK || mode == MODE_MOVE) mode = 0;
    if (mode) return;
    page = -1; editing = 0; sel = b; on_preset = 0; sv = lane(b) > 0; need_full = 1;   /* (build 83: a row's: the Split view) */
    cv = 1;                                                /* (#79: a block selected: the chain view) */
    draw_all();
}
static int home_hold(void) { return mode == 0 && page < 0 && !ph() && POS && !on_preset && PF.hold_move && !is_add(sel) && sel != SEL_BACK; }
static int ko_hold(void)                                   /* v62: knob only: a hold means something here */
{
    if (!KO(UI_KO_ON)) return 0;
    if (mode == 0 && page < 0 && on_preset != 3 && at_last()) return KO(UI_KO_HOLD) && MG;   /* Home: the menu (if a hold
                                                              opens it; #79: the chain view: Back) */
    return 1;                                              /* elsewhere Back (the Name page: its options) */
}
int ui_wants_hold(void) { return !suspended && (home_hold() || pick_row_held() != 0 || ko_hold()); }
int ui_menu_home(void) { return !suspended && KO(UI_KO_ON) && MG && mode == 0 && page < 0; }
void ui_menu(void) { if (ui_menu_home()) { menu_open(); draw_all(); } }
void ui_hold(void)
{
    if (suspended) return;
    if (ko_hold() && !(home_hold() && !placeholder(sel) && posof(sel) >= 0)) {   /* (a block tile: it still moves) */
        if (mode == MODE_NAME) name_opts();
        else if (mode == 0 && page < 0 && on_preset != 3 && at_last()) menu_open();
        else { ui_input(0, 0, 1); return; }
        draw_all();
        return;
    }
    const struct ui_param *lp = pick_row_held();
    if (lp && !PF.list_hold) {                             /* v43: a press opens the list, so a hold edits in place */
        if (mode == MODE_SETTINGS) sedit = 1; else editing = 1;
        draw_all();
        return;
    }
    if (lp) { pick_open(lp, mode); draw_all(); return; }
    if (!home_hold() || placeholder(sel) || posof(sel) < 0) return;
    for (int b = 0; b < NI; b++) { move_from[b] = POS[b]; move_row[b] = CH.row ? CH.row[b] : 0.0f; }
    mode = MODE_MOVE;
    need_full = 1;
    draw_all();
}
void ui_home_button(void)
{
    if (suspended || mode == MODE_NAME) return;            /* (a name being typed: not lost) */
    if (mode == MODE_MOVE) { move_cancel(); return; }
    if (mode == MODE_SETTINGS) settings_close();
    else if (mode) mode = 0;
    else if (page < 0 && sv) { sv = 0; if (SP() >= 0) sel = SP(); on_preset = 0; }   /* build 83: the Split view: Home */
    else if (page < 0 && on_preset == 3) on_preset = ph() ? 0 : 2;   /* (picking a scene: done) */
    else if (ph() && !on_preset) cv = 1;                   /* #79: the Performance Home, the knob hidden: the chain view
                                                              (HOME toggles the two) */
    else if (page < 0 && PF.perf) { cv = 0; on_preset = 0; }   /* #79: the chain view: the Performance Home; there: the
                                                              knob hides */
    if (page >= 0 && page < NI) { sel = page; on_preset = 0; sv = lane(page) > 0 || (page == SP() && sv); }
    page = -1; editing = 0; need_full = 1;
    draw_all();
}
int ui_settings_group(int set)
{
    if (set >= 0 && mode == MODE_SETTINGS && set < NG) { if (sgrp >= 0) sgrp = set; else ssel = set; s_scroll(); need_full = 1; }
    return mode == MODE_SETTINGS ? sgrp : -1;
}
void ui_sys_button(void)
{
    if (suspended) return;
    if (mode == MODE_NAME) { name_delete(); return; }
    if (mode == MODE_PICK) mode = pick_ret;                 /* (from Settings: SYS closes Settings) */
    if (mode == MODE_SETTINGS) settings_close();
    else if (G && NG) settings_open();
    else { message("Settings: not available", ""); return; }
    draw_all();
}
void ui_set_settings(const struct ui_group *g, int n)
{
    if (ppage) { Gsv = g; NGsv = n; return; }               /* (the Preset page shows: after it) */
    G = g; NG = n; need_full = 1;
}
int ui_add_where(void) { return add_where; }
void ui_set_preset_page(const struct ui_group *g, int n) { PG = g; PGn = n > 0 ? n : 1; if (!g && on_preset == 4) on_preset = 1; need_full = 1; }
void ui_set_menu(const struct ui_group *g) { MG = g; if (!MICON() && on_preset == 5) on_preset = 1; need_full = 1; }
int ui_at_home(void) { return !suspended && mode == 0 && page < 0; }
void ui_set_info(int (*line)(int i, char *label, char *value)) { INFO = line; }
void ui_set_prefs(const struct ui_prefs *p)
{
    const uint8_t *a = (const uint8_t *)p, *b = (const uint8_t *)&PF;
    for (unsigned i = 0; i < sizeof PF; i++) if (a[i] != b[i]) { PF = *p; need_full = 1; break; }
    if (!PF.scene && (on_preset == 2 || on_preset == 3)) on_preset = 1;        /* (the scenes went away) */
    if (!MICON() && on_preset == 5) on_preset = 1;                             /* (v62: the menu icon went away) */
    if (!PF.perf && on_preset == 6) on_preset = 1;                             /* (#79: the Performance Home went away) */
    if ((!PF.perf || !HBTNS()) && on_preset >= 7) on_preset = 1;              /* (its Settings / Save icons went away) */
}
int ui_step_preset(int dir) { return step_preset(dir); }
void ui_power(const struct ui_power *p) { pw = *p; }
void ui_set_theme(const struct ui_theme *t) { T = *t; need_full = 1; }
const struct ui_theme *ui_theme_now(void) { return &T; }
void ui_suspend(int on)
{
    if (on == suspended) return;
    suspended = on;
    if (on) { editing = 0; return; }
    need_full = 1;
    draw_all();
}
int ui_suspended(void) { return suspended; }
void ui_rbox(int x, int y, int w, int h, int r, uint16_t c, uint16_t out) { rbox(x, y, w, h, r, c, out); }
uint16_t ui_mix(uint16_t b, uint16_t c, int k) { return mix(b, c, k); }
char *ui_put(char *o, const char *s) { return put(o, s); }
char *ui_put_u(char *o, uint32_t v) { return put_u(o, v); }
int ui_iround(float f) { return iround(f); }
uint32_t ui_hash(uint32_t h, uint32_t v) { return hu(h, v); }
void ui_save_button(void)
{
    if (suspended) return;
    if (mode == MODE_SETTINGS && is_info() && G[sgrp].line) {   /* build 104: a monitor's SAVE */
        char m[48], w[48]; m[0] = w[0] = 0;
        G[sgrp].line(-2, m, w);                                 /* (build 109: never a null value buffer) */
        if (m[0]) message(m, "");
        need_full = 1; draw_all();
        return;
    }
    if (!P) return;
    if (mode == MODE_MOVE) mode = 0;
    if (mode == MODE_NAME) name_commit();
    else if (mode == MODE_SAVE) { if (lsel >= 0) list_press(); }
    else list_open(MODE_SAVE);
}
int ui_footswitch(int dir)
{
    if (suspended || mode != MODE_NAME) return 0;
    name_move(ncur + dir);
    return 1;
}

/* Redraw whatever changed (parameters may change from footswitches, knobs, USB or presets). */
static int changed(uint32_t *seen, uint32_t h) { if (h == *seen) return 0; *seen = h; return 1; }   /* (then: draw it) */
void ui_refresh(void)
{
    if (suspended) return;
    ui_ticks++;
    if (ph_pend >= 0 && --ph_wait <= 0) ph_load();         /* #79: the knob rested */
    page_clamp();                                          /* (a type change from a preset / scene / CC) */
    if (msg_ticks && --msg_ticks == 0) {                   /* the message is over */
        if (page < 0 && (mode == 0 || mode == MODE_MOVE)) { draw_bar(); h_bar = bar_hash(); }
        else need_full = 1;
    }
    if (need_full) { draw_all(); return; }
    if (changed(&h_status, status_hash())) draw_status();
    if (mode == MODE_NAME) return;
    if (mode == MODE_SETTINGS) {
        if (changed(&h_info, set_hash())) draw_settings();
        else settings_rows(0);
        return;
    }
    if (mode == MODE_LOAD || mode == MODE_SAVE) {
        if (changed(&h_list, list_hash())) draw_list();
        return;
    }
    if (mode == MODE_PICK) {
        if (changed(&h_list, pick_hash())) draw_pick();
        return;
    }
    if (page < 0) {
        ph_track();
        if (layout_sig() != h_ntiles || need_full) { draw_all(); return; }   /* v58: another layout */
        if (ph()) {                                        /* #79 */
            if (changed(&h_name, ph_top_hash())) ph_top();
            if (changed(&h_strip, ph_strip_hash())) ph_strip();
            if (changed(&h_bar, bar_hash())) draw_bar();
            return;
        }
        fix_sel();
        if (changed(&h_name, pname_hash())) draw_pname();
        else if (M && mtr1_hash(UI_MTR_OUT, LCD_W - 24) != h_mname) pname_meter();   /* build 92 */
        draw_tiles(0);
        if (changed(&h_bar, bar_hash())) draw_bar();
        return;
    }
    dl_update();                                           /* (build 154) */
    if (changed(&h_row[0], card_hash())) draw_card();
    else if (card_mtr(page) && card_mhash(page) != h_mcard) card_meters(page);   /* build 92: just the meters */
    if (has_panel(page) && changed(&h_curve, panel_hash())) draw_panel();
    for (int r = has_on(page) ? 1 : 0; r < rows(page); r++) {
        if (changed(&h_row[r & 31], prow_hash(r))) draw_prow(r);
        else {                                             /* build 92: just the meter */
            int m = row_mtr(row_param(page, r));
            if (m >= 0 && mtr1_hash(m, RM_W) != h_mrow[r & 31]) row_meter(r);
        }
    }
    if (dl_on() && DL.narrow != 2 && changed(&h_dro, dro_hash())) dl_readout();   /* build 154 */
    static const struct ui_param *shown_list;
    static int shown_n = -1;
    if (PRM0(page) != shown_list || NP(page) != shown_n) {  /* other controls now (e.g. the OD/FX type; build 83: Path) */
        shown_list = PRM0(page); shown_n = NP(page);
        need_full = 1; draw_all();
    }
}

void ui_footer(int dsp_tenths)
{
    dsp_pct = (dsp_tenths + 5) / 10;
    if (suspended) return;
    if (changed(&h_status, status_hash())) draw_status();
}


UI_COLD const char *ui_state(void)
{
    static char s[40];
    char *o = s;
    if (mode) {
        static const char *const mname[] = {"", "presets:", "save:", "name:", "move:", "settings:", "pick:"};   /* a table, not ?: */
        static const char *const pgname[3] = {"", "preset:", "menu:"};   /* (v62: the menu) */
        o = put(o, ppage && mode == MODE_SETTINGS ? pgname[ppage] : mname[mode]);   /* (see tests/emu_flash.py: Unicorn's IT-block quirk) */
        if (back_on()) { put(o, "back"); return s; }      /* v62b: the knob on Back */
        if (mode == MODE_SETTINGS && ppage) {             /* v59: the Preset page: its row (build 122: a page it opened: <group>.<row>) */
            if (sgrp > 0) { o = put_u(o, (uint32_t)sgrp); *o++ = '.'; }
            o = put_u(o, (uint32_t)ssel);
            if (sedit) put(o, ":edit");
            return s;
        }
        if (mode == MODE_SETTINGS) {
            if (is_info()) { put(o, "info"); return s; }
            if (sgrp >= 0) { o = put_u(o, (uint32_t)sgrp); *o++ = '.'; }
            o = put_u(o, (uint32_t)ssel);
            if (sedit) put(o, ":edit");
            return s;
        }
        o = put_u(o, (uint32_t)(mode == MODE_NAME ? ncur : mode == MODE_MOVE ? posof(sel) : lsel));
        return s;
    }
    if (page < 0 && sv) {                                  /* build 83: the Split view */
        o = put(o, "split:");
        if (sel == SP()) put(o, "head");
        else if (sel == SEL_BACK) put(o, "back");
        else if (sel == SEL_ADDA) put(o, "add:a");
        else if (sel == SEL_ADDB) put(o, "add:b");
        else put_u(o, (uint32_t)sel);
        return s;
    }
    if (ph()) {                                            /* #79 */
        static const char *const pn[9] = {"perf", "perf:preset", "perf:scenes", "perf:scenes:pick", "perf:gear", "perf:menu", "perf:chain",
                                          "perf:settings", "perf:save"};
        put(o, pn[on_preset >= 0 && on_preset < 9 ? on_preset : 0]);
        return s;
    }
    if (page < 0) {
        o = put(o, "home:");
        if (on_preset == 1) put(o, "preset");
        else if (on_preset == 4) put(o, "gear");
        else if (on_preset == 5) put(o, "menu");
        else if (on_preset) put(o, on_preset == 3 ? "scenes:pick" : "scenes");
        else if (sel == SEL_ADD) put(o, "add");
        else if (sel == SEL_ADD0) put(o, "add:start");
        else put_u(o, (uint32_t)sel);
        return s;
    }
    o = put(o, B[page].name); *o++ = ':';
    if (sel < 0) { put(o, "back"); return s; }             /* (v62b) */
    o = put_u(o, (uint32_t)sel);
    if (editing) put(o, ":edit");
    return s;
}
