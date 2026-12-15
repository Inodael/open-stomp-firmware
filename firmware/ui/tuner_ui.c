/* The tuner screen (ui.h "the tuner screen"): full screen, in the theme's colours.
 *
 *    TUNER                              A4 440 Hz   DI
 *      |>          E  #                    <|           the note, 121 px; the arrows point the way to turn:
 *                     1                                 left lit = flat (tune up), right lit = sharp, both green = in tune
 *    [ |    |    |    |   |#|   |    |    |    | ]       cents -50..+50, the needle; the green zone is +-2 cents
 *    [////    ////    ////    ////    ////    //]       strobe: drifts right when sharp, left when flat, stands still
 *    -3.2 cents                           41.18 Hz      in tune (speed ~ cents: 0.2 cent still moves visibly)
 *    ( Output       Dry (DI) )  ( A4          440 Hz )      build 104: the two options (press: Output, knob: A4)
 *
 * Green within IN_TUNE cents, yellow within CLOSE, red beyond. A held reading (the note has stopped) is dimmed.
 * Each part is redrawn only when what it shows changes (the strobe while it moves). */
#include "ui.h"
#include "lcd.h"

#define GREEN   RGB565(70, 210, 110)
#define YELLOW  RGB565(255, 200, 40)
#define RED     RGB565(255, 70, 60)
#define IN_TUNE 2.0f
#define CLOSE   10.0f

#define HDR_H    20
#define NOTE_Y   20                      /* font_note's line top (its caps fill ~94 px of the 121 px line) */
#define NOTE_X0  64                      /* the note's area between the arrows */
#define NOTE_X1  256
#define ARR_Y    40
#define ARR_W    36
#define ARR_H    46
#define MET_Y    146                     /* the meter: a panel with the cents scale and the needle */
#define MET_H    36                      /* (build 104: 42; the strobe 16, the readout at 214: room for the chips) */
#define SC_X0    24                      /* -50 cents */
#define SC_X1    296                     /* +50 cents */
#define STR_X    8                       /* the strobe band */
#define STR_W    (LCD_W - 16)
#define STR_Y    186
#define STR_H    12
#define STR_P    32.0f                   /* its pattern's period (px) */
#define STR_V    8.0f                    /* px / s per cent */
#define RD_Y     199                     /* the readout line (font_body, 21 px) */
#define CH_Y     221                     /* build 104: the option chips */
#define CH_H     18

static uint32_t h_head, h_note, h_met, h_str, h_read, h_chip;
static int fresh = 1;
static float phase;
static uint32_t last_ms;

static float absf(float f) { return f < 0 ? -f : f; }
static char *put_fix(char *o, float v, int dec)        /* signed, dec decimals (0..2) */
{
    int p = dec == 2 ? 100 : dec == 1 ? 10 : 1, t = ui_iround(absf(v) * (float)p);
    o = ui_put_u(o, (uint32_t)(t / p));
    if (dec) { *o++ = '.'; if (dec == 2) *o++ = (char)('0' + t / 10 % 10); *o++ = (char)('0' + t % 10); }
    *o = 0;
    return o;
}

static uint16_t state_col(float c) { c = absf(c); return c <= IN_TUNE ? GREEN : c <= CLOSE ? YELLOW : RED; }

/* an isosceles triangle in the box (x, y, w, h) pointing right (dir 1) or left (-1), anti-aliased (4 x 4 samples) */
static void tri(int x, int y, int w, int h, int dir, uint16_t c, uint16_t bg)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int cv = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float u = ((float)i + 0.125f + 0.25f * (float)sx) / (float)w;   /* 0 at the base, 1 at the tip */
                    if (dir < 0) u = 1.0f - u;
                    float v = absf(((float)j + 0.125f + 0.25f * (float)sy) - 0.5f * (float)h) / (0.5f * (float)h);
                    cv += v <= 1.0f - u;
                }
            lcd_fill(x + i, y + j, 1, 1, cv ? ui_mix(bg, c, cv) : bg);
        }
}

