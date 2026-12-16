/* Crash and hang records: saved to flash, shown on the screen, read back over USB. Included by main.c. */

/* ---- crash and hang records ----------------------------------------------------------------------
 * A fault (startup.c's fault handler calls app_fault_report) or a hang (the main loop shows no sign of life for
 * 2 s while the SAI interrupt keeps running) is saved to one flash sector and drawn on the screen. The screen may
 * not work at that moment (a fault on the LCD bus), so the next boot shows the saved record before USB starts and
 * waits for the edit knob. */
#define CRASH_OFF   0x00F5A000u            /* a free 4 KB sector of the writable tail (presets.h, slots.h) */
#define CRASH_MAGIC 0x3243534Fu            /* "OSC2" */
#define APP_FLASH   0x00040000u            /* the app in flash (custom-only: where the boot program copies from) */
extern const uint32_t __image_end[];       /* app.ld: the end of the loaded image in ITCM (= its length) */
struct crash_rec {
    uint32_t magic, kind, exc, frame[8];   /* kind 0 fault, 1 hang; frame: r0 r1 r2 r3 r12 lr pc xpsr */
    uint32_t cfsr, hfsr, mmfar, bfar, icsr, shcsr, iabr[5], ms, ua_rec, ua_play, ua_fifo;
    uint32_t build, code_bad, code_first, code_last, code_got, code_want;   /* the code in ITCM vs flash */
    uint32_t dsp10;                        /* the DSP load in tenths of % (issue #34: a hang at a high load can be the
                                              main loop starved, not stuck): a crash, the main loop's last figure; a hang,
                                              the DSP's share of the last 0.5 s (issue #49) */
};

static void crash_fill(struct crash_rec *r, uint32_t kind, const uint32_t *frame, uint32_t exc)
{
    r->magic = CRASH_MAGIC; r->kind = kind; r->exc = exc;
    for (int i = 0; i < 8; i++) r->frame[i] = frame[i];
    r->cfsr = REG32(0xE000ED28u); r->hfsr = REG32(0xE000ED2Cu); r->mmfar = REG32(0xE000ED34u);
    r->bfar = REG32(0xE000ED38u); r->icsr = REG32(0xE000ED04u); r->shcsr = REG32(0xE000ED24u);
    for (int i = 0; i < 5; i++) r->iabr[i] = REG32(0xE000E300u + 4u * (uint32_t)i);   /* active interrupts */
    r->ms = main_ms;
    r->dsp10 = ovl_load10;
    struct usb_audio_stats ua;
    usb_audio_get_stats(&ua);
    r->ua_rec = ua.rec; r->ua_play = ua.play; r->ua_fifo = ua.play_fifo;
    /* Was the running code changed? Compare ITCM with the app's copy in flash, word by word: how many differ,
     * the first and last, and what the first holds vs what it should. (code_bad = ~0: flash not readable.) */
    r->build = FW_BUILD;
    r->code_bad = 0; r->code_first = r->code_last = r->code_got = r->code_want = 0;
    uint32_t len = (uint32_t)__image_end & ~3u, chunk[32];
    for (uint32_t a = 0; a < len; a += sizeof chunk) {
        uint32_t n = len - a < sizeof chunk ? len - a : sizeof chunk;
        if (!flash_ok || flash_busy || flash_read(APP_FLASH + a, chunk, n)) { r->code_bad = ~0u; break; }   /* (v69: not
                                                              while the interrupted code is using the flash) */
        for (uint32_t k = 0; k < n / 4; k++) {
            uint32_t got = *(const volatile uint32_t *)(a + 4 * k);
            if (got == chunk[k]) continue;
            if (!r->code_bad++) { r->code_first = a + 4 * k; r->code_got = got; r->code_want = chunk[k]; }
            r->code_last = a + 4 * k;
        }
    }
}

