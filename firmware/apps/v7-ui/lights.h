/* v57: the footswitch lights' colours (Settings > Footswitch lights). Included by main.c after fs_lit.
 *
 * Each footswitch light is a two-colour LED (analysis/footswitches.md "Light colours"): channel A blue (left GPIO2_7,
 * right GPIO2_9), channel B yellow (GPIO2_4, GPIO2_11: the only one used before v57), both white; all active-high.
 * The audio interrupt (every 0.67 ms) switches each channel on for d of every 8 ticks (5.3 ms, 187 Hz: no flicker
 * seen), which mixes in-between shades and dims them. The main loop sets d from the settings:
 *   a colour per footswitch mode (Presets yellow, Scenes blue, Stomp white, Looper light blue; Colours: "Yellow (as
 *   before)" = v56 and earlier), the brightness, unlit lights off or dim, the looper's lights by its state (v57c: the
 *   default; what each footswitch does, dim: what a press will do), the
 *   tuner's in colour. USB "fslight" shows the pins' setup; "fslight <l> <r>" (0..3: off, blue, yellow, white) and
 *   "fslight pwm <lA> <lB> <rA> <rB>" (0..8) light them for 20 s. */

static const uint8_t fs_pal[FS_COLOURS][2] = {             /* (blue, yellow) in 8ths, as lab_fs_col */
    {0, 8}, {8, 0}, {8, 8}, {8, 2}, {2, 8}};
#define FSC_YELLOW 0
#define FSC_BLUE   1
#define FSC_WHITE  2
struct lstate {
    uint8_t duty[4];                                       /* left blue, left yellow, right blue, right yellow (0..8) */
    uint8_t ph, a_left, a_right;                           /* the PWM phase; channel A's pins are GPIO outputs */
    uint8_t test[4];                                       /* USB "fslight": its duties, until test_until */
    uint32_t test_until;
};
static struct lstate lst SDRAM_BTN;                        /* (not zeroed: lights_init) */
#define IOMUX_B0(n) REG32(0x401F813Cu + 4u * (n))          /* SW_MUX_CTL_PAD_GPIO_B0_<n> (GPIO2_<n>: ALT5) */
static int pin_out2(uint32_t bit) { return (REG32(GPIO2_BASE + 4u) >> bit & 1u) && (IOMUX_B0(bit) & 7u) == 5u; }
static void lights_init(void)                              /* (at start: the boot program set the pins up, as stock) */
{
    for (int i = 0; i < 4; i++) lst.duty[i] = lst.test[i] = 0;
    lst.ph = 0; lst.test_until = 0;
    lst.a_left = (uint8_t)pin_out2(7);                     /* (driven only if they are GPIO outputs) */
    lst.a_right = (uint8_t)pin_out2(9);
    lights_ready = 1;
}
static void lights_tick(void)                              /* the audio interrupt: one PWM step */
{
    unsigned ph = lst.ph = (uint8_t)((lst.ph + 1u) & 7u);
    if (lst.a_left) led(GPIO2_BASE, 7, ph < lst.duty[0]);
    led(LED_LEFT_PORT, LED_LEFT_BIT, ph < lst.duty[1]);
    if (lst.a_right) led(GPIO2_BASE, 9, ph < lst.duty[2]);
    led(LED_RIGHT_PORT, LED_RIGHT_BIT, ph < lst.duty[3]);
}

/* a side's light at level lv (0 off, 1 dim, 2 lit) in colour c: its two duties by the brightness */
static void light_lv(int side, int lv, int c)
{
    static const uint8_t bright[3] = {8, 4, 2};            /* Full, Half, Low (of 8) */
    int sc = bright[sidx(&s_fs_bright) % 3];
    if (lv < 2) sc = lv ? (sc >= 4 ? sc / 4 : 1) : 0;
    if (s_fs_lights < 0.5f && !tun_on) sc = 0;
    if (c < 0 || c >= FS_COLOURS) c = FSC_YELLOW;
    for (int k = 0; k < 2; k++) {
        int d = fs_pal[c][k] * sc;
        lst.duty[2 * side + k] = (uint8_t)(d ? (d + 7) / 8 : 0);
    }
}
static void light_set(int side, int lit, int c) { light_lv(side, lit ? 2 : s_fs_dim > 0.5f, c); }   /* unlit: off or dim */
/* v57c: Looper lights By state: each footswitch lit in the colour of what it is doing, dim in the colour of what a
 * press will do (record blue, play yellow, overdub white). Left (rec / play / dub): empty dim blue, recording blue
 * flashing (dim between), playing dim white, overdubbing white, stopped dim yellow. Right (stop / play): playing or
 * overdubbing yellow, stopped dim yellow, empty off. */