static void draw_head(const struct ui_tuner *t)
{
    const struct ui_theme *T = ui_theme_now();
    lcd_fill(0, 0, LCD_W, HDR_H, T->panel);
    lcd_text_aa(10, 1, "TUNER", T->accent, T->panel, &font_small);
    char b[24], *o = ui_put(b, "A4 ");
    o = ui_put_u(o, (uint32_t)ui_iround(t->a4));
    ui_put(o, " Hz");
    const char *out = t->mute ? "MUTED" : "DI";
    int wo = lcd_text_width(out, &font_small), wb = lcd_text_width(b, &font_small);
    lcd_text_aa(LCD_W - 10 - wo, 1, out, t->mute ? RED : T->dim, T->panel, &font_small);
    lcd_text_aa(LCD_W - 10 - wo - 14 - wb, 1, b, T->text, T->panel, &font_small);
}

static void draw_note(const struct ui_tuner *t)
{
    const struct ui_theme *T = ui_theme_now();
    uint16_t bg = T->bg;
    lcd_fill(NOTE_X0, NOTE_Y, NOTE_X1 - NOTE_X0, MET_Y - 2 - NOTE_Y, bg);
    int lit = t->valid && t->live;
    float c = t->cents;
    uint16_t off = T->track, lc = off, rc = off;
    if (lit) {
        if (absf(c) <= IN_TUNE) lc = rc = GREEN;
        else if (c < 0) lc = state_col(c);                 /* flat: the left arrow, pointing up the scale */
        else rc = state_col(c);
    }
    tri(14, ARR_Y, ARR_W, ARR_H, 1, lc, bg);
    tri(LCD_W - 14 - ARR_W, ARR_Y, ARR_W, ARR_H, -1, rc, bg);
    if (!t->valid) {
        const char *d = "-";
        lcd_text_aa((LCD_W - lcd_text_width(d, &font_note)) / 2, NOTE_Y, d, T->off, bg, &font_note);
        return;
    }
    static const char *const nm = "CCDDEFFGGAAB";
    static const uint8_t sharp[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    int k = ((t->note % 12) + 12) % 12, oct = t->note / 12 - 1;
    char l[2] = {nm[k], 0}, ob[4];
    ui_put_u(ob, (uint32_t)(oct < 0 ? 0 : oct));
    uint16_t col = !t->live ? T->dim : absf(c) <= IN_TUNE ? GREEN : T->text;
    int wl = lcd_text_width(l, &font_note), ws = sharp[k] ? lcd_text_width("#", &font_big) : 0;
    int wo = lcd_text_width(ob, &font_big), side = ws > wo ? ws : wo;
    int x = (LCD_W - (wl + 4 + side)) / 2 + (side ? 0 : 2);
    lcd_text_aa(x, NOTE_Y, l, col, bg, &font_note);
    if (sharp[k]) lcd_text_aa(x + wl + 4, NOTE_Y + 2, "#", col, bg, &font_big);
    lcd_text_aa(x + wl + 4, NOTE_Y + 94 - 32 + 4, ob, T->dim, bg, &font_big);   /* (its baseline on the note's) */
}

/* the needle at x (float, px), w px wide, anti-aliased across columns */
static void needle(float xc, int y, int h, float w, uint16_t c, uint16_t bg)
{
    float a = xc - 0.5f * w, b = xc + 0.5f * w;
    for (int x = (int)a - 1; x <= (int)b + 1; x++) {
        float l = (float)x > a ? (float)x : a, r = (float)(x + 1) < b ? (float)(x + 1) : b, cv = r - l;
        if (cv <= 0.0f) continue;
        lcd_fill(x, y, 1, h, ui_mix(bg, c, ui_iround(cv * 16.0f)));
    }
}
static float cents_x(float c) { return (float)SC_X0 + (c + 50.0f) * (float)(SC_X1 - SC_X0) / 100.0f; }

static void draw_meter(const struct ui_tuner *t)
{
    const struct ui_theme *T = ui_theme_now();
    uint16_t pn = T->panel;
    ui_rbox(6, MET_Y, LCD_W - 12, MET_H, 8, pn, T->bg);
    int z0 = ui_iround(cents_x(-IN_TUNE)), z1 = ui_iround(cents_x(IN_TUNE));
    lcd_fill(z0, MET_Y + 4, z1 - z0 + 1, MET_H - 8, ui_mix(pn, GREEN, 4));   /* the in-tune zone */
    for (int c = -50; c <= 50; c += 10) {
        int x = ui_iround(cents_x((float)c)), big = c == 0 || c == 50 || c == -50;
        lcd_fill(x - (c == 0), MET_Y + 4, 1 + (c == 0) * 2, big ? 12 : 7, c == 0 ? T->text : T->dim);
        lcd_fill(x, MET_Y + MET_H - (big ? 16 : 11), 1, big ? 12 : 7, c == 0 ? T->text : T->dim);
    }
    if (!t->valid) return;
    float c = t->cents < -50.0f ? -50.0f : t->cents > 50.0f ? 50.0f : t->cents;
    needle(cents_x(c), MET_Y + 3, MET_H - 6, 4.0f, t->live ? state_col(t->cents) : T->dim, pn);
}

static void draw_strobe(const struct ui_tuner *t)
{
    const struct ui_theme *T = ui_theme_now();
    int lit = t->valid && t->live;
    uint16_t dark = T->track, light = !lit ? T->off : absf(t->cents) <= IN_TUNE ? GREEN : T->dim;
    uint16_t row[STR_W];
    for (int i = 0; i < STR_W; i++) {
        /* how much of pixel [i, i+1) the light half [phase + kP, phase + kP + P/2) covers */
        float d = (float)i - phase;
        d -= STR_P * (float)(int)(d / STR_P);
        if (d < 0.0f) d += STR_P;
        float h = 0.5f * STR_P, b = d + 1.0f, in = (b < h ? b : h) - d;   /* (d: 0 .. STR_P) */
        float cv = in > 0.0f ? in : 0.0f;
        cv += b > STR_P ? (b - STR_P < h ? b - STR_P : h) : 0.0f;   /* (wrapping into the next period) */
        row[i] = ui_mix(dark, light, ui_iround(cv * 16.0f));
    }
    lcd_window(STR_X, STR_Y, STR_W, STR_H);
    for (int j = 0; j < STR_H; j++)
        for (int i = 0; i < STR_W; i++) lcd_put(row[i]);
}

static void draw_read(const struct ui_tuner *t)
{
    const struct ui_theme *T = ui_theme_now();
    lcd_fill(0, RD_Y, LCD_W, CH_Y - RD_Y, T->bg);
    if (!t->valid) {
        const char *h = "Knob: reference   Press: mute   Footswitch: exit";
        lcd_text_aa((LCD_W - lcd_text_width(h, &font_small)) / 2, RD_Y + 3, h, T->dim, T->bg, &font_small);
        return;
    }
    char b[24], *o = b;
    float c = t->cents;
    *o++ = ui_iround(c * 10.0f) < 0 ? '-' : ui_iround(c * 10.0f) > 0 ? '+' : ' ';
    o = put_fix(o, c, 1);
    ui_put(o, " cents");
    lcd_text_aa(12, RD_Y, b, t->live ? state_col(c) : T->dim, T->bg, &font_body);
    o = put_fix(b, t->hz, t->hz < 100.0f ? 2 : 1);
    ui_put(o, " Hz");
    lcd_text_aa(LCD_W - 12 - lcd_text_width(b, &font_body), RD_Y, b, T->dim, T->bg, &font_body);
}

static void draw_chips(const struct ui_tuner *t)           /* build 104: Output, A4 */
{
    const struct ui_theme *T = ui_theme_now();
    char b[16];
    ui_put(ui_put_u(b, (uint32_t)ui_iround(t->a4)), " Hz");
    const char *lab[2] = {"Output", "A4"}, *val[2] = {t->mute ? "Muted" : "Dry (DI)", b};
    lcd_fill(0, CH_Y, LCD_W, LCD_H - CH_Y, T->bg);
    for (int i = 0; i < 2; i++) {
        int x = 6 + i * 157, w = 151;
        ui_rbox(x, CH_Y, w, CH_H, 6, T->panel, T->bg);
        lcd_text_aa(x + 8, CH_Y, lab[i], T->dim, T->panel, &font_small);
        lcd_text_aa(x + w - 8 - lcd_text_width(val[i], &font_small), CH_Y, val[i], i == 0 && t->mute ? RED : T->text, T->panel, &font_small);
    }
}

void ui_tuner_open(void) { fresh = 1; }

void ui_tuner_draw(const struct ui_tuner *t, uint32_t ms)
{
    const struct ui_theme *T = ui_theme_now();
    uint32_t th = ui_hash(ui_hash(ui_hash(ui_hash(ui_hash(ui_hash(2166136261u, T->bg), T->panel), T->accent), T->text), T->dim), T->track);
    static uint32_t th_drawn;
    if (th != th_drawn) { fresh = 1; th_drawn = th; }      /* another theme: everything again */
    if (fresh) {
        lcd_fill(0, 0, LCD_W, LCD_H, T->bg);
        h_head = h_note = h_met = h_str = h_read = h_chip = 0;
        last_ms = ms;
        fresh = 0;
    }
    /* the strobe: drifts at STR_V px/s per cent (sharp: right), still when nothing is sounding */
    float dt = (float)(ms - last_ms) * 0.001f;
    last_ms = ms;
    if (dt > 0.1f) dt = 0.1f;
    if (t->valid && t->live) {
        float v = t->cents * STR_V, lim = 300.0f;
        phase += (v > lim ? lim : v < -lim ? -lim : v) * dt;
        phase -= STR_P * (float)(int)(phase / STR_P);
    }
    int cls = !t->valid ? 0 : !t->live ? 1 : absf(t->cents) <= IN_TUNE ? 2 : absf(t->cents) <= CLOSE ? 3 : 4;
    int side = t->valid && t->live && absf(t->cents) > IN_TUNE ? (t->cents < 0 ? 1 : 2) : 0;
    uint32_t h = ui_hash(ui_hash(th, (uint32_t)ui_iround(t->a4)), t->mute);
    if (h != h_head) { draw_head(t); h_head = h; }
    if (h != h_chip) { draw_chips(t); h_chip = h; }
    h = ui_hash(ui_hash(ui_hash(ui_hash(th, (uint32_t)cls), (uint32_t)side), (uint32_t)(t->valid ? t->note : -1)), t->live);
    if (h != h_note) { draw_note(t); h_note = h; }
    h = ui_hash(ui_hash(th, (uint32_t)cls), (uint32_t)(t->valid ? ui_iround(cents_x(t->cents) * 16.0f) : -1));
    if (h != h_met) { draw_meter(t); h_met = h; }
    h = ui_hash(ui_hash(th, (uint32_t)cls), (uint32_t)ui_iround(phase * 16.0f));
    if (h != h_str) { draw_strobe(t); h_str = h; }
    h = ui_hash(ui_hash(ui_hash(th, (uint32_t)cls), (uint32_t)(t->valid ? ui_iround(t->cents * 10.0f) : 99999)),
           (uint32_t)(t->valid ? ui_iround(t->hz * 100.0f) : 0));
    if (h != h_read) { draw_read(t); h_read = h; }
}