static void crash_draw(const struct crash_rec *r, const char *l1, const char *l2)
{
    static const char *const nm[] = {"PC   ", "LR   ", "xPSR ", "CFSR ", "HFSR ", "BFAR ", "MMFAR", "ICSR "};
    uint32_t v[8] = {r->frame[6], r->frame[5], r->frame[7], r->cfsr, r->hfsr, r->bfar, r->mmfar, r->icsr};
    uint16_t red = RGB565(255, 80, 60), wh = RGB565(236, 236, 236), bg = RGB565(12, 14, 18);
    int changed = r->code_bad && r->code_bad != ~0u;       /* the code in ITCM differs from the flash's (~0: not checked) */
    lcd_fill(0, 0, LCD_W, LCD_H, bg);
    char b[48], *o = put(b, r->kind ? "HANG  in exception " : "CRASH  exception ");
    o = fmt_u(o, r->exc);
    if (r->exc >= 16) { o = put(o, " = IRQ "); fmt_u(o, r->exc - 16); }
    lcd_text(4, 2, b, red, bg, 1);
    for (int i = 0; i < 8; i++) {
        o = put(b, nm[i]); o = put(o, " "); fmt_hex(o, v[i]);
        lcd_text(4 + (i & 1) * 160, 22 + 18 * (i >> 1), b, wh, bg, 1);
    }
    o = put(b, "active IRQs:");
    for (int i = 0; i < 160 && o < b + 40; i++)
        if (r->iabr[i >> 5] >> (i & 31) & 1) { *o++ = ' '; o = fmt_u(o, (uint32_t)i); }
    *o = 0;
    lcd_text(4, 22 + 18 * 4, b, wh, bg, 1);
    o = put(b, "t "); o = fmt_u(o, r->ms); o = put(o, " ms  usb rec "); o = fmt_u(o, r->ua_rec);
    o = put(o, " play "); o = fmt_u(o, r->ua_play); o = put(o, " fifo "); fmt_u(o, r->ua_fifo);
    lcd_text(4, 22 + 18 * 5, b, wh, bg, 1);
    o = put(b, "build "); o = fmt_u(o, r->build); o = put(o, "  code ");
    if (changed) { o = put(o, "CHANGED: "); o = fmt_u(o, r->code_bad); put(o, " words"); }
    else {                                                 /* (room for the DSP load: issue #34) */
        o = put(o, r->code_bad ? "not checked" : "intact");
        if (r->dsp10 <= 1000u) { o = put(o, "  dsp "); o = fmt_u(o, (r->dsp10 + 5u) / 10u); put(o, "%"); }   /* (an
                                                              older record: none) */
    }
    lcd_text(4, 22 + 18 * 6, b, changed ? red : wh, bg, 1);
    if (changed) {
        o = fmt_hex(b, r->code_first); o = put(o, ".."); fmt_hex(o, r->code_last);
        lcd_text(4, 22 + 18 * 7, b, wh, bg, 1);
        o = put(b, "is "); o = fmt_hex(o, r->code_got); o = put(o, " was "); fmt_hex(o, r->code_want);
        lcd_text(4, 22 + 18 * 8, b, wh, bg, 1);
    }
    lcd_text(4, LCD_H - 56, "Please photograph this screen.", red, bg, 1);
    lcd_text(4, LCD_H - 38, l1, wh, bg, 1);
    lcd_text(4, LCD_H - 20, l2, wh, bg, 1);
    lcd_flush_sync();
}

static struct crash_rec crash_last;                        /* build 104: the one shown at start (Developer > Crash Log);
                                                              build 105: or a hang saved since (the pedal went on) */
static void crash_save(const struct crash_rec *r)
{
    crash_last = *r;
    if (!flash_ok || flash_busy || flash_erase_4k(CRASH_OFF)) return;   /* (v69: never in the middle of another flash
                                                                         command: shown, not saved) */
    flash_program(CRASH_OFF, r, sizeof *r);
}

void app_fault_report(const uint32_t *frame, uint32_t exc)
{
    static struct crash_rec r;
    crash_fill(&r, 0, frame, exc);
    crash_save(&r);
    crash_draw(&r, "Saved; shown again at the next start.", "Power off to restart.");
}

