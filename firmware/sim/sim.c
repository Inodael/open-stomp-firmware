/* The pedal in a web browser: the firmware's own main(), UI and presets, built with Emscripten (sim/build.sh), on
 * stand-ins for the hardware. What the page sees and does goes through the pins, as on the pedal:
 *   - buttons, footswitches and the edit knob's switch pull their GPIO input low, the knob's encoder steps its two
 *     pins; the firmware's own debounce, holds and double presses read them in the "audio interrupt" (input_tick,
 *     run here at its real 1500 Hz from usb_task, the main loop's yield point);
 *   - the master knob and the expression pedal are ADC readings;
 *   - the lights are the GPIO outputs the firmware drives, counted every tick (their PWM sets the brightness);
 *   - the screen is the framebuffer lcd.c would send to the panel;
 *   - the flash is 16 MB of memory, filled by the page with a demo image (presets, model and IR slots).
 * No audio: the DSP code is linked (the presets load into it) but never runs. No USB and no Bluetooth: usb_read_line
 * takes the lines the page sends (the USB text commands), usb_write keeps the replies for it. */
#include <emscripten.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#include "lcd.h"
#include "flash.h"
#include "audio.h"
#include "adc.h"
#include "power.h"
#include "mem.h"
#include "ble.h"
#include "usb_board.h"
#include "usb_audio.h"
#include "font8x16.h"

#define KEEP EMSCRIPTEN_KEEPALIVE

/* ---- time: DWT_CYCCNT at 600 MHz, from the browser's clock ------------------------------------------------- */
static double t_start;
static uint32_t cycles(void) { return (uint32_t)(uint64_t)((emscripten_get_now() - t_start) * (double)CYCLES_PER_MS); }

/* ---- registers ----------------------------------------------------------------------------------------------
 * Any address the firmware reads or writes gets a word here (an open hash); a few have behaviour: the cycle counter,
 * the clock dividers core_hz() reads, and the GPIO ports (DR_SET / DR_CLEAR change DR, inputs read the pins). */
#define NREG 4096
static uint32_t reg_addr[NREG], reg_val[NREG];
static uint32_t pin_in[3] = {~0u, ~0u, ~0u};               /* input levels (high: released) */
static uint32_t pin_is_in[3];                              /* the pins the page drives */
static uint32_t *slot(uint32_t a)
{
    uint32_t h = (a >> 2) * 2654435761u % NREG;
    while (reg_addr[h] && reg_addr[h] != a) h = (h + 1) % NREG;
    if (!reg_addr[h]) reg_addr[h] = a;
    return &reg_val[h];
}
static const uint32_t gpio_base[3] = {GPIO1_BASE, GPIO2_BASE, GPIO3_BASE};
static void gpio_settle(void)                              /* DR_SET / DR_CLEAR written since: into DR */
{
    for (int p = 0; p < 3; p++) {
        uint32_t *dr = slot(gpio_base[p]), *set = slot(gpio_base[p] + 0x84), *clr = slot(gpio_base[p] + 0x88);
        *dr = (*dr | *set) & ~*clr;
        *set = *clr = 0;
    }
}
volatile uint32_t *sim_reg(uint32_t a)
{
    gpio_settle();
    if (a == 0xE0001004u) { uint32_t *r = slot(a); *r = cycles(); return r; }
    for (int p = 0; p < 3; p++)
        if (a == gpio_base[p]) {                           /* DR: the outputs as written, the inputs as the pins are */
            uint32_t *dr = slot(a);
            *dr = (*dr & ~pin_is_in[p]) | (pin_in[p] & pin_is_in[p]);
            return dr;
        }
    return slot(a);
}

