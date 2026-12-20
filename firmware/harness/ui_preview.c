/* Desktop preview of the on-device UI: the real ui/ui.c drawing into a framebuffer through a fake
 * lcd.h, driven by scripted knob events. Writes one PPM per step.
 *   ui_preview outdir
 */
#include <stdio.h>
#include <string.h>
#include "lcd.h"
#include "ui.h"
#include "font8x16.h"
#include "drums.h"

static uint16_t fb[LCD_H][LCD_W];
static uint8_t chg[LCD_H][LCD_W];          /* value changes per pixel since flick_begin() */
static void px_set(int X, int Y, uint16_t c) { if (fb[Y][X] != c) { fb[Y][X] = c; if (chg[Y][X] < 255) chg[Y][X]++; } }

void lcd_init(void) {}
void lcd_fill(int x, int y, int w, int h, uint16_t c)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (i >= 0 && i < LCD_W && j >= 0 && j < LCD_H) px_set(i, j, c);
}
void lcd_char(int x, int y, char ch, uint16_t fg, uint16_t bg, int scale)
{
    if (ch < 0x20 || ch > 0x7E) ch = '?';
    const uint8_t *g = font8x16[ch - 0x20];
    for (int r = 0; r < 16 * scale; r++)
        for (int c = 0; c < 8 * scale; c++) {
            int on = (g[r / scale] >> (7 - c / scale)) & 1;
            int X = x + c, Y = y + r;
            if (X >= 0 && X < LCD_W && Y >= 0 && Y < LCD_H) fb[Y][X] = on ? fg : bg;
        }
}
void lcd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale)
{
    for (; *s; s++, x += 8 * scale) lcd_char(x, y, *s, fg, bg, scale);
}

static int wx, wy, ww, wi;
void lcd_window(int x, int y, int w, int h) { wx = x; wy = y; ww = w; wi = 0; (void)h; }
void lcd_put(uint16_t c)
{
    int X = wx + wi % ww, Y = wy + wi / ww;
    if (X >= 0 && X < LCD_W && Y >= 0 && Y < LCD_H) px_set(X, Y, c);
    wi++;
}

static void shot(const char *dir, const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", LCD_W, LCD_H);
    for (int y = 0; y < LCD_H; y++)
        for (int x = 0; x < LCD_W; x++) {
            uint16_t v = fb[y][x];
            unsigned char px[3] = {(unsigned char)((v >> 11) << 3), (unsigned char)(((v >> 5) & 63) << 2), (unsigned char)((v & 31) << 3)};
            fwrite(px, 1, 3, f);
        }
    fclose(f);
    printf("%-22s state %s\n", name, ui_state());
}

/* same blocks as the firmware app */
static volatile float gate_on = 1, gate_thr = -60, drive_on = 1, drive = 0.3f, tone = 0.7f, mix = 1;
static volatile float amp_on = 1, amp_in = 0, amp_out = 0, amp_model = 0;
#define M_COUNT 11
static const char *model_label(int i) { return i == 9 ? "10 SVT-VR Normal" : "None"; }
static volatile float amp_mode = 0, cab_len = 0;
#define CAB_LENS 5
static const char *amp_mode_label(int i) { return i ? "Fitted Filter" : "Native NAM A2 Lite"; }
static int amp_engine_shown(void) { return 1; }
static volatile float lv_scope[2], amp_nz[2];              /* #98: Normalize (levels.h) */
#define NZ_MAX 24.0f
static const char *act_learn(int run) { (void)run; return ""; }
static volatile float cab_len_ui = 0;
static int cab_len_rows_n(void) { return CAB_LENS; }
static const char *cab_len_ui_label(int i) { static const char *const t[CAB_LENS] = {"Full (85 ms)", "43 ms", "21 ms", "11 ms", "5 ms"}; return t[(unsigned)i % CAB_LENS]; }
static volatile float cab_on = 1, cab_ir = 0, cab_level = 0, cab_lcut = 20, cab_hcut = 20000;
static volatile float eq_on = 1, eq_type = 0;
static volatile float eq_par[16] = {20, 3, 100, 0, 250, 1, -2, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 0};
static volatile float eq_g6[7] = {3, 1, -2, 0, 2, 4, 0}, eq_g10[11] = {-6, 2, 4, 1, -3, -2, 0, 3, 5, -4, 0};
static volatile float geq_on = 1, geq[16] = {40, 0, 100, 0, 250, 1, -4, 400, 1.5f, 0, 2500, 1, 2, 4000, 12000, 0};
static volatile float mod_on = 0, mod_type = 0, rev_on = 1, rev_type = 0, delay_type = 0, delay_note = 1, delay_sync = 0;
static volatile float mod_kv[9][5] = {
    {0.8f, 0.5f, 0.5f}, {4, 0.4f}, {0.3f, 0.7f, 0.5f, 0.5f}, {0.5f, 0.8f, 0.4f, 1}, {2, 0.7f, 0}, {5, 0.6f, 0.3f},
    {0, 0.7f, 1}, {0.6f, 0.7f, 0.5f, 0, 1}, {10, 0.5f}};
static volatile float dly_kv[5][4] = {{0.35f, 0.35f}, {0.5f, 0.4f, 0.5f}, {0.5f, 0.4f, 0.4f, 0.4f}, {0.4f, 0.4f, 0.8f, 0.5f},
                                      {0.3f, 0.5f}};
static volatile float rev_kv[5][4] = {{0.5f, 0.6f, 0.3f}, {0.5f, 20, 0.5f, 0.35f}, {0.5f, 10, 0.6f, 0.35f}, {0.5f, 0.5f, 0.35f},
                                      {0.6f, 0.5f, 0.6f, 0.4f}};
static const char *ir_label(int i) { return i == 0 ? "1 Ampeg 8x10 SM57" : "None"; }
/* the Model / Variant rows (main.c v37), reduced: one model each, two IR variants */
struct picker { volatile float *gsel, *vsel; int ng; };
static volatile float amp_grp, amp_var, cab_grp, cab_var;
static struct picker pk_nam = {&amp_grp, &amp_var, 1}, pk_ir = {&cab_grp, &cab_var, 1};
static int pk_nvar(const struct picker *pk, int g) { return g == 0 ? (pk == &pk_ir ? 2 : 1) : 0; }
static const char *amp_model_label(int g) { return g == 0 ? "SVT-VR" : "?"; }
static const char *amp_var_label(int v) { return v == 0 ? "Normal" : "?"; }
static const char *cab_model_label(int g) { return g == 0 ? "Ampeg 8x10" : "?"; }
static const char *cab_var_label(int v) { return v == 0 ? "SM57" : v == 1 ? "Beta52" : "?"; }
static volatile float delay_on = 0, delay_time = 350, level = 0.45f;
static volatile float od_type = 0;
static volatile float od_k[10][4] = {{0}, {.5f, .5f}, {.5f, .5f}, {.5f, .5f}, {.5f, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f},
                                     {.5f, .5f, .5f}, {.5f, .5f, .5f}, {.5f, .5f, .5f}, {.5f, .5f, .5f}};
#include "../apps/v7-ui/blocks.h"