/* SAI1 interrupt (6 kHz): frame = what it interrupted. 2 s without a main-loop pass = a hang: saved once. v75: also
 * the effect modules' time limit (modfx_tick: a module running too long is ended).
 * Issue #49: every 0.5 s without a pass, the DSP's share of that time: above 90 % the main loop is starved, not stuck
 * (a chain at 98-100 % keeps up, so the audio interrupt never counts an overload), and audio_shed() gives it a rest,
 * so the main loop's overload protection can switch the heaviest block off. A hang's record keeps that share. */
#define HANG_TICKS   12000u                                /* 2 s */
#define STARVE_TICKS  3000u                                /* 0.5 s */
static void hang_watch(const uint32_t *frame, uint32_t exc_return)
{
    static uint32_t last, lastb, lastf, n, fired, busy0, t0, dsp10;
    modfx_tick((uint32_t *)frame, exc_return);
    if (main_beat != last || ble_beat != lastb || flash_beat != lastf) {   /* (v51b: text draining to Bluetooth isn't
                                                              a hang; v69: nor long flash work, e.g. flashcrc of 1 MB) */
        last = main_beat; lastb = ble_beat; lastf = flash_beat; n = 0;
        busy0 = audio_busy_cycles(); t0 = DWT_CYCCNT;
        return;
    }
    if (++n % STARVE_TICKS == 0) {                         /* (the DSP's share: its cycles / all cycles, in tenths of %) */
        uint32_t b = audio_busy_cycles(), t = DWT_CYCCNT;
        dsp10 = (b - busy0) / ((t - t0) / 1000u | 1u);    /* (0.5 s = 3e8 cycles: no overflow) */
        busy0 = b; t0 = t;
        if (dsp10 > 900u && n < HANG_TICKS) audio_shed();
    }
    if (n < HANG_TICKS || fired) return;
    fired = 1;
    static struct crash_rec r;
    crash_fill(&r, 1, frame, (frame[7] & 0x1FFu));        /* the interrupted context's exception number */
    r.dsp10 = dsp10;                                       /* (the last 0.5 s, measured here: the main loop's own figure
                                                              is from before it starved) */
    crash_save(&r);
    crash_draw(&r, "Saved; shown again at the next start.", "Power off to restart.");
}

/* At start: a saved record is shown until the edit knob is pressed, then erased. (Build 93: the knob's own pin,
 * bt_pin, which tiny_setup sets: build 92 read the Lite's pin, which floats low on the Tiny Stomp, so the screen there
 * never went away, and USB, started after it, never came up. noipa: tests.) */

__attribute__((noipa)) static void crash_show_saved(void)
{
    if (!flash_ok || flash_read(CRASH_OFF, &crash_last, sizeof crash_last) || crash_last.magic != CRASH_MAGIC) { crash_last.magic = 0; return; }
    crash_draw(&crash_last, "(saved from the last run)", "Press the edit knob to continue.");
    uint32_t port = bt_pin[BT_EDIT].port, bit = bt_pin[BT_EDIT].bit;
    while (!pin_low(port, bit)) { }                                     /* (released at start: wait for a press) */
    delay_ms(30);
    while (pin_low(port, bit)) { }
    flash_erase_4k(CRASH_OFF);
}


/* DSP overload (audio.c falls more than AUDIO_OVL_BLOCKS behind, then rests 50 ms): switch off the heaviest block
 * that is on (the NAM amp costs about half the budget; off blocks cost nothing once faded), and say so. One per
 * second at most, so the load can drop first. */
static uint32_t ovl_seen, ovl_ms, ovl_run_ms;            /* (build 101: ovl_run_ms, the first of a run of overloads) */
/* Issue #49: Settings > Audio > Overload protection 1, Lighten first (the default): before a block goes off, the Amp
 * goes to Light, the Fitted Filter engine (only when its model has Light data: 14 % instead of 48 %), then a Cab
 * longer than 21 ms is cut to 21 ms (its IR's cost follows its length). The sound stays close instead of the amp disappearing. Returns 1 if it
 * lightened something. */