/* ---- flash: 16 MB, NOR-like (erase to FF, programming only clears bits) ------------------------------------------ */
static uint8_t *flash;
volatile uint32_t flash_beat, flash_busy;
const volatile char *sim_xip(uint32_t a) { return (const volatile char *)(flash + ((a - 0x60000000u) & (FLASH_SIZE - 1))); }
int flash_writable(uint32_t off, uint32_t len)
{
    return (off >= FLASH_WRITABLE_LO && off < FLASH_WRITABLE_HI && len <= FLASH_WRITABLE_HI - off) ||
           (off >= 0x00200000u && off < 0x00690000u && len <= 0x00690000u - off);
}
int flash_init(void) { return 0; }
int flash_jedec_id(uint32_t *id) { *id = 0xEF4018u; return 0; }
int flash_status(uint8_t sr[2]) { sr[0] = sr[1] = 0; return 0; }
int flash_read(uint32_t off, void *buf, uint32_t len)
{
    if (off >= FLASH_SIZE || len > FLASH_SIZE - off) return -1;
    memcpy(buf, flash + off, len);
    return 0;
}
static uint32_t refused;
int flash_erase_4k(uint32_t off)
{
    if ((off & 0xFFF) || !flash_writable(off, 0x1000)) { refused++; return -1; }
    memset(flash + off, 0xFF, 0x1000);
    flash_beat++;
    return 0;
}
int flash_program(uint32_t off, const void *data, uint32_t len)
{
    if (!flash_writable(off, len)) { refused++; return -1; }
    const uint8_t *d = data;
    for (uint32_t i = 0; i < len; i++) flash[off + i] &= d[i];
    flash_beat++;
    return 0;
}
uint32_t flash_refused(void) { return refused; }
uint32_t flash_xip_base, flash_xip_len;                     /* (flash.c's: no memory-mapped flash here) */
void dcache_inval(const volatile void *p, uint32_t bytes) { (void)p; (void)bytes; }   /* (no cache) */
void icache_on(void) {}
int flash_same(uint32_t off, const void *data, uint32_t len)
{
    return off < FLASH_SIZE && len <= FLASH_SIZE - off && !memcmp(flash + off, data, len);
}

/* ---- the screen: lcd.c's framebuffer mode, without the panel ------------------------------------------------- */
static uint16_t fb[LCD_W * LCD_H];
static int wx, wy, ww, wh, wcol, wrow;
struct lcd_stats lcd_st;
static void px(int x, int y, uint16_t c) { if (x >= 0 && x < LCD_W && y >= 0 && y < LCD_H) fb[y * LCD_W + x] = c; }
void lcd_init(void) {}
void lcd_fill(int x, int y, int w, int h, uint16_t color)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > LCD_W) w = LCD_W - x;
    if (y + h > LCD_H) h = LCD_H - y;
    for (int r = 0; r < h; r++)
        for (int i = 0; i < w; i++) fb[(y + r) * LCD_W + x + i] = color;
}
void lcd_char(int x, int y, char c, uint16_t fg, uint16_t bg, int scale)
{
    if (x < 0 || y < 0 || x + 8 * scale > LCD_W || y + 16 * scale > LCD_H) return;
    if (c < 0x20 || c > 0x7E) c = '?';
    const uint8_t *g = font8x16[c - 0x20];
    for (int row = 0; row < 16 * scale; row++)
        for (int col = 0; col < 8 * scale; col++) px(x + col, y + row, (g[row / scale] >> (7 - col / scale)) & 1 ? fg : bg);
}
void lcd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale)
{
    for (; *s; s++, x += 8 * scale) lcd_char(x, y, *s, fg, bg, scale);
}
void lcd_window(int x, int y, int w, int h) { wx = x; wy = y; ww = w; wh = h; wcol = wrow = 0; }
void lcd_put(uint16_t c)
{
    if (wrow < wh) px(wx + wcol, wy + wrow, c);
    if (++wcol == ww) { wcol = 0; wrow++; }
}
int lcd_framebuffer_on(void) { return 1; }
void lcd_flush(void) {}
void lcd_flush_sync(void) {}
int lcd_idle(void) { return 1; }
const volatile uint16_t *lcd_fb(void) { return fb; }
uint32_t lcd_band_sum(int band)
{
    if (band < 0 || band >= LCD_H / LCD_BAND) return 0;
    const uint32_t *w = (const uint32_t *)(fb + band * LCD_BAND * LCD_W);
    uint32_t h = 2166136261u;
    for (int i = 0; i < LCD_BAND * LCD_W / 2; i++) h = (h ^ w[i]) * 16777619u;
    return h;
}
void lcd_set_whole(int on) { (void)on; }
void lcd_set_dma(int on) { (void)on; }
void lcd_set_diff(int on) { (void)on; }
int res_ok(void) { return 1; }                             /* (the fonts are compiled in: lcd_text.c off ARM) */

/* ---- ADC: the master knob, the expression pedal ---------------------------------------------------------------- */
static int adc[16] = {[1] = 3100, [3] = 3400, [12] = 3100};   /* master at 3/4; the pedal toe down */
int adc_init(int set_pins) { (void)set_pins; return 0; }
int adc_read(unsigned ch) { return ch < 16 ? adc[ch] : -1; }