__attribute__((noipa)) static void looper_lights(uint32_t ms)   /* (tests call it) */
{
    int st = LP.state, flash = (int)(ms / 125u & 1u);
    switch (st) {
    case LOOP_REC: case LOOP_ARM: light_lv(0, flash ? 2 : 1, FSC_BLUE); light_lv(1, 0, FSC_YELLOW); break;   /* (build 140) */
    case LOOP_PLAY: light_lv(0, 1, FSC_WHITE); light_lv(1, 2, FSC_YELLOW); break;
    case LOOP_DUB: light_lv(0, 2, FSC_WHITE); light_lv(1, 2, FSC_YELLOW); break;
    case LOOP_STOP: light_lv(0, 1, FSC_YELLOW); light_lv(1, 1, FSC_YELLOW); break;
    default: light_lv(0, 1, FSC_BLUE); light_lv(1, 0, FSC_YELLOW); break;   /* empty */
    }
}
static int by_state(void) { return (sidx(&s_fs_mode) & 3) == 3 && s_fs_loopc > 0.5f; }   /* Looper mode, lights By state */
static int fs_colour(int side)                             /* the colour of a side's light now */
{
    if (s_fs_colmode > 0.5f) return FSC_YELLOW;            /* Colours: Yellow (as before) */
    if (by_state()) {                                      /* Looper lights: By state: rec blue, play yellow, dub white */
        if (LP.state == LOOP_DUB) return FSC_WHITE;
        return side ? FSC_YELLOW : LP.state == LOOP_REC || LP.state == LOOP_ARM ? FSC_BLUE : sidx(&s_fsc[3]);
    }
    return sidx(&s_fsc[sidx(&s_fs_mode) & 3]);
}
/* every main-loop pass: the duties for the interrupt */
__attribute__((noipa)) static void lights_update(uint32_t ms, uint32_t blink_l, uint32_t blink_r)   /* (tests) */
{
    if (lst.test_until) {                                  /* USB "fslight" */
        if ((int32_t)(lst.test_until - ms) > 0) { for (int i = 0; i < 4; i++) lst.duty[i] = lst.test[i]; return; }
        lst.test_until = 0;
    }
    if (tun_on) {                                          /* flat: left lit; sharp: right; in tune: both */
        int v = tun_rd.valid && tun_rd.live, in = v && tun_rd.cents >= -2.0f && tun_rd.cents <= 2.0f;
        int col = s_fs_tunc > 0.5f && s_fs_colmode < 0.5f;  /* Tuner lights: Colours (flat blue, sharp yellow, in tune white) */
        light_set(0, v && (in || tun_rd.cents < 0.0f), !col ? FSC_YELLOW : in ? FSC_WHITE : FSC_BLUE);
        light_set(1, v && (in || tun_rd.cents > 0.0f), !col ? FSC_YELLOW : in ? FSC_WHITE : FSC_YELLOW);
        return;
    }
    if (by_state() && s_fs_colmode < 0.5f) { looper_lights(ms); return; }
    light_set(0, fs_lit(0, ms - blink_l <= 150), fs_colour(0));
    light_set(1, fs_lit(1, ms - blink_r <= 150), fs_colour(1));
}

/* USB: fslight | fslight <l> <r> (0..3) | fslight pwm <lA> <lB> <rA> <rB> (0..8) | fslight off */
static char *fsl_usb(char *o, const char *a)
{
    const char *x = a;
    float v[4];
    if (!*a) {
        static const uint8_t pin[4] = {4, 7, 9, 11};
        o = put(o, "fslight");
        for (int i = 0; i < 4; i++) {
            o = put(o, " gpio2_"); o = fmt_u(o, pin[i]); o = put(o, "=mux");
            o = fmt_u(o, IOMUX_B0(pin[i]) & 7u); o = put(o, REG32(GPIO2_BASE + 4u) >> pin[i] & 1u ? ",out" : ",in");
        }
        o = put(o, " duty="); for (int i = 0; i < 4; i++) { if (i) *o++ = ','; o = fmt_u(o, lst.duty[i]); }
        return o;
    }
    if (word(a, "off")) { lst.test_until = 0; return put(o, "ok fslight off"); }
    int pwm = 0, n = 2;
    if ((x = word(a, "pwm"))) { pwm = 1; n = 4; a = *x ? x + 1 : x; }
    for (int i = 0; i < n; i++) {
        if (!*a || !parse_float(a, &v[i]) || v[i] < 0 || v[i] > (pwm ? 8 : 3))
            return put(o, "? fslight | fslight <left 0..3> <right 0..3> (off, blue, yellow, white) | fslight pwm <lA> <lB> "
                          "<rA> <rB> (0..8) | fslight off");
        while (*a && *a != ' ') a++;
        if (*a) a++;
    }
    for (int i = 0; i < 4; i++)
        lst.test[i] = (uint8_t)(pwm ? (int)v[i] : ((int)v[i / 2] >> (i & 1) & 1) * 8);
    lst.test_until = (main_ms + 20000u) | 1u;
    return put(o, "ok fslight 20 s");
}

/* the mode tag's box on Home (ui_prefs.fs_tag_bg): the lights' colour (Looper by state: the state's); 0: plain */
__attribute__((noipa)) static uint16_t fs_tag_rgb(void)   /* (tests call it) */
{
    static const uint16_t rgb[FS_COLOURS] = {RGB565(255, 200, 40), RGB565(80, 140, 255), RGB565(235, 235, 235),
                                             RGB565(150, 200, 255), RGB565(255, 225, 150)};
    if (s_fs_colmode > 0.5f || s_fs_lights < 0.5f) return 0;
    int c = sidx(&s_fsc[sidx(&s_fs_mode) & 3]);
    if (by_state())
        c = LP.state == LOOP_DUB ? FSC_WHITE : LP.state == LOOP_PLAY || LP.state == LOOP_STOP ? FSC_YELLOW : FSC_BLUE;
    return rgb[c >= 0 && c < FS_COLOURS ? c : 0];
}