/* fake presets: 20 slots, a few used */
static const char *pnames[20] = {"Clean DI", "SVT Grit", 0, "Fuzz Lead Long Name That Is Cut", 0, 0, 0, "Slap"};
static int pcur = -1, psaved_drive_on = 1;
static unsigned pgen;
static const char *p_name(int i) { return pnames[i]; }
static int p_current(void) { return pcur; }
static int p_edited(void) { return pcur >= 0 && drive_on != (float)psaved_drive_on; }
static unsigned p_gen(void) { return pgen; }
static int p_load(int i) { pcur = i; psaved_drive_on = (int)drive_on; return 0; }
static char saved_name[32];
static int p_save(int i, const char *name) { snprintf(saved_name, sizeof saved_name, "%s", name); pnames[i] = saved_name; pcur = i; psaved_drive_on = (int)drive_on; pgen++; return 0; }
static volatile float pos[8] = {0, 1, 2, 3, 4, 5, 6, 7};
static const struct ui_presets ui_p = {20, p_name, p_current, p_edited, p_gen, p_load, p_save};
static volatile float charge_usb = 0, theme = 0;
static const char *theme_label(int i) { return i >= 0 && i < UI_THEMES ? ui_themes[i].name : "Custom"; }
/* Settings: like the firmware's (apps/v7-ui/main.c), a subset of the groups */
static volatile float nsize = 0, tiles = 0, fsbar = 1, sdsp = 1, sbat = 0, smsg = 1, fsl = 0, fsr = 1, wrap = 1, lights = 1, boot = 0;
static const char *l3(int i) { static const char *const t[] = {"Auto", "Large", "Medium"}; return t[i % 3]; }
static const char *ltile(int i) { static const char *const t[] = {"Setting", "On / Off", "Name only"}; return t[i % 3]; }
static const char *lbat(int i) { static const char *const t[] = {"Icon and %", "Icon", "%"}; return t[i % 3]; }
static const char *lmsg(int i) { static const char *const t[] = {"1 s", "1.5 s", "3 s", "5 s"}; return t[i % 4]; }
static const char *lfs(int i) { static const char *const t[] = {"Previous preset", "Next preset", "Gate on/off", "OD/FX on/off",
                                 "Amp on/off", "Cab on/off", "EQ on/off", "Mod on/off", "Delay on/off", "Reverb on/off"}; return t[i % 10]; }
static const char *lboot(int i) { static const char *const t[] = {"Last used", "First saved", "None"}; return t[i % 3]; }
static int armed;
static const char *reset(int run) { if (!run) return armed ? "Press again" : ""; armed = !armed; return armed ? "Press again to confirm" : "Settings reset to defaults"; }
static const struct ui_param g_display[] = {
    {"Theme", &theme, 0, UI_THEMES, 1, UI_LIST, 0, theme_label}, {"Preset name size", &nsize, 0, 2, 1, UI_LIST, 0, l3},
    {"Chain tiles show", &tiles, 0, 2, 1, UI_LIST, 0, ltile}, {"Footswitch bar", &fsbar, 0, 1, 1, UI_ONOFF, 0, 0},
    {"DSP load", &sdsp, 0, 1, 1, UI_ONOFF, 0, 0}, {"Battery", &sbat, 0, 2, 1, UI_LIST, 0, lbat},
    {"Message time", &smsg, 0, 3, 1, UI_LIST, 0, lmsg}};
static volatile float fmode = 0, btap = 0, bhold = 1, htime = 1, cyc = 1, jump = 0;
static const char *lfm(int i) { static const char *const t[] = {"Presets", "Scenes", "Stomp"}; return t[i % 3]; }
static const char *lboth(int i) { static const char *const t[] = {"Next mode", "Tuner", "Nothing"}; return t[i % 3]; }
static const char *lht(int i) { static const char *const t[] = {"0.5 s", "0.8 s", "1.2 s"}; return t[i % 3]; }
static const struct ui_param g_fs[] = {                    /* (v43c: as the firmware's) */
    {"Mode", &fmode, 0, 2, 1, UI_LIST, 0, lfm}, {"Tap both", &btap, 0, 2, 1, UI_LIST, 0, lboth},
    {"Hold both", &bhold, 0, 2, 1, UI_LIST, 0, lboth}, {"Hold time", &htime, 0, 2, 1, UI_LIST, 0, lht},
    {"Cycle: Presets", &cyc, 0, 1, 1, UI_ONOFF, 0, 0}, {"Cycle: Scenes", &cyc, 0, 1, 1, UI_ONOFF, 0, 0},
    {"Cycle: Stomp", &cyc, 0, 1, 1, UI_ONOFF, 0, 0}, {"After a preset: Scenes", &jump, 0, 1, 1, UI_ONOFF, 0, 0},
    {"Stomp: left", &fsl, 0, 9, 1, UI_LIST, 0, lfs}, {"Stomp: right", &fsr, 0, 9, 1, UI_LIST, 0, lfs},
    {"Wrap around", &wrap, 0, 1, 1, UI_ONOFF, 0, 0}, {"Lights", &lights, 0, 1, 1, UI_ONOFF, 0, 0},
    {"At power-on", &boot, 0, 2, 1, UI_LIST, 0, lboot}};
static const struct ui_param g_power[] = {{"Charge from computer", &charge_usb, 0, 1, 1, UI_ONOFF, 0, 0}};
static const struct ui_param g_reset[] = {{"Reset all settings", 0, 0, 0, 0, UI_ACTION, 0, reset}};
static const struct ui_group groups[] = {{"Display", g_display, 7, 0}, {"Controls", g_power, 1, 0}, {"Footswitches", g_fs, 13, 0},
                                         {"Audio", g_power, 1, 0}, {"Global EQ", 0, 0, &geq_block}, {"USB", g_power, 1, 0},
                                         {"Power", g_power, 1, 0}, {"Info", 0, 0, 0}, {"Reset all settings", g_reset, 1, 0}};
/* v56: Settings > Buttons (rows as the firmware's g_buttons, sample values) and the groups in their new order */
static int b_listen = -1;
static const char *const b_vals[] = {"Home", "Sys", "Save", "G-EQ", "None", "EQ + Mod", "Delay + Reverb", "Gate+OD/FX+Amp",
    "Save + Home", "None", "None", "None", "None", "None", "Gate", "OD/FX", "Amp", "Cab", "EQ", "Mod", "Delay", "Reverb"};
static const char *brow(int a, int run)
{
    if (run) { b_listen = a; return "Turn: cancel, press: none"; }
    return b_listen == a ? "Press buttons..." : a < 22 ? b_vals[a] : "None";
}
#define BF(i) static const char *bf##i(int r) { return brow(i, r); }
BF(0) BF(1) BF(2) BF(3) BF(4) BF(5) BF(6) BF(7) BF(8) BF(9) BF(10) BF(11) BF(12) BF(13) BF(14) BF(15) BF(16) BF(17)
static volatile float bmod = 0;
static const char *lmod(int i) { static const char *const t[] = {"Open the page", "Switch on/off"}; return t[i % 2]; }
#define BR(n, i) {n, 0, 0, 0, 0, UI_ACTION, 0, bf##i}
static const struct ui_param g_btn[] = {
    BR("Back", 0), BR("Settings", 1), BR("Save", 2), BR("Global EQ", 3), BR("Home page", 4), BR("Looper", 5),
    BR("Drums", 6), BR("Tuner", 7), BR("Tap tempo", 8), BR("Previous preset", 9), BR("Next preset", 10),
    BR("Previous scene", 11), BR("Next scene", 12), BR("Footswitch mode", 13),
    {"Block buttons", &bmod, 0, 1, 1, UI_LIST, 0, lmod}, BR("Gate page", 14), BR("OD/FX page", 15), BR("Amp page", 16),
    BR("Reverb page", 17), {"Reset the buttons", 0, 0, 0, 0, UI_ACTION, 0, reset}};