/* ---- audio: none; its interrupt's input tick, at the real rate ------------------------------------------------- */
static void (*tick_fn)(void);
int audio_init(void) { return 0; }
void audio_start_block(int block) { (void)block; }
void audio_set_processor(audio_proc_fn fn) { (void)fn; }
void audio_set_processor2(audio_proc2_fn fn) { (void)fn; }
void audio_aux(const float **l, const float **r) { *l = *r = 0; }
void audio_set_tick(void (*fn)(void)) { tick_fn = fn; }
void audio_set_watch(void (*fn)(const uint32_t *frame, uint32_t exc_return)) { (void)fn; }

/* ---- the effect modules (v75): none here; the engines are compiled in (dsp/fx_host_builtin.cpp) ------------------ */
#include "fxmods.h"
#include "modfx.h"
#include "fx_host.h"
volatile uint32_t fxmods_fails;
volatile float fxmods_bpm = 120.0f;
volatile int fxmods_fail_slot;
int fxmods_init(void) { return 1; }                        /* (no sandbox: the app never polls) */
int fxmods_poll(void) { return 0; }
void fxmods_slot(int slot, struct fxmods_info *o)
{
    memset(o, 0, sizeof *o);
    o->state = fxh_state(slot); o->type = fxh_type(slot); o->name = "";
}
const char *fxmods_why(int why) { (void)why; return ""; }
uint32_t fxmods_code_free(void) { return 0; }
uint32_t fxmods_code_size(void) { return 0; }
void fxmods_reload(void) {}
uint32_t fxmods_ram_room(int kind) { (void)kind; return 0; }
/* v77: no module store here: the registry is empty (the Type rows list the factory types: apps/v7-ui/fxtypes.h) */
#include "fxstore.h"
int fxreg_build(void) { return 0; }
int fxreg_count(void) { return 0; }
const struct fxreg *fxreg_at(int i) { (void)i; return 0; }
uint32_t fxreg_gen(void) { return 1; }
const struct fxreg *fxreg_play(int kind, int32_t val, const uint8_t **file, uint32_t *flash_off)
{ (void)kind; (void)val; *file = 0; *flash_off = 0; return 0; }
const struct fxreg *fxreg_find(int kind, int32_t val) { (void)kind; (void)val; return 0; }
const char *fxreg_knob_label(const struct fxreg *r, int knob, int i) { (void)r; (void)knob; (void)i; return "?"; }
const char *fxstore_put(const uint8_t *f, uint32_t len, const struct fxreg **got) { (void)f; (void)len; *got = 0; return "not here"; }
const char *fxstore_del(uint32_t num) { (void)num; return "not here"; }
const char *fxstore_restore(uint32_t num) { (void)num; return 0; }
int fxstore_used(void) { return 0; }
void modfx_tick(uint32_t *frame, uint32_t exc_return) { (void)frame; (void)exc_return; }
void audio_monitor(int ch) { (void)ch; }
void audio_set_gain(float g) { (void)g; }
uint32_t sim_dsp_cycles(void);                             /* (sim_main.c) */
void sim_audio_block(void);
void audio_take(struct audio_stats *out)
{
    memset(out, 0, sizeof *out);
    out->dsp_cycles = out->dsp_cycles_max = sim_dsp_cycles();
}
void audio_dsp_pause(int on) { (void)on; }
void audio_take_counters(struct audio_stats *out) { memset(out, 0, sizeof *out); }
void audio_shed(void) { }                                  /* (issue #49: the main loop is never starved here) */
uint32_t audio_busy_cycles(void) { return 0; }
void usb_audio_record(const float *l, const float *r, int n) { (void)l; (void)r; (void)n; }
void usb_audio_play(float *l, float *r, int n) { (void)l; (void)r; (void)n; }
void usb_audio_get_stats(struct usb_audio_stats *s) { memset(s, 0, sizeof *s); }