static int overload_lighten(void)
{
    if (inst_in(AMP2_I) && x_on[DSP_AMP2] > 0.5f && xk[DSP_AMP2][2] < 0.5f && light_loaded_at(1)) {   /* build 139: the
                                                              second Amp first (the dearer), as copies go off first */
        xk[DSP_AMP2][2] = 1.0f;
        amp_sync();
        dsp_amp_light_jump_at(1);
        ui_message("DSP overload: Amp 2 to Fitted Filter", "");
        return 1;
    }
    if (inst_in(2) && amp_on > 0.5f && amp_mode < 0.5f && light_loaded()) {
        amp_mode = 1.0f;
        amp_sync();                                        /* (amp_light for the DSP's next block, then: */
        dsp_amp_light_jump();                              /*  no 20 ms of both engines, which overloaded again) */
        ui_message("DSP overload: Amp to Fitted Filter", "");
        return 1;
    }
    int cl = (int)(cab_len + 0.5f);                        /* (0 Full, 1 43 ms, 2 21 ms ...: the setting, which
                                                              ir_used follows only at the next main-loop pass) */
    if (inst_in(3) && cab_on > 0.5f && cl < 2 && ir_used() > cab_len_n[2]) {
        cab_len = 2.0f;                                    /* (21 ms) */
        ui_message("DSP overload: Cab length 21 ms", "");
        return 1;
    }
    cl = (int)(xk[DSP_CAB2][3] + 0.5f);                    /* build 139: the second Cab */
    if (inst_in(CAB2_I) && x_on[DSP_CAB2] > 0.5f && cl < 2 && ir_used_at(1) > cab_len_n[2]) {
        xk[DSP_CAB2][3] = 2.0f;
        ui_message("DSP overload: Cab 2 length 21 ms", "");
        return 1;
    }
    return 0;
}

/* The heaviest block that is on goes off. Overload protection: 0 Off (only the message), 1 Lighten first, 2 Switch
 * blocks off (as before issue #49). */
__attribute__((noipa)) static void overload_relief(void)     /* noipa: tests call it */
{
    static const uint8_t heaviest[] = {2, 3, 7, 5, 6, 1, 4, 0};   /* Amp, Cab, Reverb, Mod, Delay, OD/FX, EQ, Gate */
    int mode = (int)(s_ovl + 0.5f);
    if (mode == 0) { ui_message("DSP overload", ""); return; }
    if (mode == 1 && overload_lighten()) return;
    for (unsigned i = 0; i < sizeof heaviest; i++)
        for (int b = NINST - 1; b >= 0; b--) {             /* v58: a kind's copies first (the last one first) */
            if (DSP_KIND(b) != heaviest[i] || !inst_in(b) || *inst_on(b) < 0.5f) continue;
            *inst_on(b) = 0.0f;
            fsm_skip = 1;                                   /* (build 118: not a block to map, fsmap.h) */
            ui_message("DSP overload: switched off ", ublk[b].name);
            return;
        }
    ui_message("DSP overload", "");
}

/* Issue #49: Settings > Audio > DSP limit warning: a load above 92 % (a little more and the pedal drops out; fixed,
 * whatever the guard's limit) for 2 s (build 101: "DSP limit warning: after") is named once; again after it went below 85 % or after another preset loaded. Every 100 ms, after
 * ovl_load10. */
static void near_limit(uint32_t ms)
{
    static uint32_t high_ms, preset_seen;
    static uint8_t warned;
    if (preset_ms != preset_seen || ovl_load10 < 850u) { preset_seen = preset_ms; warned = 0; }
    if (ovl_load10 <= 920u) { high_ms = ms; return; }
    if (warned || s_ovl_warn < 0.5f || ms - high_ms < warn_t_tab[(unsigned)(s_warn_t + 0.5f) % 5u]) return;
    warned = 1;
    char b[8];
    put(fmt_u(b, (ovl_load10 + 5u) / 10u), " %");
    ui_message("DSP near its limit: ", b);
}

/* debounced button: 1 on a press edge (two equal samples 10 ms apart). Buttons start as "held",
 * so one held at power-on fires nothing until it has been released. */