static const struct ui_group groups56[] = {{"Footswitches", g_fs, 13, 0}, {"Buttons", g_btn, 20, 0}, {"Looper", g_power, 1, 0},
    {"Drums", g_power, 1, 0}, {"Tuner", g_power, 1, 0}, {"Global EQ", 0, 0, &geq_block}, {"Display", g_display, 7, 0},
    {"Knob and lists", g_power, 1, 0}, {"Audio", g_power, 1, 0}, {"MIDI", g_power, 1, 0}, {"MIDI CCs", g_power, 1, 0},
    {"Bluetooth", g_power, 1, 0}, {"USB", g_power, 1, 0}, {"Power", g_power, 1, 0}, {"Info", 0, 0, 0},
    {"Reset all settings", g_reset, 1, 0}};
static int info(int i, char *l, char *v)
{
    static const char *const t[][2] = {{"Firmware", "Open Stomp v27"}, {"Uptime", "0:12:34"}, {"Battery", "62%   3.90 V"},
        {"Charging", "Yes"}, {"USB power", "Yes"}, {"Computer", "Connected"}, {"USB audio", "Idle"},
        {"DSP load", "71%   max 80%"}, {"Overloads", "0"}, {"Input peak", "-14.2 dB"}, {"Presets saved", "4 of 20"},
        {"Amp model", "SVT-VR Normal"}, {"Cab IR", "Ampeg 8x10 SM57"}, {"Theme", "Midnight"}};
    static const int c[] = {1, 1, 1, 3, 1, 5, 2, 1, 2, 1, 1, 1, 1, 1};
    if (i < 0 || i >= 14) return UI_INFO_END;
    strcpy(l, t[i][0]); strcpy(v, t[i][1]);
    return c[i];
}
static int pscene;                                         /* v42: the scene shown on Home (0: none) */
static int pmode;                                          /* v43: the footswitch mode tag (0: none, 1..3) */
static uint16_t ptag;                                      /* v57: its box colour (0: none) */
static void scene_go(int c) { pscene = c + 1; }
static uint8_t pko;                                        /* v62: knob only (the Tiny Stomp): UI_KO_* */
static uint8_t pperf, pnm;                                 /* #79: the Performance Home, the tiles' names */
static void prefs(void)
{
    struct ui_prefs p = {(uint8_t)nsize, (uint8_t)tiles, fsbar > 0.5f, sdsp > 0.5f, (uint8_t)sbat, 30, 1, 1, 0, 0, wrap > 0.5f,
                         {(uint8_t)fsl, (uint8_t)fsr}, 120, (uint8_t)pscene, (uint8_t)pmode, 0, ptag, 0, pko, 0, {0, 0},
                         {0, 0}, {0, 0}, pperf, pnm};
    ui_set_prefs(&p);
}

static const char *lab_lpos(int i) { return i ? "Before the effects" : "After the effects"; }
static const char *lab_lafter(int i) { return i ? "Overdub" : "Play"; }
static const char *lab_bpm(int i) { static char b[12]; snprintf(b, sizeof b, "%d BPM", i); return b; }

/* v58: a free chain: the eight, then the copies (Delay 2, ...), as main.c builds ublk */
static struct ui_block fcb[19];
static volatile float fpos[19], fon[9] = {1, 1, 1, 1, 1, 0, 1, 1, 1}, add_req = -1;
static const char *const fnm[9] = {"OD/FX 2", "OD/FX 3", "EQ 2", "EQ 3", "Mod 2", "Mod 3", "Delay 2", "Delay 3", "Reverb 2"};
static const char *const fab[9] = {"OD 2", "OD 3", "EQ 2", "EQ 3", "MOD 2", "MOD 3", "DLY 2", "DLY 3", "REV 2"};
static const char *const fkn[8] = {"Gate", "OD/FX", "Amp", "Cab", "EQ", "Mod", "Delay", "Reverb"};
static const char *lab_add(int k) { return k == 2 ? "Amp (in the chain)" : k == 6 ? "Delay (2 of 3)" : fkn[k]; }
static const struct ui_param add_p = {"Add a block", &add_req, 0, 7, 1, UI_LIST, 0, lab_add};
static void f_remove(int b) { fpos[b] = -1; }
static const char *act_fx(int k) { return k ? 0 : "Free"; }
static const char *act_none(int k) { return k ? 0 : ""; }
static const struct ui_param pp_rows[] = {{"Chain", 0, 0, 0, 0, UI_ACTION, 0, act_fx}, {"Clear the chain", 0, 0, 0, 0, UI_ACTION, 0, act_none},
                                          {"Save / rename", 0, 0, 0, 0, UI_ACTION, 0, act_none}};
static const struct ui_group pp_grp[] = {{"Preset", pp_rows, 3, 0}};
static void free_chain(const int8_t *list, int n)
{
    static const uint8_t xk[9] = {1, 1, 4, 4, 5, 5, 6, 6, 7};
    for (int b = 0; b < 8; b++) fcb[b] = blocks[b];
    for (int i = 0; i < 9; i++) {
        fcb[8 + i] = blocks[xk[i]];
        fcb[8 + i].name = fnm[i]; fcb[8 + i].abbr = fab[i]; fcb[8 + i].on = &fon[i]; fcb[8 + i].kind = (uint8_t)(xk[i] + 1);
    }
    for (int b = 0; b < 17; b++) fpos[b] = -1;
    for (int k = 0; k < n; k++) fpos[list[k]] = (float)k;
    struct ui_chain c = {1, 12, &add_p, f_remove, 0, -1, 0};
    ui_init(fcb, 17); ui_set_presets(&ui_p); ui_set_chain(fpos); ui_set_chain_mode(&c);
    ui_input(0, 0, 1);
}

/* build 83: the Split (18): row A / B (frow), its page (the Merge), a block page's Path / Output rows */
static volatile float frow[19], fsplit_on = 1, fmerge[4] = {0, -3, -1, 1}, fpath, fstm;
static const struct ui_param split_p[] = {{"Level A", &fmerge[0], -60, 12, 1, UI_DB, 0, 0}, {"Pan A", &fmerge[2], -1, 1, 0.05f, UI_PAN, 0, 0},
                                          {"Level B", &fmerge[1], -60, 12, 1, UI_DB, 0, 0}, {"Pan B", &fmerge[3], -1, 1, 0.05f, UI_PAN, 0, 0}};