/* ---- power, memory set-up, Bluetooth: fixed answers -------------------------------------------------------------- */
static struct power_status pw = {.pct = 78, .pct_now = 78, .mv = 3930, .adc10 = 1900};
void power_set_bat_ch(unsigned ch) { (void)ch; }
void power_update(uint32_t ms, int host, int allow_host) { (void)ms; (void)host; (void)allow_host; }
const struct power_status *power_get(void) { return &pw; }
void power_set_exact(int on) { (void)on; }
int sdram_mem(int region, uint32_t base, int type) { (void)region; (void)base; (void)type; return 0; }
int mpu_region(int region, uint32_t base, int size_log2, int type) { (void)region; (void)base; (void)size_log2; (void)type; return 0; }
void dcache_set(int on) { (void)on; }
int dcache_enabled(void) { return 1; }
struct ble_stats ble_st;
volatile uint32_t ble_beat;
void ble_set_power_pin(uint32_t port, uint32_t bit) { (void)port; (void)bit; }
void ble_init(void) {}
void ble_power(int on, uint32_t ms) { (void)on; (void)ms; }
int ble_state(void) { return BLE_OFF; }
int ble_midi(uint8_t p[4], uint32_t ms) { (void)p; (void)ms; return 0; }
void ble_send(const uint8_t *p, int n) { (void)p; (void)n; }
int ble_host(void) { return 0; }
int ble_read_line(char *buf, int cap) { (void)buf; (void)cap; return 0; }
int ble_read_raw(uint8_t *buf, int cap) { (void)buf; (void)cap; return 0; }
int ble_text(const char *s) { (void)s; return 0; }
int ble_status_text(const char *s) { (void)s; return 0; }
uint32_t ble_text_max(void) { return 0; }
volatile uint32_t ble_syncs;
uint32_t ble_room(void) { return 0; }
void ble_tick(void) {}
void ble_at(const char *cmd) { (void)cmd; }
int ble_raw(char *o) { *o = 0; return 0; }
uint32_t ble_rate(uint32_t bps) { return bps; }
int ble_burst(int n) { return n; }
int ble_log(char *o, int max) { (void)max; *o = 0; return 0; }
const uint32_t __image_end[1];

/* ---- USB: text commands from the page, replies kept for it -------------------------------------------------------- */
static char in_q[4096], out_q[16384];
static int in_n, out_n;
void usb_init(void) {}
int usb_connected(void) { return 0; }
int usb_host_present(void) { return 0; }
void usb_write(const char *s)
{
    int n = (int)strlen(s);
    if (n > (int)sizeof out_q - 1 - out_n) n = (int)sizeof out_q - 1 - out_n;
    memcpy(out_q + out_n, s, (size_t)n);
    out_n += n;
    out_q[out_n] = 0;
}
int usb_read_line(char *buf, int cap)
{
    char *nl = memchr(in_q, '\n', (size_t)in_n);
    if (!nl) return 0;
    int len = (int)(nl - in_q), k = len < cap - 1 ? len : cap - 1;
    memcpy(buf, in_q, (size_t)k);
    buf[k] = 0;
    if (k && buf[k - 1] == '\r') buf[k - 1] = 0;
    memmove(in_q, nl + 1, (size_t)(in_n - len - 1));
    in_n -= len + 1;
    return 1;
}
int usb_read_raw(uint8_t *buf, int cap) { (void)buf; (void)cap; return 0; }
int usb_midi_mounted(void) { return 0; }
int usb_midi_read(uint8_t pkt[4]) { (void)pkt; return 0; }
int usb_midi_write(const uint8_t pkt[4]) { (void)pkt; return 0; }

/* ---- the edit knob's encoder: each step is A low (B recorded), B changed, A high again, a tick or two each -------- */
static int enc_port = 0, enc_a_bit = 9, enc_b_bit = 10;   /* GPIO1_9 / GPIO1_10 on the Dual Stomps (the Tiny: sim_enc) */
static int enc_pending, enc_phase, enc_hold;
static void enc_step(void)
{
    static const uint8_t cw[4][2] = {{1, 1}, {0, 1}, {0, 0}, {1, 0}};   /* (A, B): was_b 1, then b 0: clockwise */
    static const uint8_t ccw[4][2] = {{1, 0}, {0, 0}, {0, 1}, {1, 1}};
    if (!enc_pending) return;
    if (enc_hold) { enc_hold--; return; }
    const uint8_t *s = enc_pending > 0 ? cw[enc_phase] : ccw[enc_phase];
    uint32_t m = 1u << enc_a_bit | 1u << enc_b_bit;
    pin_is_in[enc_port] |= m;
    pin_in[enc_port] = (pin_in[enc_port] & ~m) | (uint32_t)s[0] << enc_a_bit | (uint32_t)s[1] << enc_b_bit;
    enc_hold = 1;
    if (++enc_phase == 4) { enc_phase = 0; enc_pending += enc_pending > 0 ? -1 : 1; }
}