static const char *lab_path(int i) { return i == 1 ? "Row A" : i == 2 ? "Row B" : "Main"; }
static const char *lab_stm(int i) { return i ? "Mono" : "Stereo"; }
static struct ui_param xtra_p[2];
static const struct ui_param *f_extra(int b, uint8_t *n)
{
    int k = 0;
    if (b != 0 && b != 2 && b != 3 && b != 18 && fpos[b] >= 0) xtra_p[k++] = (struct ui_param){"Path", &frow[b], 0, 2, 1, UI_LIST, 0, lab_path};
    if (b == 5 || b == 6 || b == 7 || (b >= 12 && b < 17)) xtra_p[k++] = (struct ui_param){"Output", &fstm, 0, 1, 1, UI_LIST, 0, lab_stm};
    *n = (uint8_t)k;
    return xtra_p;
}
static void split_chain(const int8_t *list, const int8_t *rows, int n)
{
    free_chain(0, 0);
    fcb[17] = blocks[1]; fcb[17].name = "Wah"; fcb[17].kind = 0; fcb[17].icon = UI_IC_WAH;
    fcb[18] = (struct ui_block){"Split", &fsplit_on, split_p, 4, 0x9E7A, "Split", 0, 0, 0, 0, UI_IC_SPLIT};
    for (int b = 0; b < 19; b++) { fpos[b] = -1; frow[b] = 0; }
    for (int k = 0; k < n; k++) { fpos[list[k]] = (float)k; frow[list[k]] = rows[k]; }
    struct ui_chain c = {1, 12, &add_p, f_remove, frow, 18, f_extra};
    ui_init(fcb, 19); ui_set_chain(fpos); ui_set_chain_mode(&c);
    ui_input(0, 0, 1);
}

/* The firmware draws into a framebuffer and sends finished frames (lcd.c), so a shot of fb after each step is what
 * the panel shows. */
static const char *kr(int r) { return r ? 0 : ""; }      /* v62: the menu's rows (as main.c's) */
static const struct ui_param krows[] = {{"Settings", 0, 0, 0, 0, UI_ACTION, 0, kr},
    {"Global EQ", 0, 0, 0, 0, UI_ACTION, 0, kr}, {"Tuner", 0, 0, 0, 0, UI_ACTION, 0, kr},
    {"Looper", 0, 0, 0, 0, UI_ACTION, 0, kr}, {"Drums", 0, 0, 0, 0, UI_ACTION, 0, kr}};