/* ---- the lights: every output pin, counted on each tick ---------------------------------------------------------- */
static uint32_t lit_n[96], lit_ticks;
static void lights_count(void)
{
    gpio_settle();
    for (int p = 0; p < 3; p++) {
        uint32_t dr = *slot(gpio_base[p]);
        for (int b = 0; b < 32; b++) lit_n[p * 32 + b] += dr >> b & 1u;
    }
    lit_ticks++;
}

/* ---- the main loop's yield point: the input ticks it missed, and the browser's turn ------------------------------ */
static double tick_t, yield_t;
static volatile int paused, quit;
void usb_task(void)
{
    if (quit) exit(0);                                     /* another pedal chosen: this one ends (its memory can go) */
    while (paused) {                                       /* the page is away: the firmware waits, nearly free */
        emscripten_sleep(250);
        tick_t = yield_t = emscripten_get_now();
    }
    double now = emscripten_get_now();
    if (tick_fn) {
        int n = (int)((now - tick_t) * 1.5);               /* 1500 ticks a second (32 frames at 48 kHz) */
        if (n > 40) { n = 40; tick_t = now; }
        else tick_t += n / 1.5;
        while (n-- > 0) { enc_step(); sim_audio_block(); tick_fn(); lights_count(); }
    } else tick_t = now;
    if (now - yield_t >= 4.0) {                            /* a few ms of work, then the page: draws, takes input */
        emscripten_sleep(6);
        yield_t = emscripten_get_now();
    }
}

/* ---- for the page ------------------------------------------------------------------------------------------------ */
KEEP uint8_t *sim_flash(void)
{
    if (!flash) { flash = malloc(FLASH_SIZE); memset(flash, 0xFF, FLASH_SIZE); }
    return flash;
}
KEEP void sim_start(void)
{
    t_start = emscripten_get_now();
    tick_t = yield_t = t_start;
    *slot(0x400D8000u) = 100;                              /* the clocks core_hz() reads: ARM PLL x100 / 2 = 600 MHz */
    *slot(0x400FC010u) = 1;
    *slot(GPIO2_BASE + 4u) |= 1u << 7 | 1u << 9;           /* as the boot program leaves them: the footswitch lights' */
    *slot(0x401F813Cu + 4u * 7u) = 5;                      /* blue channel, GPIO2_7 and GPIO2_9, GPIO outputs (lights.h) */
    *slot(0x401F813Cu + 4u * 9u) = 5;
}
KEEP const uint16_t *sim_fb(void) { return fb; }
KEEP void sim_pause(int on) { paused = on != 0; }
KEEP void sim_pin(int port, int bit, int low)              /* port 1..3: a button down (low) or up */
{
    if (port < 1 || port > 3 || bit < 0 || bit > 31) return;
    pin_is_in[port - 1] |= 1u << bit;
    if (low) pin_in[port - 1] &= ~(1u << bit);
    else pin_in[port - 1] |= 1u << bit;
}
KEEP void sim_turn(int steps) { enc_pending += steps; }
KEEP void sim_enc(int port, int a, int b) { enc_port = port - 1; enc_a_bit = a; enc_b_bit = b; }   /* the encoder's pins */
KEEP void sim_quit(void) { quit = 1; paused = 0; }
KEEP void sim_adc(int ch, int v) { if (ch >= 0 && ch < 16) adc[ch] = v < 0 ? 0 : v > 4095 ? 4095 : v; }
KEEP int sim_lit(int port, int bit)                        /* per mille of the ticks since sim_lit_reset */
{
    if (port < 1 || port > 3 || bit < 0 || bit > 31 || !lit_ticks) return 0;
    return (int)(lit_n[(port - 1) * 32 + bit] * 1000u / lit_ticks);
}
KEEP void sim_lit_reset(void) { memset(lit_n, 0, sizeof lit_n); lit_ticks = 0; }
KEEP int sim_lit_ticks(void) { return (int)lit_ticks; }   /* (the page reads the lights after a few PWM cycles) */
KEEP void sim_send(const char *line)                       /* a USB text command */
{
    int n = (int)strlen(line);
    if (n + 1 > (int)sizeof in_q - in_n) return;
    memcpy(in_q + in_n, line, (size_t)n);
    in_q[in_n + n] = '\n';
    in_n += n + 1;
}
KEEP const char *sim_out(void) { return out_q; }
KEEP void sim_out_clear(void) { out_n = 0; out_q[0] = 0; }