static const struct ui_group kmenu[] = {{"Menu", krows, 5, 0}};
int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    struct ui_power pw = {62, 3905, 1, 1, 1, 0, 1};      /* (v49: Bluetooth connected: its logo) */
    pnames[3] = "Fuzz Lead";
    ui_power(&pw); ui_footer(712);
    ui_init(blocks, NBLOCKS); ui_set_presets(&ui_p); ui_set_chain(pos); ui_set_settings(groups, 8); ui_set_info(info);
    od_type = 8; amp_model = 9;
    p_load(3); drive_on = 0; ui_input(0, 0, 0);                            shot(dir, "01-home");
    ui_input(1, 0, 0); ui_input(1, 0, 0);                                  shot(dir, "02-home-od-selected");
    ui_input(0, 1, 0);                                                     shot(dir, "03-odfx-page");
    ui_input(1, 0, 0); ui_input(1, 0, 0); ui_input(0, 1, 0); ui_input(1, 0, 0); shot(dir, "04-odfx-editing-gain");
    ui_input(0, 1, 0); ui_input(-1, 0, 0); ui_input(0, 1, 0);
    for (int i = 0; i < 4; i++) ui_input(-1, 0, 0);
    ui_input(0, 1, 0);                                                     shot(dir, "05-odfx-boost-rc");
    ui_input(0, 0, 1); ui_input(0, 0, 1); ui_block_button(2, "Amp");     shot(dir, "06-amp-page");
    ui_input(1, 0, 0); ui_hold();                                          shot(dir, "06b-model-picker");
    ui_input(-2, 0, 0); ui_input(0, 1, 0);                                 shot(dir, "06c-picker-empty");
    for (int i = 0; i < 40; i++) ui_refresh();
    ui_input(0, 0, 1);
    ui_input(0, 0, 1); ui_input(-9, 0, 0);                                 shot(dir, "07-home-name-selected");
    ui_input(0, 1, 0);                                                     shot(dir, "08-presets");
    ui_input(-2, 0, 0); ui_input(0, 1, 0);                                 shot(dir, "08b-preset-loaded-home");
    ui_input(-9, 0, 0); ui_input(0, 1, 0); ui_input(2, 0, 0); ui_input(0, 1, 0);   /* Fuzz Lead again */
    for (int i = 0; i < 40; i++) ui_refresh();
    ui_input(-9, 0, 0); ui_input(0, 1, 0);
    ui_input(0, 0, 1); ui_save_button(); ui_input(1, 0, 0);                shot(dir, "09-save");
    ui_save_button();                                                      shot(dir, "10-name");
    ui_input(0, 0, 1); ui_input(0, 0, 1); ui_sys_button();                 shot(dir, "11-settings");
    ui_input(0, 1, 0); ui_input(1, 0, 0); ui_input(0, 1, 0); ui_input(1, 0, 0); shot(dir, "12-settings-display");
    ui_input(0, 1, 0); ui_input(-1, 0, 0); ui_hold();                      shot(dir, "12a-theme-picker");
    ui_input(0, 0, 1); ui_input(0, 0, 1); ui_input(2, 0, 0); ui_input(0, 1, 0); ui_input(0, 1, 0); ui_input(3, 0, 0); shot(dir, "12b-settings-fs-edit");
    ui_input(0, 1, 0); ui_input(0, 0, 1); ui_input(5, 0, 0); ui_input(0, 1, 0); ui_input(3, 0, 0); shot(dir, "12c-info");
    ui_input(0, 0, 1); ui_input(1, 0, 0); ui_input(0, 1, 0);                shot(dir, "12d-reset-armed");
    ui_sys_button(); prefs(); for (int i = 0; i < 40; i++) ui_refresh();   shot(dir, "12e-home-fs-blocks");
    ui_input(3, 0, 0); ui_hold(); ui_input(2, 0, 0);                       shot(dir, "13-move");
    ui_input(0, 1, 0); ui_message("Saved to 04: ", "Fuzz Lead");          shot(dir, "14-message");
    for (int i = 0; i < 40; i++) ui_refresh();
    pnames[3] = "Ampeg Slap Bass DI"; pgen++; ui_input(-9, 0, 0);        shot(dir, "15-home-long-name");
    pnames[3] = "Fuzz Lead Long Name That Is Cut"; pgen++; ui_refresh();   shot(dir, "16-home-too-long");
    pnames[3] = "Fuzz Lead"; pgen++;
    for (int t = 0; t < UI_THEMES; t++) {
        char n[48];
        ui_set_theme(&ui_themes[t]); ui_refresh();
        snprintf(n, sizeof n, "t%d-%s", t, ui_themes[t].name);
        for (char *c = n; *c; c++) if (*c == ' ') *c = '-';
        shot(dir, n);
    }
    ui_set_theme(&ui_themes[6]); ui_block_button(1, "OD/FX");            shot(dir, "t6-amber-odfx-page");
    ui_set_theme(&ui_themes[0]); ui_input(0, 0, 1); od_type = 0; drive_on = 1; ui_refresh(); shot(dir, "17-home-drive-type0");

    /* EQ (v29): the curve on the page and on Home; Parametric, Graphic 6, Graphic 10; the global EQ from Settings */
    eq_par[0] = 80; eq_par[1] = 4; eq_par[6] = -4; eq_par[7] = 700; eq_par[8] = 1.4f; eq_par[9] = 3; eq_par[10] = 3200;
    eq_par[11] = 2; eq_par[12] = -2; eq_par[14] = 9000;
    ui_block_button(4, "EQ");                                              shot(dir, "e1-eq-parametric");
    ui_input(4, 0, 0);                                                     shot(dir, "e2-eq-bass-selected");
    ui_input(5, 0, 0); ui_input(0, 1, 0); ui_input(3, 0, 0);               shot(dir, "e3-eq-mid-editing");
    ui_input(0, 1, 0); ui_input(8, 0, 0);                                  shot(dir, "e3b-eq-high-cut");
    ui_input(-20, 0, 0); ui_input(1, 0, 0); ui_input(0, 1, 0); ui_input(1, 0, 0); ui_input(0, 1, 0); ui_input(4, 0, 0);
                                                                           shot(dir, "e4-eq-graphic6");
    ui_input(-4, 0, 0); ui_input(0, 1, 0); ui_input(1, 0, 0); ui_input(0, 1, 0); ui_input(10, 0, 0);
                                                                           shot(dir, "e5-eq-graphic10");
    eq_presets_poll(); ui_input(-9, 0, 0); ui_hold();                      shot(dir, "e5c-eq-preset-picker");
    ui_input(3, 0, 0); ui_input(0, 1, 0); eq_presets_poll(); ui_refresh(); shot(dir, "e5d-eq-preset-bright");
    eq_presets_poll(); ui_input(9, 0, 0); ui_input(0, 1, 0); ui_input(1, 0, 0); ui_input(0, 1, 0); ui_input(-9, 0, 0);
    eq_presets_poll(); ui_refresh();                                       shot(dir, "e5e-eq-edited-custom");
    eq_on = 0; ui_refresh();                                               shot(dir, "e5b-eq-off");
    eq_on = 1; ui_input(0, 0, 1);                                          shot(dir, "e6-home-eq-tile");
    ui_sys_button(); ui_input(4, 0, 0);                                    shot(dir, "e7-settings-global-eq");
    ui_input(0, 1, 0); ui_input(9, 0, 0); eq_presets_poll(); ui_refresh(); shot(dir, "e8-global-eq");
    ui_input(-9, 0, 0); ui_input(1, 0, 0); ui_hold();                      shot(dir, "e8b-global-eq-presets");
    ui_input(0, 0, 1);
    ui_input(0, 0, 1);                                                     shot(dir, "e9-back-to-settings");
    eq_type = 0; ui_sys_button();
    ui_splash("Custom firmware, build 34");                                shot(dir, "00-splash");
    /* Mod / Delay / Reverb types (v34) */
    mod_on = 1; delay_on = 1; ui_input(0, 0, 1); ui_input(0, 0, 1);
    ui_block_button(5, "Mod"); ui_input(1, 0, 0); ui_hold();               shot(dir, "f1-mod-types");
    ui_input(7, 0, 0); ui_input(0, 1, 0);                                  shot(dir, "f2-mod-envelope-filter");
    ui_block_button(6, "Delay"); ui_input(1, 0, 0); ui_input(0, 1, 0); ui_input(2, 0, 0); ui_input(0, 1, 0);
                                                                           shot(dir, "f3-delay-tape");
    ui_block_button(7, "Reverb"); ui_input(1, 0, 0); ui_hold(); ui_input(4, 0, 0); ui_input(0, 1, 0);
                                                                           shot(dir, "f4-reverb-shimmer");
    ui_input(0, 0, 1);                                                     shot(dir, "f5-home-types");
    /* Cab low / high cut (v39) */
    cab_lcut = 40; cab_hcut = 7000; ui_block_button(3, "Cab");              shot(dir, "g1-cab-cuts");
    cab_lcut = 20; cab_hcut = 20000; ui_refresh();                         shot(dir, "g2-cab-cuts-off");
    /* the tuner (v39): the UI suspended under it, then back */
    ui_input(0, 0, 1);
    ui_message("Battery low: ", "9%");                                    /* (not drawn over the tuner) */
    ui_suspend(1); ui_tuner_open();
    struct ui_tuner tn = {0, 0, 0, 0, 0, 440, 0};
    ui_tuner_draw(&tn, 0);                                                 shot(dir, "u1-tuner-waiting");
    tn = (struct ui_tuner){1, 1, 28, -0.6f, 41.19f, 440, 0};
    for (uint32_t ms = 0; ms <= 400; ms += 20) { ui_tuner_draw(&tn, ms); } shot(dir, "u2-tuner-E1-in-tune");
    tn = (struct ui_tuner){1, 1, 33, -7.4f, 54.76f, 440, 0};
    for (uint32_t ms = 400; ms <= 800; ms += 20) { ui_tuner_draw(&tn, ms); } shot(dir, "u3-tuner-A1-flat");
    tn = (struct ui_tuner){1, 1, 42, 23.0f, 93.75f, 440, 0};
    for (uint32_t ms = 800; ms <= 900; ms += 20) { ui_tuner_draw(&tn, ms); } shot(dir, "u4-tuner-F#2-sharp");
    tn = (struct ui_tuner){1, 0, 42, 23.0f, 93.75f, 442, 1};
    ui_tuner_draw(&tn, 920);                                               shot(dir, "u5-tuner-held-muted-442");
    ui_set_theme(&ui_themes[2]); tn = (struct ui_tuner){1, 1, 61, 0.3f, 277.23f, 440, 0};
    ui_tuner_draw(&tn, 940);                                               shot(dir, "u6-tuner-ocean-C#4");
    ui_set_theme(&ui_themes[0]); ui_suspend(0);                            shot(dir, "u7-back-from-tuner");
    /* scenes (v42): Home's scene boxes; footswitches Previous scene (left) and Scene 3 (right) */
    fsl = UI_FS_SCENE_PREV(8); fsr = UI_FS_SCENE_1(8) + 2; pscene = 2; prefs(); ui_input(0, 0, 1); for (int i = 0; i < 40; i++) ui_refresh();
                                                                           shot(dir, "s1-home-scene-2");
    pscene = 3; prefs(); for (int i = 0; i < 40; i++) ui_refresh();                                 shot(dir, "s2-home-scene-3-lit");
    /* footswitch modes (v43): the tag between the two jobs; the scene boxes picked with the knob */
    fsl = 0; fsr = 1; pscene = 0; pmode = 1; prefs(); for (int i = 0; i < 40; i++) ui_refresh();
                                                                           shot(dir, "t1-home-mode-presets");
    fsl = UI_FS_SCENE_PREV(8); fsr = UI_FS_SCENE_NEXT(8); pscene = 2; pmode = 2; prefs();
    ui_set_scene_go(scene_go); ui_input(-9, 0, 0); ui_input(1, 0, 0); for (int i = 0; i < 40; i++) ui_refresh();
                                                                           shot(dir, "t2-home-knob-on-scenes");
    ui_input(0, 1, 0); ui_input(1, 0, 0); prefs(); for (int i = 0; i < 40; i++) ui_refresh();
                                                                           shot(dir, "t3-home-picking-scene-3");
    ui_input(0, 1, 0); fsl = 10; fsr = 8; pmode = 3; pscene = 0; prefs(); for (int i = 0; i < 40; i++) ui_refresh();
                                                                           shot(dir, "t4-home-mode-stomp");
    fsl = 0; fsr = 1; pmode = 0; prefs();
    ui_sys_button(); ui_input(-9, 0, 0); ui_input(2, 0, 0); ui_input(0, 1, 0); ui_input(1, 0, 0);
    for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "t5-settings-footswitches");
    btap = 1; bhold = 0; ui_input(8, 0, 0); for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "t6-settings-footswitches-end");
    btap = 0; bhold = 1; ui_sys_button();
    /* the looper (v45): Looper mode's bar while recording, playing (the progress line), overdubbing */
    fsl = UI_FS_LOOP_A(8); fsr = UI_FS_LOOP_B(8); pmode = 4; pscene = 1; prefs();
    struct ui_looper lr = {1, 0, 0, 12, 151, 0};
    ui_set_looper(&lr); for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "t7-looper-rec");
    struct ui_looper lp = {2, 0, 90, 12, 151, 0};
    ui_set_looper(&lp); for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "t8-looper-play");
    struct ui_looper ld = {3, 0, 200, 12, 151, 0};
    ui_set_looper(&ld); for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "t9-looper-dub");
    /* v57: the mode tag on the footswitch lights' colour */
    fsl = 0; fsr = 1; pmode = 1; pscene = 0; ptag = RGB565(255, 200, 40); prefs(); for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "c1-tag-presets-yellow");
    fsl = UI_FS_SCENE_PREV(8); fsr = UI_FS_SCENE_NEXT(8); pmode = 2; pscene = 2; ptag = RGB565(80, 140, 255); prefs();
    for (int i = 0; i < 20; i++) ui_refresh();                             shot(dir, "c2-tag-scenes-blue");
    fsl = 10; fsr = 8; pmode = 3; pscene = 0; ptag = RGB565(235, 235, 235); prefs(); for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "c3-tag-stomp-white");
    fsl = UI_FS_LOOP_A(8); fsr = UI_FS_LOOP_B(8); pmode = 4; pscene = 1; ptag = RGB565(150, 200, 255); prefs();
    ui_set_looper(&lr); for (int i = 0; i < 20; i++) ui_refresh();        shot(dir, "c4-tag-looper-rec-lightblue");
    ptag = 0;
    struct ui_looper le = {0, 0, 0, 0, 151, 0};
    ui_set_looper(&le); fsl = 0; fsr = 1; pmode = 0; pscene = 0; prefs();
    struct ui_drums dd = {1, 1, 120, 0, 0, 0, 0, 0};                        /* v51: the drums playing: the tempo and the beat light */
    ui_set_drums(&dd); for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "w1-drums-downbeat");
    dd.beat = 0; ui_set_drums(&dd); for (int i = 0; i < 20; i++) ui_refresh();
    shot(dir, "w2-drums-between");
    dd.run = 0; ui_set_drums(&dd);

    /* v52: the Looper and Drums pages (the button pairs): a status panel, then their settings */
    static volatile float lp_on = 0, lp_level = 0, lp_pos = 0, lp_after = 0, dr_run = 0, dr_pat = 1, dr_bpm = 100,
                          dr_level = -6, dr_tap = 1;
    static const struct ui_param p_lp[] = {
        {"Loop level", &lp_level, -12, 6, 1, UI_DB, 0, 0},
        {"Position", &lp_pos, 0, 1, 1, UI_LIST, 0, lab_lpos},
        {"After recording", &lp_after, 0, 1, 1, UI_LIST, 0, lab_lafter},
    };
    static const struct ui_block lpb = {"Looper", &lp_on, p_lp, 3, RGB565(110, 220, 140), 0, 0, 0, UI_PANEL_LOOPER, 0};
    static const struct ui_param p_dr[] = {
        {"Pattern", &dr_pat, 0, DRUMS_PATTERNS - 1, 1, UI_LIST, 0, drums_name},
        {"Tempo", &dr_bpm, 40, 240, 1, UI_LIST, 0, lab_bpm},
        {"Level", &dr_level, -24, 6, 1, UI_DB, 0, 0},
        {"Tempo follows tap", &dr_tap, 0, 1, 1, UI_ONOFF, 0, 0},
    };
    static const struct ui_block drb = {"Drums", &dr_run, p_dr, 4, RGB565(250, 120, 190), 0, 0, 0, UI_PANEL_DRUMS, 0};
    struct ui_looper l0 = {0, 0, 0, 0, 151, 0};
    ui_set_looper(&l0); ui_page_chord(&lpb, 1);                               shot(dir, "x1-looper-page-empty");
    struct ui_looper l1 = {1, 0, 0, 7, 151, 74};
    ui_set_looper(&l1); ui_refresh();                                      shot(dir, "x2-looper-recording");
    struct ui_looper l2 = {2, 0, 100, 7, 151, 74};
    ui_set_looper(&l2); ui_refresh();                                      shot(dir, "x3-looper-playing");
    struct ui_looper l3 = {3, 0, 180, 7, 151, 74};
    ui_set_looper(&l3); ui_refresh();                                      shot(dir, "x4-looper-overdub");
    static uint8_t wave[240];                              /* build 140: the waveform (a phrase: notes decaying) */
    for (int i = 0; i < 240; i++) { int k = i % 40; wave[i] = (uint8_t)(k < 2 ? 60 + 90 * k : 240 - k * 5 > 20 ? 240 - k * 5 : 20); }
    struct ui_looper lw = {2, 0, 100, 7, 151, 74, wave, 240, 1, 0};
    ui_set_looper(&lw); ui_refresh();                                      shot(dir, "x6-looper-wave-playing");
    struct ui_looper lw2 = {3, 0, 180, 7, 151, 74, wave, 240, 2, 1};
    ui_set_looper(&lw2); ui_refresh();                                     shot(dir, "x7-looper-wave-dub-rev");
    struct ui_looper la = {5, 0, 0, 0, 151, 0};
    ui_set_looper(&la); ui_refresh();                                      shot(dir, "x8-looper-armed");
    struct ui_looper l4 = {4, 0, 0, 7, 151, 74};
    ui_set_looper(&l4); ui_page_chord(&lpb, 1);                               shot(dir, "x5-looper-stopped-off");
    ui_set_looper(&l0); ui_input(0, 0, 1);
    struct ui_drums d1 = {0, 0, 100, 1, (uint8_t)drums_steps(1), (uint8_t)drums_per_beat(1), 0, drums_mark};
    ui_set_drums(&d1); ui_page_chord(&drb, 1);
    d1.run = (uint8_t)(dr_run > 0.5f); d1.now = 4; d1.beat = 2; ui_set_drums(&d1); ui_refresh(); shot(dir, "y1-drums-page-rock");
    dr_pat = 5; d1.pat = 5; d1.now = 7; d1.beat = 0; ui_set_drums(&d1); ui_refresh(); shot(dir, "y2-drums-funk");
    dr_pat = 10; d1.pat = 10; d1.steps = (uint8_t)drums_steps(10); d1.per_beat = (uint8_t)drums_per_beat(10); d1.now = 3;
    ui_set_drums(&d1); ui_refresh();                                       shot(dir, "y3-drums-blues-12-8");
    dr_pat = 14; d1.pat = 14; d1.steps = (uint8_t)drums_steps(14); d1.per_beat = (uint8_t)drums_per_beat(14); d1.now = 20;
    ui_set_drums(&d1); ui_refresh();                                       shot(dir, "y4-drums-bossa-32");
    dr_pat = 0; d1.pat = 0; d1.steps = (uint8_t)drums_steps(0); d1.per_beat = (uint8_t)drums_per_beat(0); d1.now = 8;
    ui_set_drums(&d1); ui_refresh();                                       shot(dir, "y5-drums-metronome");
    ui_page_chord(&drb, 1); d1.run = 0; ui_set_drums(&d1); ui_refresh();     shot(dir, "y6-drums-stopped");
    ui_input(3, 0, 0); ui_refresh();                                       shot(dir, "y7-drums-rows-scrolled");
    /* v56: the Settings list in its new order, Settings > Buttons, a row listening */
    ui_input(0, 0, 1); ui_input(0, 0, 1); ui_input(0, 0, 1);
    ui_set_settings(groups56, 16); ui_sys_button();                        shot(dir, "b1-settings-new-order");
    ui_input(1, 0, 0); ui_input(0, 1, 0);                                  shot(dir, "b2-buttons");
    ui_input(5, 0, 0);                                                     shot(dir, "b3-buttons-looper");
    ui_input(2, 0, 0); ui_input(0, 1, 0); ui_refresh();                    shot(dir, "b4-buttons-listening");
    ui_input(7, 0, 0); ui_refresh();                                       shot(dir, "b5-buttons-blocks");
    for (int i = 0; i < 200; i++) ui_refresh();                           /* the listening row's message times out */
    /* v58: free chains: few blocks show more (two lines), many show the name on the block's colour; the Add tile */
    ui_input(0, 0, 1); ui_input(0, 0, 1); ui_input(0, 0, 1);
    gate_on = drive_on = amp_on = cab_on = delay_on = rev_on = 1;
    free_chain(0, 0);                                                      shot(dir, "h1-free-empty");
    ui_input(2, 0, 0);                                                     shot(dir, "h2-free-add-selected");
    ui_input(0, 1, 0); ui_input(6, 0, 0);                                  shot(dir, "h3-free-add-list");
    ui_input(0, 0, 1);
    static const int8_t fl3[] = {2, 3, 6};
    free_chain(fl3, 3);                                                     shot(dir, "h4-free-3");
    static const int8_t fl5[] = {0, 1, 2, 3, 6, 14};
    free_chain(fl5, 6);                                                     shot(dir, "h5-free-6");
    static const int8_t fl8[] = {0, 1, 8, 2, 3, 6, 14, 7};
    free_chain(fl8, 8);                                                     shot(dir, "h6-free-8");
    static const int8_t fl12[] = {0, 1, 8, 9, 2, 3, 4, 10, 13, 6, 14, 7};
    free_chain(fl12, 12);                                                   shot(dir, "h7-free-12");
    ui_input(11, 0, 0);                                                    shot(dir, "h8-free-12-selected");
    ui_block_button(6, "Delay");                                           shot(dir, "h9-delay-page");
    ui_block_button(6, "Delay");                                           shot(dir, "ha-delay2-page");
    ui_input(30, 0, 0);                                                    shot(dir, "hb-remove-row");
    /* v59: the gear (the Preset page), the order lines, the darker small tiles */
    free_chain(fl12, 12); ui_set_preset_page(pp_grp, 1); ui_input(1, 0, 0);    shot(dir, "p1-gear-selected");
    ui_input(0, 1, 0);                                                     shot(dir, "p2-preset-page");
    ui_input(0, 0, 1); ui_input(3, 0, 0);                                  shot(dir, "p3-12-selected-dark");
    free_chain(fl8, 8); ui_set_preset_page(pp_grp, 1);                        shot(dir, "p4-free-8-links");
    free_chain(fl5, 6); ui_set_preset_page(pp_grp, 1);                        shot(dir, "p5-free-6-links");
    free_chain(fl3, 3); ui_set_preset_page(pp_grp, 1);                        shot(dir, "p6-free-3-links");
    ui_input(2, 0, 0);                                                     shot(dir, "p6b-add-start-selected");
    ui_input(4, 0, 0);                                                     shot(dir, "p6c-add-end-selected");
    ui_input(-9, 0, 0);
    static const int8_t fl1[] = {2}, fl2[] = {2, 3};
    free_chain(fl1, 1); ui_set_preset_page(pp_grp, 1);                        shot(dir, "q1-free-1");
    free_chain(fl2, 2); ui_set_preset_page(pp_grp, 1);                        shot(dir, "q2-free-2");
    static const int8_t fl4[] = {0, 2, 3, 6};
    free_chain(fl4, 4); ui_set_preset_page(pp_grp, 1);                        shot(dir, "q3-free-4");
    static const int8_t fl8b[] = {0, 1, 8, 2, 3, 6, 14, 7};
    free_chain(fl8b, 8); ui_set_preset_page(pp_grp, 1);                       shot(dir, "q4-free-8");
    free_chain(fl3, 3); ui_set_preset_page(pp_grp, 1);
    pscene = 2; prefs(); ui_refresh();                                     shot(dir, "p7-gear-and-scenes");
    pscene = 0; prefs();
    { struct ui_chain fx = {0, 8, 0, 0, 0, -1, 0}; ui_set_chain_mode(&fx); }
    ui_init(blocks, NBLOCKS); ui_set_presets(&ui_p); ui_set_chain(pos); ui_set_preset_page(pp_grp, 1); ui_input(0, 0, 1); shot(dir, "p8-fixed-links");
    /* build 83: the Split: its tile on Home, its view (row A above, B below), its page, Path on a row's block, moving */
    {
        static const int8_t sl[] = {0, 1, 2, 3, 18, 5, 14, 6, 7}, sr[] = {0, 0, 0, 0, 0, 1, 2, 2, 0};
        split_chain(sl, sr, 9); ui_set_preset_page(pp_grp, 1);
        ui_select(18);                                                     shot(dir, "s1-split-tile");
        ui_input(0, 1, 0);                                                 shot(dir, "s2-split-view");
        ui_input(-2, 0, 0);                                                shot(dir, "s3-split-title");
        ui_input(0, 1, 0);                                                 shot(dir, "s4-split-page");
        ui_input(0, 0, 1); ui_input(3, 0, 0);                              shot(dir, "s5-split-add-a");
        ui_input(1, 0, 0); ui_input(0, 1, 0); ui_input(20, 0, 0);          shot(dir, "s6-row-block-page-path");
        ui_input(0, 0, 1); ui_hold();                                      shot(dir, "s7-moving-in-row");
        ui_input(0, 0, 1);
        static const int8_t sl4[] = {2, 3, 18, 1, 8, 4, 5, 6, 14, 15, 7}, sr4[] = {0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 0};
        split_chain(sl4, sr4, 11); ui_set_preset_page(pp_grp, 1);
        ui_select(1);                                                      shot(dir, "s8-split-view-full");
        ui_input(0, 0, 1);                                                 shot(dir, "s9-home-11");
        ui_input(0, 0, 1);
    }
    /* v60g: an edited preset: a "*" after its name (Home, a block page's status bar, the preset list) */
    p_load(3); drive_on = !psaved_drive_on; ui_refresh();                  shot(dir, "y1-edited-home");
    ui_block_button(2, "Amp");                                             shot(dir, "y2-edited-page");
    ui_input(0, 0, 1); ui_input(-20, 0, 0); ui_input(0, 1, 0);             shot(dir, "y3-edited-list");
    ui_input(0, 0, 1);
    /* v62: knob only (the Tiny Stomp): the menu icon, the menu, hold = Back, the Name page's options */
    pko = UI_KO_ON | UI_KO_ICON | UI_KO_HOLD; prefs(); ui_set_menu(kmenu); ui_set_preset_page(pp_grp, 1);
    ui_home_button(); ui_input(-30, 0, 0); for (int i = 0; i < 40; i++) ui_refresh(); shot(dir, "k1-menu-icon-selected");
    ui_input(2, 0, 0);                                                     shot(dir, "k1b-gear-selected");
    ui_input(-2, 0, 0); ui_input(0, 1, 0);                                 shot(dir, "k2-menu");
    ui_input(-1, 0, 0);                                                    shot(dir, "k2b-menu-back");
    ui_input(0, 1, 0); ui_sys_button(); ui_input(-1, 0, 0);                shot(dir, "k4-settings-back");
    ui_input(1, 0, 0); ui_input(0, 1, 0);                                  shot(dir, "k4b-settings-group");
    ui_hold(); ui_hold(); ui_input(1, 0, 0); ui_input(1, 0, 0); ui_input(0, 1, 0);   /* (Home: the name, then the gear) */
                                                                           shot(dir, "k4c-preset-page");
    ui_hold(); ui_block_button(2, "Amp");                                  shot(dir, "k5-amp-page");
    ui_input(-1, 0, 0);                                                    shot(dir, "k5b-amp-back");
    ui_input(2, 0, 0); ui_input(0, 1, 0); ui_input(-9, 0, 0);              shot(dir, "k5c-picker-back");
    ui_input(0, 1, 0); ui_input(0, 1, 0); ui_save_button(); ui_input(1, 0, 0); shot(dir, "k6-save-list");
    ui_input(0, 1, 0);                                                     shot(dir, "k7-name-page");
    ui_hold();                                                             shot(dir, "k8-name-options");
    ui_input(2, 0, 0); ui_input(0, 1, 0); ui_hold();                       shot(dir, "k9-home");
    pscene = 2; prefs(); ui_refresh();                                     shot(dir, "ka-menu-gear-scenes");
    ui_block_button(3, "Cab");                                             shot(dir, "kb-cab-page");
    ui_hold(); pscene = 0;
    pko = 0; prefs(); ui_set_menu(0);
    /* #79: the Performance Home: the knob hidden (turning loads presets), shown on the name, the gear, the scenes, the
     * chain strip; the strip opens the chain view (icons, copies numbered); HOME goes back */
    {
        static const struct ui_chain fixed = {0, 0, 0, 0, 0, -1, 0};
        pnames[3] = "Big Lead"; pnames[4] = "Ambient Swell"; pgen++;
        pperf = 1; pscene = 2; prefs(); ui_set_preset_page(pp_grp, 1); ui_set_settings(0, 0);
        ui_init(blocks, NBLOCKS); ui_set_presets(&ui_p); ui_set_chain(pos); ui_set_chain_mode(&fixed);
        gate_on = drive_on = amp_on = cab_on = eq_on = delay_on = rev_on = 1; mod_on = 0;
        p_load(3); ui_home_button(); ui_home_button(); ui_refresh();       shot(dir, "ph1-perf");
        ui_input(1, 0, 0); ui_refresh();                                   shot(dir, "ph2-perf-turned");
        ui_input(-1, 0, 0); ui_input(0, 1, 0);                             shot(dir, "ph3-perf-name");
        ui_input(-2, 0, 0);                                                shot(dir, "ph4-perf-gear");
        ui_input(1, 0, 0);                                                 shot(dir, "ph5-perf-scenes");
        ui_input(0, 1, 0);                                                 shot(dir, "ph5b-perf-scenes-pick");
        ui_input(0, 1, 0); ui_input(2, 0, 0);                              shot(dir, "ph6-perf-chain");
        ui_input(0, 1, 0);                                                 shot(dir, "ph7-chain-view");
        ui_input(0, 1, 0);                                                 shot(dir, "ph7b-page-from-chain-view");
        ui_home_button();                                                  shot(dir, "ph7c-home-chain-view");
        ui_home_button();                                                  shot(dir, "ph7d-home-perf");
        static const int8_t q12[] = {0, 1, 8, 9, 2, 3, 4, 10, 13, 6, 14, 7};
        free_chain(q12, 12); prefs(); ui_home_button(); ui_refresh();      shot(dir, "ph8-perf-free-12");
        ui_input(0, 1, 0); ui_input(9, 0, 0); ui_input(0, 1, 0);           shot(dir, "ph9-chain-view-12");
        static const int8_t q6[] = {0, 1, 2, 3, 6, 14};
        free_chain(q6, 6); prefs(); ui_home_button(); ui_input(0, 1, 0); ui_input(9, 0, 0); ui_input(0, 1, 0);
                                                                           shot(dir, "pha-chain-view-6");
        static const int8_t sq[] = {0, 1, 2, 3, 18, 6, 5, 14, 7}, sr[] = {0, 0, 0, 0, 0, 1, 1, 2, 0};
        split_chain(sq, sr, 9); ui_home_button(); ui_home_button(); ui_refresh(); shot(dir, "phb-perf-split");
        fsplit_on = 0; ui_refresh();                                       shot(dir, "phb2-perf-split-off");
        fsplit_on = 1;
        static const int8_t sq2[] = {18, 6, 14, 5, 2, 3}, sr2[] = {0, 1, 1, 1, 0, 0};
        split_chain(sq2, sr2, 6); ui_home_button(); ui_home_button(); ui_refresh(); shot(dir, "phc-perf-split-first");
        static const int8_t q16[] = {0, 1, 8, 9, 2, 3, 4, 10, 11, 13, 6, 14, 15, 7, 16, 5};
        free_chain(q16, 16); prefs(); ui_home_button(); ui_home_button();
        pko = UI_KO_ON | UI_KO_ICON | UI_KO_HOLD; prefs(); ui_set_menu(kmenu); ui_refresh(); shot(dir, "phd-tiny-16");
        ui_input(0, 1, 0); ui_input(-9, 0, 0);                             shot(dir, "phe-tiny-menu");
        ui_input(9, 0, 0); ui_input(0, 1, 0);                              shot(dir, "phf-tiny-chain-view");
        ui_input(-30, 0, 0);                                               shot(dir, "phg-tiny-back-selected");
        ui_input(0, 1, 0);                                                 shot(dir, "phg2-tiny-back-perf");
        ui_input(0, 1, 0); ui_input(9, 0, 0); ui_input(0, 1, 0); ui_input(-1, 0, 0); ui_hold(); shot(dir, "phg3-tiny-hold-back");
        pnm = 1; prefs(); ui_input(0, 1, 0); ui_input(9, 0, 0); ui_input(0, 1, 0); shot(dir, "phh-chain-view-names");
        ui_home_button(); pko = 0; pperf = 0; pnm = 0; prefs(); ui_set_menu(0); ui_refresh(); shot(dir, "phi-classic-home");
    }
    return 0;
}
