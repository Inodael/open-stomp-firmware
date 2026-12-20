/* v7: on-device UI.
 *   Home page: the chain (Gate, Drive, Amp, Cab, EQ, Mod, Delay, Reverb; output level in the header);
 *   turn the edit knob to choose, press to open.
 *   Block page: Status (on/off), its controls, Back. Press a control to edit, turn, press when done.
 *   HOME button: back. Module buttons: open the block's page, again to switch it on/off.
 *   Module button lights show which blocks are on. On Home, hold the edit knob to pick up the selected block,
 *   turn to move it along the chain, press to place it (HOME: put it back); the order is part of presets.
 *   Master knob: output level (not part of presets). Footswitches: previous / next saved preset
 *   (empty slots skipped, wraps around); their lights blink off on a press, like stock.
 *   Home: turn left of the chain to the preset name, press for the preset list (press to load). SAVE: the save
 *   list; choose a slot, name it, SAVE stores. SYS: Settings (deletes a letter when naming): Charge from computer,
 *   and the battery / USB / charging state. Footer: "USB" while a computer is connected, a bolt while charging,
 *   the battery level (stock's ADC table and charge rule, drivers/power.h).
 *   The last preset loaded or saved comes back at power-on.
 *   Amp > Model and Cab > IR list the 10 saved slots of their kind, then the last USB upload.
 * USB serial: status line every 200 ms; commands
 *   <param> <value>   (help lists them)
 *   ui cw|ccw|press|back [n]   (remote knob / button input)
 *   upload <len> <crc32> + raw slot image (NAM or IR) | slots [ir] | save N | delete N [ir] | flash [offset]
 *   presets | preset N | preset_save N [name] | preset_name N name | preset_delete N
 *   chain [gate,drive,amp,cab,eq,mod,delay,rev]   (read / set the block order; pos_<block> keys too)
 *   charge_usb 0|1   (setting: charge while a computer is connected; saved) | settings
 *   help */
#include "rt.h"
#include "lcd.h"
#include "ble.h"
#include "audio.h"
#include "adc.h"
#include "volume_curve.h"
#include "os_dsp.h"
#include "eq_design.h"
#include "usb_board.h"
#include "usb_audio.h"
/* v74: this file's read-only data is read in place from flash (app.ld: the resource area), to leave ITCM for code.
 * What interrupt code reads stays in ITCM: mark it ITCM_RO (tests/res_check.py checks). */
#define ITCM_RO __attribute__((section(".rodata.itcm")))
#include "ui.h"
#include "nam_a2.h"
#include "ir_conv.h"
#include "flash.h"
#include "slots.h"
#include "nam_light.h"
#include "presets.h"
#include "power.h"
#include "mem.h"
#include "tuner.h"
#include "looper.h"
#include "drums.h"
#include "fxmods.h"                                        /* v75: every effect type a module */
#include "fxstore.h"                                       /* v77: installed modules, the registry */
#include "modfx.h"
#include "fx_host.h"
#define NAM_TARGET_LOUDNESS -18.0f                     /* level matching target (metadata loudness) */

#define OUT_EN_PORT GPIO2_BASE
#define OUT_EN_BITS ((1u << 5) | (1u << 6))
#define ENC_PORT    GPIO1_BASE           /* edit knob rotation: A = GPIO1_9, B = GPIO1_10 */
#define ENC_A       9u
#define ENC_B       10u
#define KEY_EDIT_PORT GPIO2_BASE         /* edit knob press */
#define KEY_EDIT_BIT  24u
#define KEY_HOME_PORT GPIO2_BASE
#define KEY_HOME_BIT  2u
#define KEY_SAVE_PORT GPIO2_BASE
#define KEY_SAVE_BIT  1u
#define KEY_GEQ_PORT  GPIO2_BASE                          /* G-EQ (key 6, analysis/selector-checks.md): the global EQ */
#define KEY_GEQ_BIT   0u
#define BLOCK 32

/* Module buttons (Dual Stomp Lite pins, analysis/selector-checks.md) -> UI block index, and the
 * button's light. Lights: stock's table at image 0x2EFF4 (pin, polarity) and its FUN_0000ba28, which
 * lights entry 0,1,2,4,5,6,7,3 for preset head bytes OD/FX, Amp, Cab, Mod, Delay, Reverb, Gate, EQ
 * (bit 0x40 clear = on). The boot program already made these pins outputs, like stock. */
static const struct { const char *name; uint32_t port, bit; int block; uint32_t lport, lbit, lhigh; } mod_btn[] ITCM_RO = {   /* (bt_sample:
                                                              the input tick, an interrupt) */
    {"Gate", GPIO2_BASE, 31, 0, GPIO2_BASE, 26, 0}, {"OD/FX", GPIO2_BASE, 22, 1, GPIO2_BASE, 23, 0},
    {"Amp", GPIO2_BASE, 25, 2, GPIO1_BASE, 21, 0}, {"Cab", GPIO2_BASE, 21, 3, GPIO2_BASE, 27, 0},
    {"EQ", GPIO1_BASE, 18, 4, GPIO3_BASE, 17, 0}, {"Mod", GPIO1_BASE, 22, 5, GPIO1_BASE, 17, 0},
    {"Delay", GPIO1_BASE, 16, 6, GPIO1_BASE, 11, 0}, {"Reverb", GPIO2_BASE, 30, 7, GPIO2_BASE, 14, 1},
};
#define NMOD (sizeof mod_btn / sizeof mod_btn[0])

/* ---- parameters (shared by DSP, UI and USB) ---------------------------------------------- */
static volatile float gate_on = 1, gate_thr = -60, drive_on = 1, drive = 0.3f, tone = 0.7f, mix = 1;
/* OD/FX: the type (0 = the drive above, 1..9 = dsp/od_fx.h) and each type's knobs, 0..1 (kept per type) */
static volatile float od_type = 0;
static volatile float od_k[10][4] = {
    {0, 0, 0, 0}, {.5f, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f},
    {.5f, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f}};
static volatile float amp_on = 1, amp_in = 0, amp_out = 0, amp_model = 0;
static volatile float amp_mode = 0, cab_len = 0;           /* v73: the Amp's Native / Light, the Cab's Length (index) */
static float amp_norm_db, amp2_norm_db;                /* level match from the model's loudness (build 139: each Amp's) */

static volatile float cab_on = 1, cab_ir = 0, cab_level = 0, cab_lcut = EQ_LCUT_OFF, cab_hcut = EQ_HCUT_OFF;   /* (cuts: v39) */
/* EQ: the type (dsp/eq_design.h) and each type's knobs, kept per type. eq_par = Parametric, whose bass / mid / mid Hz /
 * treble keep the v28 EQ's keys (eq_bass ...), so old presets sound the same. */
static volatile float eq_on = 0, eq_type = 0;
#define EQ_PAR_DEFAULT {20, 0, 100, 0, 250, 1, 0, 800, 0.9f, 0, 2500, 1, 0, 3000, 20000, 0}   /* flat, cuts off */
static volatile float eq_par[EQ_K] = EQ_PAR_DEFAULT, eq_g6[7], eq_g10[11];
/* the global EQ (Settings > Global EQ): Parametric, after the output level; a setting, not part of presets */
static volatile float geq_on = 0, geq[EQ_K] = EQ_PAR_DEFAULT;
/* Mod / Delay / Reverb (dsp/fx_types.h): the type and each type's knobs in natural units, kept per type. The type-0
 * knobs (Chorus, Digital, Room) keep the v33 keys (mod_rate ..., delay_fb, delay_mix, rev_decay ...). */
static volatile float mod_on = 0, mod_type = 0, rev_on = 0, rev_type = 0, delay_type = 0, delay_note = 1;
static volatile float delay_sync = 0;                      /* build 86: Sync: 0 Tempo (time = tempo x Tap note), 1 Own */
static volatile float s_dly_keep = 0;                      /* build 86: 1: a load keeps its delays' saved times (as before) */
static int dly_hold;                                       /* (s_dly_keep: since the load, until the next tap or clock) */
static int dly_follows(int x);                             /* build 86: (with the tap tempo, below) */
static volatile float mod_kv[9][5] = {
    {0.8f, 0.5f, 0.5f}, {4, 0.4f}, {0.3f, 0.7f, 0.5f, 0.5f}, {0.5f, 0.8f, 0.4f, 1}, {2, 0.7f, 0}, {5, 0.6f, 0.3f},
    {0, 0.7f, 1}, {0.6f, 0.7f, 0.5f, 0, 1}, {10, 0.5f}};
static volatile float dly_kv[5][4] = {{0.35f, 0.35f}, {0.5f, 0.4f, 0.5f}, {0.5f, 0.4f, 0.4f, 0.4f}, {0.4f, 0.4f, 0.8f, 0.5f},
                                      {0.3f, 0.5f}};
static volatile float rev_kv[5][4] = {{0.5f, 0.6f, 0.3f}, {0.5f, 20, 0.5f, 0.35f}, {0.5f, 10, 0.6f, 0.35f}, {0.5f, 0.5f, 0.35f},
                                      {0.6f, 0.5f, 0.6f, 0.4f}};

/* ---- saved models and IRs: one picker per list ----------------------------------------------
 * List [0..9]: the 10 saved slots of that kind (empty ones are skipped when turning), [10]: the last
 * USB upload of that kind (RAM, until power-off). A slot image (tools/nam2os.py slot_image) is
 * received into rx_buf, verified completely, then copied to the picker's usb_image. */
#define SLOT_HDR 72u
#define UPLOAD_MAX FXSTORE_FILE_MAX                        /* the largest image: an installed module (v77; an IR of
                                                              IR_MAX samples: 16512) */
#define NAM_IMAGE_MAX 12288u
#define IR_IMAGE_MAX (SLOT_HDR + 16u + 4u * IR_MAX)
#define M_SLOT0  0
#define M_USB    SLOT_COUNT
#define M_COUNT  (M_USB + 1)
#define OCRAM_BUF __attribute__((section(".ocram"), aligned(4)))   /* not hot: keep DTCM for DSP (zeroed at start since
                                                                     build 109, like .bss) */
/* build 139: the main loop's upload buffers in SDRAM (cached; not zeroed: written before they are read), to leave
 * OCRAM for the second Amp's and Cab's engines */
#define SDRAM_BUF __attribute__((section(".sdram.buf"), aligned(8)))
static uint8_t rx_buf[UPLOAD_MAX] SDRAM_BUF;             /* uploads; also slot loads */
static uint8_t usb_nam_image[NAM_IMAGE_MAX] SDRAM_BUF;
static uint8_t usb_ir_image[IR_IMAGE_MAX] SDRAM_BUF;
static struct { int active; uint32_t len, got, crc, last_ms; int ble; uint32_t dw; int fx; int keep; uint32_t lw; } up;   /* lw: build 140 loopwrite, its offset + 1 */   /* fx: v77 fxput; keep: build 139 'upload .. keep' */   /* ble: the data comes through the tunnel (v48); dw: v67 datawrite, its offset + 1 */
static int data_restored;                                 /* v67: after a datawrite: settings are no longer saved (restart) */
static int out_ble;                                         /* v48: the command running came through the tunnel */
/* v49b: the status line over Bluetooth: only the fields that changed since the last one sent ("t=" always). The Manager
 * merges. Build 131 (#70): the module passes ~2 KB/s, and the line (~3.2 KB) had outgrown these buffers (2560 bytes:
 * its tail was sent every second, and a whole line ran over ble_dl). Now:
 *   - the fields by kind: a change of state (preset, blocks, UI, tuner, ...) goes within a status tick (200 ms); the
 *     meters and DSP once a second; the diagnostics (timings, counters) every 10 s;
 *   - all of them for a new host and every 30 s, with full=1 after t= (the Manager replaces what it has: fields that
 *     went away go);
 *   - ble_last holds the fields as the host has them: each one's value last sent (not the line's latest). */
static char st_line[8192] __attribute__((section(".tuner.io")));   /* build 131: the status line */
static unsigned settings_gen;                              /* build 131: settings saved (sgen=) */
#define BLE_LINE 8192
static char ble_last[BLE_LINE] __attribute__((section(".tuner.io")));
static char ble_next[BLE_LINE] __attribute__((section(".tuner.io")));
static char ble_dl[BLE_LINE] __attribute__((section(".tuner.io")));
static const char *ble_lpos;                               /* where the next field is likely in ble_last (same order) */
enum { BC_NOW, BC_LIVE, BC_SLOW };
static const char *const ble_live_keys[] = {"t", "dsp", "lv", "lvb", "in", "in4", "exp", "pd", "knob", "bat",
                                                     "loop_pos_ms", 0};
static const char *const ble_slow_keys[] = {"max", "late", "ovl", "ovl_gap", "ovl_cyc", "ovl_after",
    "ovl_starved", "starve", "err", "rate", "tun_us", "midi_rx", "midi_tx", "ble_rx", "ble_tx", "ble_msgs", "ble_err",
    "ble_txdrop", "ble_resent", "ble_lost", "ble_bad_in", "ble_dup_in", "ble_ack_late", "ble_ovr", "enc", "ui_ms_max", "pass_ms_max", "dma_ms_max", "cpu_send_ms_max", "px_dma",
    "px_cpu", "draw_waits", "draw_wait_ms_max", "lcd_dma", "lcd_diff", "lcd_whole", "dcache", "fb_mem", "dly_mem",
    "ua_rec", "ua_play", "ua_fifo", "ua_under", "ua_blocks", "ua_db", "bat_now", "bat_mv", "bat_adc", "bat_raw",
    "bat_mvf", "gpio2_20", "ir_skip", 0};
static int key_is(const char *t, int kl, const char *k)
{
    int i = 0;
    while (i < kl && k[i] && k[i] == t[i]) i++;
    return i == kl && !k[i];
}
static int ble_class(const char *t, int kl)
{
    for (int i = 0; ble_slow_keys[i]; i++) if (key_is(t, kl, ble_slow_keys[i])) return BC_SLOW;
    for (int i = 0; ble_live_keys[i]; i++) if (key_is(t, kl, ble_live_keys[i])) return BC_LIVE;
    return BC_NOW;
}
/* the field in ble_last with t's key (kl characters, then '='): its length, *at its start; -1: none */
static int ble_find(const char *t, int kl, const char **at)
{
    for (int pass = 0; pass < 2; pass++) {
        const char *q = pass ? ble_last : ble_lpos;
        while (q && *q) {
            int k = 0, j = 0;
            while (q[k] && q[k] != ' ') k++;
            while (j < kl && q[j] == t[j]) j++;
            if (j == kl && k > kl && q[kl] == '=') {
                *at = q;
                ble_lpos = q[k] ? q + k + 1 : q + k;
                return k;
            }
            if (!pass) break;                              /* (first: only where it was expected) */
            q += k;
            while (*q == ' ') q++;
        }
    }
    return -1;
}
static int ble_fresh = 1;                                  /* no host since the last whole line: the next is whole */
static char *ble_cpy(char *o, const char *end, const char *t, int n)   /* " " + t[0..n) if it fits */
{
    if (o + n + 2 >= end) return o;
    *o++ = ' ';
    for (int j = 0; j < n; j++) *o++ = t[j];
    return o;
}
/* build 133 (#70): a field as ble_cpy, with a number's trailing zeros left out ("1.000" -> "1", "0.350" -> "0.35"):
 * a preset change sends ~120 values, most of them x.000 (a third of the bytes) */
static char *ble_cpyc(char *o, const char *end, const char *t, int n, int kl)
{
    int e = n, num = kl + 1 < n, dot = 0;
    for (int j = kl + 1; j < n && num; j++) {
        char ch = t[j];
        if (ch == '.') { num = !dot && j > kl + 1; dot = j; }
        else num = (ch >= '0' && ch <= '9') || (ch == '-' && j == kl + 1);
    }
    if (num && dot && dot < n - 1) {
        while (e > dot + 1 && t[e - 1] == '0') e--;
        if (e == dot + 1) e = dot;
    }
    return ble_cpy(o, end, t, e);
}
static int ble_full_due;                                   /* build 133: the host lost text (08): a whole line next */
__attribute__((noinline, used)) static void ble_status(const char *line, uint32_t ms)
{
    static uint32_t full_at, live_at, slow_at, lost_seen, syncs_seen;
    if (ble_st.lost != lost_seen) { lost_seen = ble_st.lost; ble_full_due = 1; }
    if (ble_syncs != syncs_seen) { syncs_seen = ble_syncs; ble_full_due = 1; }   /* build 134: a Manager starting
                                                              again on a link still up has nothing yet: whole (it got
                                                              only changes, up to 5 min) */
    int full = ble_fresh || ble_full_due || ms - full_at >= 300000u;   /* (build 133: 5 min, was 30 s: the link
                                                              now loses nothing it isn't asked for again, and a whole
                                                              line is ~3 KB: 1-2 s that a preset change waited behind) */
    int live = full || ms - live_at >= 1000u, slow = full || ms - slow_at >= 10000u, any = live;
    char *o = ble_dl, *x = ble_next;
    const char *oe = ble_dl + BLE_LINE - 8, *xe = ble_next + BLE_LINE - 8;
    ble_lpos = ble_last;
    for (const char *q = line; *q && *q != '\r'; ) {
        int k = 0, kl = 0;
        while (q[k] && q[k] != ' ' && q[k] != '\r') k++;
        while (kl < k && q[kl] != '=') kl++;
        const char *at = 0;
        int n = ble_find(q, kl, &at), same = n == k;
        for (int j = 0; same && j < k; j++) same = at[j] == q[j];
        int c = ble_class(q, kl), first = q == line;       /* (t=, first: always) */
        int send = first || full || (!same && (c == BC_NOW || (c == BC_LIVE && live) || (c == BC_SLOW && slow)));
        if (send) {
            o = first ? ble_cpy(o, oe, q, k) : ble_cpyc(o, oe, q, k, kl);
            x = ble_cpy(x, xe, q, k);
            if (first && full) o = ble_cpy(o, oe, "full=1", 6);
            if (!first) any = 1;
        } else if (n > 0) x = ble_cpy(x, xe, at, n);
        q += k;
        while (*q == ' ') q++;
    }
    if (!any) return;
    *o++ = '\r'; *o++ = '\n'; *o = 0;
    *x = 0;
    uint32_t len = (uint32_t)(o - ble_dl) - 1u, mx = ble_text_max(), need = len < mx ? len : mx;   /* (its most at once) */
    if (ble_room() < need) return;                         /* (busy: the next tick, with what has changed by then) */
    if (ble_status_text(ble_dl + 1)) {                     /* (+1: the space before t=) */
        const char *f = x > ble_next ? ble_next + 1 : ble_next;   /* (past the first space) */
        int i = 0;
        for (; f[i]; i++) ble_last[i] = f[i];
        ble_last[i] = 0;
        if (live) live_at = ms;
        if (slow) slow_at = ms;
        if (full) { full_at = ms; ble_fresh = 0; ble_full_due = 0; }
    }
}
static void out_write(const char *s) { if (out_ble) ble_text(s); else usb_write(s); }   /* its replies go back there */
static char *put(char *o, const char *s);
static int flash_ok;

struct picker {
    int kind;                                             /* SLOT_KIND_NAM / SLOT_KIND_IR */
    volatile float *sel;                                  /* the list's UI parameter */
    uint8_t *usb_image;
    uint32_t usb_cap, usb_len, usb_gen;                   /* usb_len: payload bytes, 0 = empty */
    float usb_loud;
    char usb_label[56];
    struct slot_info *slot;                               /* SLOT_COUNT headers (OCRAM: cold, and DTCM is full) */
    uint32_t slot_gen;                                    /* +1 per save/delete: reload a playing slot */
    int loaded, err;                                      /* loaded entry (-1: none), last load error */
    uint32_t usb_gen_loaded, slot_gen_loaded;
    char name[48];                                        /* what is loaded */
    /* Model / Variant (v37): slots named "Model | Variant" are grouped; the Amp / Cab page shows a Model list and,
     * when the model has more than one, a Variant list. These are views of *sel (the slot: what presets store). */
    volatile float *gsel, *vsel;                          /* the Model and Variant rows' values */
    int8_t gof[M_COUNT];                                  /* each entry's model (-1: empty) */
    int8_t ghead[M_COUNT];                                /* each model's first entry */
    int ng, g_seen, v_seen;
    /* build 139: the second Amp's / Cab's picker: its engine (1), and the first's picker, whose slot list and USB entry
     * it shares (copied in by pk_update); it loads only while its block is in the chain (inst) */
    int eng;
    struct picker *main;
    int inst;
};
static struct slot_info nam_slots[SLOT_COUNT] OCRAM_BUF, ir_slots[SLOT_COUNT] OCRAM_BUF;
static volatile float amp_grp, amp_var, cab_grp, cab_var;   /* (UI only: not preset keys) */
static struct picker pk_nam = {.kind = SLOT_KIND_NAM, .sel = &amp_model, .gsel = &amp_grp, .vsel = &amp_var, .usb_image = usb_nam_image,
                               .usb_cap = NAM_IMAGE_MAX, .usb_label = "USB (empty)", .slot = nam_slots, .loaded = -1};
static struct picker pk_ir = {.kind = SLOT_KIND_IR, .sel = &cab_ir, .gsel = &cab_grp, .vsel = &cab_var, .usb_image = usb_ir_image,
                              .usb_cap = IR_IMAGE_MAX, .usb_label = "USB (empty)", .slot = ir_slots, .loaded = -1};
static volatile float x_type[DSP_NX], xk[DSP_NX][DSP_XK];   /* (v58's copies' values, below) */
static volatile float amp2_grp, amp2_var, cab2_grp, cab2_var;
static struct picker pk_nam2 = {.kind = SLOT_KIND_NAM, .sel = &x_type[DSP_AMP2], .gsel = &amp2_grp, .vsel = &amp2_var,
                                .usb_image = usb_nam_image, .usb_cap = NAM_IMAGE_MAX, .usb_label = "USB (empty)",
                                .slot = nam_slots, .loaded = -1, .eng = 1, .main = &pk_nam, .inst = DSP_X0 + DSP_AMP2};
static struct picker pk_ir2 = {.kind = SLOT_KIND_IR, .sel = &x_type[DSP_CAB2], .gsel = &cab2_grp, .vsel = &cab2_var,
                               .usb_image = usb_ir_image, .usb_cap = IR_IMAGE_MAX, .usb_label = "USB (empty)",
                               .slot = ir_slots, .loaded = -1, .eng = 1, .main = &pk_ir, .inst = DSP_X0 + DSP_CAB2};
static struct picker *last_upload = &pk_nam;              /* what "save N" stores */

static void scan_slots(struct picker *pk)
{
    for (int i = 0; i < SLOT_COUNT; i++) {
        if (!flash_ok || slot_info(pk->kind, i, &pk->slot[i])) pk->slot[i].used = 0;
        pk->slot[i].name[47] = 0;
    }
}
static char *fmt_u(char *o, uint32_t v);
/* "12 name" or "12 (empty)", made when asked (a few rotating buffers: callers copy it before the next ones) */
static const char *slot_label(const struct picker *pk, int i)
{
    static char buf[4][56];
    static unsigned k;
    char *b = buf[k++ & 3], *o = fmt_u(b, (uint32_t)i + 1);
    *o++ = ' ';
    put(o, pk->slot[i].used ? pk->slot[i].name : "(empty)");
    return b;
}

static int pk_available(const struct picker *pk, int i)
{
    if (i >= M_SLOT0 && i < M_USB) return pk->slot[i].used;
    return i == M_USB && pk->usb_len;
}

static const char *pk_label(const struct picker *pk, int i)
{
    if (!pk_available(pk, i)) return "None";              /* nothing saved or uploaded */
    return i == M_USB ? pk->usb_label : slot_label(pk, i);
}
static const char *model_label(int i) { return pk_label(&pk_nam, i); }
static const char *ir_label(int i) { return pk_label(&pk_ir, i); }
/* v73: the Amp's Engine (the fitted filter without its data plays Native: its row is hidden then) and the Cab's
 * Length */
__attribute__((noipa)) static const char *amp_mode_label(int i) { return i ? "Fitted Filter" : "Native NAM A2 Lite"; }
__attribute__((noipa)) static int amp_engine_shown(void) { return light_loaded(); }
#define CAB_LENS 5
static const uint16_t cab_len_n[CAB_LENS] = {0, 2048, 1024, 512, 256};   /* samples (0: all) */
static const char *cab_len_label(int i) { static const char *const t[CAB_LENS] = {"Full", "43 ms", "21 ms", "11 ms", "5 ms"};
                                          return t[(unsigned)i % CAB_LENS]; }
/* (Settings: "Native NAM A2 Lite" doesn't fit beside "New Amp: Engine") */
static const char *amp_def_label(int i) { return i ? "Fitted Filter" : "Native"; }
/* The Cab page's Length row (cab_len_ui): Full, labelled with the IR's own length, then only the lengths shorter than
 * the IR (the others would play all of it, as Full). A view of cab_len (what presets and scenes store), as Model /
 * Variant are of the slot: turned here -> cab_len; cab_len (a preset, a scene, USB) -> the row. Every main-loop pass. */
static char *lab_buf(void);
static volatile float cab_len_ui;
static int8_t cab_vis[CAB_LENS], cab_nvis = 1, cab_ui_seen = -1;
__attribute__((noipa)) static void cab_len_rows(void)
{
    uint32_t n = ir_length();
    cab_nvis = 0; cab_vis[cab_nvis++] = 0;
    for (int i = 1; i < CAB_LENS; i++) if (!n || cab_len_n[i] < n) cab_vis[cab_nvis++] = (int8_t)i;
    int ui = (int)(cab_len_ui + 0.5f);
    if (ui != cab_ui_seen && ui >= 0 && ui < cab_nvis) cab_len = (float)cab_vis[ui];   /* turned on the pedal */
    int cl = (int)(cab_len + 0.5f), k = 0;
    for (int j = 0; j < cab_nvis; j++) if (cab_vis[j] == cl) k = j;   /* (a length the IR is shorter than: Full) */
    cab_len_ui = (float)k; cab_ui_seen = (int8_t)k;
}
__attribute__((noipa)) static int cab_len_rows_n(void) { return cab_nvis; }
__attribute__((noipa)) static const char *cab_len_ui_label(int i)
{
    if (i < 0 || i >= cab_nvis) return "?";
    uint32_t n = ir_length();
    if (i || !n) return cab_len_label(cab_vis[i]);
    char *b = lab_buf(), *o = put(b, "Full (");
    o = fmt_u(o, (n + 24) / 48); put(o, " ms)");
    return b;
}
/* What the DSP runs (dsp_params.amp_light): the Mode, when Light data is loaded. Going back to Native after it sat idle
 * (the crossfade at Light) warms it first, as a load does; Light starts from silence by itself. Every main-loop pass,
 * and with the DSP paused after a load. */
static volatile float amp_light_run, amp2_light_run;
static uint32_t cab_len_of(float v) { int l = (int)(v + 0.5f); return cab_len_n[l < 0 ? 0 : l >= CAB_LENS ? CAB_LENS - 1 : l]; }
__attribute__((noipa)) static void amp_sync(void)
{
    float want = amp_mode > 0.5f && light_loaded() ? 1.0f : 0.0f;
    if (want != amp_light_run) {
        if (want < 0.5f && dsp_amp_light() >= 1.0f) nam_reset();   /* (Native is idle: the audio doesn't run it) */
        amp_light_run = want;
    }
    ir_set_len(cab_len_of(cab_len));
    want = xk[DSP_AMP2][2] > 0.5f && light_loaded_at(1) ? 1.0f : 0.0f;   /* build 139: the second Amp and Cab */
    if (want != amp2_light_run) {
        if (want < 0.5f && dsp_amp_light_at(1) >= 1.0f) nam_reset_at(1);
        amp2_light_run = want;
    }
    ir_set_len_at(1, cab_len_of(xk[DSP_CAB2][3]));
}
/* v73: the Light data of NAM slot i (its last 4 KB: dsp/nam_light.h), if it was made for the model there; build 139:
 * into NAM engine e */
static void light_try(int e, int i)
{
    uint32_t off = slot_offset(SLOT_KIND_NAM, i);
    if (!off || flash_read(off + LIGHT_OFF, rx_buf, LIGHT_MAX)) return;
    uint32_t n = rd32le(rx_buf + 8);
    if (rx_buf[0] != 'O' || n < 16 || n > LIGHT_MAX || crc32_image(rx_buf + 16, n - 16, CRC_NO_SKIP) != rd32le(rx_buf + 12)) return;
    light_load_at(e, rx_buf, n, pk_nam.slot[i].payload_crc);
}

/* First available entry from i stepping by dir, or -1. */
static int pk_find(const struct picker *pk, int i, int dir)
{
    while (i >= 0 && i < M_COUNT && !pk_available(pk, i)) i += dir;
    return i >= 0 && i < M_COUNT ? i : -1;
}

/* ---- Model / Variant (v37) ------------------------------------------------------------------
 * A saved slot named "Model | Variant" (tools/oslink.py import names a pack's files so) is a variant of Model; any
 * other name is a model of its own, as is the USB upload. Models are listed in the order of their first slot. */
static const char *pk_entry_name(const struct picker *pk, int e) { return e == M_USB ? pk->usb_label : pk->slot[e].name; }
static int model_len(const char *s)                       /* the "Model" part's length (all of a plain name) */
{
    int i = 0;
    for (; s[i]; i++) if (s[i] == ' ' && s[i + 1] == '|' && s[i + 2] == ' ') return i;
    return i;
}
static const char *variant_part(const char *s) { int n = model_len(s); return s[n] ? s + n + 3 : s; }
static int same_model(const struct picker *pk, int a, int b)
{
    if (a == M_USB || b == M_USB) return a == b;
    const char *x = pk->slot[a].name, *y = pk->slot[b].name;
    int n = model_len(x);
    if (n != model_len(y) || !x[n] || !y[n]) return a == b;   /* plain names: a model each */
    for (int i = 0; i < n; i++) if (x[i] != y[i]) return 0;
    return 1;
}
__attribute__((noipa)) static void pk_groups(struct picker *pk)   /* (every pass: 101 entries, cheap; tests call it) */
{
    if (pk->main) {                                       /* build 139: the second Amp's / Cab's: the first's list */
        const struct picker *m = pk->main;
        pk->usb_len = m->usb_len; pk->usb_gen = m->usb_gen; pk->usb_loud = m->usb_loud; pk->slot_gen = m->slot_gen;
        for (int i = 0; i < (int)sizeof pk->usb_label; i++) pk->usb_label[i] = m->usb_label[i];
    }
    pk->ng = 0;
    for (int e = 0; e < M_COUNT; e++) {
        pk->gof[e] = -1;
        if (!pk_available(pk, e)) continue;
        for (int g = 0; g < pk->ng && pk->gof[e] < 0; g++)
            if (same_model(pk, pk->ghead[g], e)) pk->gof[e] = (int8_t)g;
        if (pk->gof[e] < 0) { pk->ghead[pk->ng] = (int8_t)e; pk->gof[e] = (int8_t)pk->ng++; }
    }
}
static int pk_nvar(const struct picker *pk, int g)
{
    int n = 0;
    for (int e = 0; e < M_COUNT; e++) n += pk->gof[e] == g && g >= 0;
    return n;
}
static int pk_var_entry(const struct picker *pk, int g, int v)   /* model g's variant v, or -1 */
{
    for (int e = 0; e < M_COUNT; e++) if (pk->gof[e] == g && g >= 0 && v-- == 0) return e;
    return -1;
}
static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
/* the Model / Variant rows were turned: pick the slot (a new model keeps the variant's name if it has it, e.g. the
 * same mic on another cab, else its position) */
__attribute__((noipa)) static void pk_rows_in(struct picker *pk)
{
    int g = (int)(*pk->gsel + 0.5f), v = (int)(*pk->vsel + 0.5f), cur = (int)(*pk->sel + 0.5f), e = -1;
    if (g != pk->g_seen && g >= 0 && g < pk->ng) {
        int n = pk_nvar(pk, g);
        const char *cv = cur >= 0 && cur < M_COUNT && pk->gof[cur] >= 0 ? variant_part(pk_entry_name(pk, cur)) : 0;
        for (int k = 0; k < n && e < 0 && cv; k++) {
            int x = pk_var_entry(pk, g, k);
            if (streq(variant_part(pk_entry_name(pk, x)), cv) && pk_entry_name(pk, x)[model_len(pk_entry_name(pk, x))]) e = x;
        }
        if (e < 0) e = pk_var_entry(pk, g, pk->v_seen < n ? pk->v_seen : 0);
    } else if (v != pk->v_seen && g == pk->g_seen) {
        e = pk_var_entry(pk, g, v);
    }
    if (e >= 0) *pk->sel = (float)e;
}
__attribute__((noipa)) static void pk_rows_out(struct picker *pk)   /* the slot (a preset, USB, a skip) -> the rows */
{
    int e = (int)(*pk->sel + 0.5f), g = e >= 0 && e < M_COUNT ? pk->gof[e] : -1, v = 0;
    if (g < 0) g = 0;
    else for (int x = 0; x < e; x++) v += pk->gof[x] == g;
    *pk->gsel = (float)g; *pk->vsel = (float)v;
    pk->g_seen = g; pk->v_seen = v;
}
static char *lab_buf(void) { static char b[4][48]; static unsigned k; return b[k++ & 3]; }
static const char *pk_model_label(const struct picker *pk, int g)
{
    if (pk->ng == 0) return "None";
    if (g < 0 || g >= pk->ng) return "?";
    const char *s = pk_entry_name(pk, pk->ghead[g]);
    char *b = lab_buf();
    int n = model_len(s), i = 0;
    for (; i < n && i < 47; i++) b[i] = s[i];
    b[i] = 0;
    return b;
}
static const char *pk_variant_label(const struct picker *pk, int v)
{
    int e = pk_var_entry(pk, (int)(*pk->gsel + 0.5f), v);
    return e < 0 ? "?" : variant_part(pk_entry_name(pk, e));
}
__attribute__((noipa)) static const char *amp_model_label(int g) { return pk_model_label(&pk_nam, g); }
__attribute__((noipa)) static const char *amp_var_label(int v) { return pk_variant_label(&pk_nam, v); }
static const char *cab_model_label(int g) { return pk_model_label(&pk_ir, g); }
static const char *cab_var_label(int v) { return pk_variant_label(&pk_ir, v); }

static volatile float delay_on = 0, delay_time = 350, level = 0;
static volatile float p_vol = 0;                            /* build 92 (#19): the preset's own volume, dB (the Mixer's
                                                              This preset): the chain's output and USB's Processed */
static volatile float p_map_own = -1;                       /* build 122 (#64): 1 the preset's own mappings (MIDI CCs, the
                                                              expression pedal) take over from the global ones for their
                                                              CC / slot, 0 it follows the global mappings (Follow Global),
                                                              -1 not stored (older presets: 1 if they have mappings) */
/* chain order: position of each block instance, by id (blocks.h order = DSP_BLOCKS ids, then v58's extra copies;
 * -1: not in the chain). Any values (USB, presets) are turned into an order by chain_normalize(); the DSP gets
 * chain_list. v58: chain_free 0 = the fixed chain (the eight, always all there, no copies), 1 = free (chain.h). */
#define NINST DSP_INST
static volatile float chain_pos[NINST] = {0, 1, 2, 3, 4, 5, 6, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
#define AMP2_I (DSP_X0 + DSP_AMP2)                          /* build 139: the second Amp and Cab (free chains) */
#define CAB2_I (DSP_X0 + DSP_CAB2)
#define WAH_I (DSP_X0 + DSP_WAH)                            /* v60e: the Wah block's instance (fixed chain: first while -1) */
static volatile float s_wah_fixed = 1;                      /* v60e: Settings > Chain > Wah in fixed chains (0: as before) */
static volatile float s_tails = 0;                         /* build 88 (#1): Settings > Chain > Tails across presets:
                                                              0 Ring out, 1 Cut, 2 As before (dsp_params tails) */
static volatile float chain_free = 0;
static volatile int8_t chain_list[DSP_CHAIN] = {0, 1, 2, 3, 4, 5, 6, 7};
static volatile int chain_len = DSP_BLOCKS;
static const char *const chain_name[NINST] = {"gate", "drive", "amp", "cab", "eq", "mod", "delay", "rev",
                                              "drive2", "drive3", "eq2", "eq3", "mod2", "mod3", "delay2", "delay3", "rev2",
                                              "wah", "split", "amp2", "cab2"};
/* build 83: the Split (free chains, one): its rows are the blocks with chain_row 1 (A) or 2 (B), right after it in
 * the order (chain_normalize puts them there: A, then B, each in its blocks' order); not the Gate (build 139: the
 * Amps and Cabs can be in them). A row
 * that changed (row_was: the last pass) puts the block at that row's end, or right after the Merge. st_mono: a
 * stereo block plays mono (issue #8). Neither is per scene (the row is the chain's; Stereo / Mono changes how the
 * effect runs, which would jump mid-note). */
#define SPLIT_I (DSP_X0 + DSP_SPLIT)
#define ROW_MAX 4                                           /* blocks in a row (the Split view's lanes) */
static volatile float chain_row[NINST], st_mono[NINST];
static float row_was[NINST];
static volatile float s_out_stereo;                         /* (Settings > Audio > Output, below) */
static int row_ok(int b) { int k = DSP_KIND(b); return b >= 0 && b < NINST && k != 0 && k != 9; }
static int mono_ok(int b) { int k = DSP_KIND(b); return k == 1 || (k >= 5 && k <= 7); }
/* v58: the extra copies' values (DSP_XKIND: 2 OD/FX, 2 EQ, 2 Mod, 2 Delay, 1 Reverb): on, type, and that type's
 * controls in the main block's order (chain.h xslot; a delay: k[4] its time, k[5] its tap note). Build 139: the second
 * Amp: type its model (as amp_model), k[0..2] input, output, engine (amp_in, amp_out, amp_mode); the second Cab: type
 * its IR (as cab_ir), k[0..3] level, low cut, high cut, length (cab_level, cab_lcut, cab_hcut, cab_len). */
static volatile float x_on[DSP_NX], x_type[DSP_NX], xk[DSP_NX][DSP_XK];
static volatile float mk[4][OSFX_MAX_KNOBS];             /* v77: an installed module's knobs on the main OD/FX, Mod,
                                                              Delay, Reverb (its own units) */
static volatile float s_ovl_guard = 1;                      /* Settings > Chain > Overload guard */
static volatile float s_def_amp = 0, s_def_cab = 0;         /* v73: Settings > Amp and Cab: new blocks' Mode / Length */
static volatile float s_ovl_grace = 1;                      /* v59g: Settings > Chain > Overload: wait after a switch */
static volatile float s_ovl_lim = 4, s_grace_t = 2;         /* build 101: the guard's limit, the wait's length (indices) */
static volatile float s_ovl_delay = 0, s_warn_t = 1;        /* build 101: Overload protection: act after; warning: after */
static const uint8_t ovl_lim_tab[] ITCM_RO = {80, 85, 88, 90, 92, 95};          /* % (92: as before) */
static const uint16_t grace_tab[] = {500, 1000, 1500, 2000, 3000};      /* ms (1500: as before) */
static const uint16_t ovl_delay_tab[] = {0, 500, 1000, 2000, 3000};     /* ms (0, at once: as before) */
static const uint16_t warn_t_tab[] = {1000, 2000, 3000, 5000, 10000};   /* ms (2000: as before) */
static volatile uint32_t main_ms;
static uint32_t preset_ms = 0xFFFFFFFFu;                   /* v59g: main_ms of the last preset load / new preset */
static uint32_t ovl_excused = 0xFFFFFFFFu;                 /* issue #49: the preset_ms whose one overload was excused */
static uint32_t ovl_after_ms = 0xFFFFFFFFu;                /* v59g: at the last overload, ms since the preset change */
static volatile uint32_t ovl_load10;                        /* main loop: the DSP load just measured (tenths of %) */
static volatile float ovl_pend[2];                          /* switched on since (not in that measurement yet) */
static volatile int preset_cut;                             /* v59e: a preset change: the DSP's next block starts the new
                                                              chain from silence (dsp_params.cut) */
static volatile int ovl_veto, ovl_veto_pct;                 /* interrupt -> main loop: 1 + the block it kept off */
static volatile float *const ITCM_RO base_on[DSP_BLOCKS] = {   /* (ovl_guard: the audio interrupt) */
    &gate_on, &drive_on, &amp_on, &cab_on, &eq_on, &mod_on, &delay_on, &rev_on};
#define FX_TYPE_VIEWS                                      /* v77: the effect blocks' Type rows (fxtypes.h) */
static const struct ui_param *od_variant(uint8_t *n), *mod_variant(uint8_t *n), *dly_variant(uint8_t *n),
                             *rev_variant(uint8_t *n);
#include "levels.h"                                        /* #98: Normalize (each NAM model's level) */
#include "blocks.h"

/* DSP interrupt, one block: the chain to both sides; USB: the chain before the master level goes to the computer
 * (mono on both channels, like stock), the computer's playback is mixed in, scaled by the master level.
 * Build 77: Settings > Audio > Output: Stereo (out_st): the chain's left and right to the outputs (dsp_params
 * out_stereo, os_dsp.h), USB's Processed too (rec_tap, rec_tap_r); Both: their mix left, dry right. The looper
 * records the mix and plays to both. Mono: as before. */
static float rec_tap[AUDIO_BLOCK_MAX], usb_l[AUDIO_BLOCK_MAX], usb_r[AUDIO_BLOCK_MAX];
static float rec_tap_r[AUDIO_BLOCK_MAX];
static float tin[AUDIO_BLOCK_MAX], rec_l[AUDIO_BLOCK_MAX], rec_r[AUDIO_BLOCK_MAX];
static float usb_level, bt_level;
/* The module's line level: a -20 dB tone at full volume arrives at -28 dB, so +6 dB brings a phone near USB's level */
#define BT_GAIN 2.0f
static volatile int bt_audio;                              /* v48c: Bluetooth audio mixed in (module ready, setting on) */
static volatile float in_gain = 1, rec_gain = 1, play_gain = 1, monitor = 1;   /* Settings (prefs_apply) */
static volatile float in_flat = 1;                       /* build 157: Input De-emphasis (prefs_apply) */
static float in_flat_buf[AUDIO_BLOCK_MAX], in_flat_z, in_flat_w = 1;
static volatile int rec_src;
static volatile int out_st;                                /* build 77: the output is stereo (prefs_apply) */
static volatile float s_play_knob, s_wrap;
/* ---- tuner (v39): both footswitches. The outputs crossfade (TUN_FADE_S) from the chain to the dry input at the master
 * level (or to silence: Settings > Tuner > Output), while the chain's input fades out; once there, the chain rests
 * (dsp_process is not called: the main loop gets the CPU for the tuner) and tun_idle says so. On the way out the main
 * loop first clears the chain's tails (dsp_reset, while it rests), then the crossfade runs back. */
#define TUN_FADE_S 0.012f
static volatile int tun_req;                               /* main loop: the tuner is up */
static volatile int tun_idle;                              /* interrupt: fully in the tuner, the chain resting */
static volatile float s_tun_out = 0;                       /* Settings > Tuner > Output: 0 the dry signal, 1 muted */
static float s_tun, s_tun_g;                               /* interrupt: the crossfade (0 chain .. 1 tuner), the dry's gain */
/* ---- looper (v45, dsp/looper.h): two 14 MB int16 buffers in the SDRAM (app.ld .looper): 152 s of loop, one level of
 * undo. Before the effects (Settings > Looper > Position) it records the input and plays into the chain; after them it
 * records the chain's output without the master level (so the loop follows the knob) and plays at the master level. */
#define LOOP_CAP 0x637000u                                 /* samples a buffer (12.4 MB: 135 s; build 140: 4096 less: the ring; v58: 2 MB went to the
                                                              extra delays' lines; v75: the effect modules' RAM, 4 MB,
                                                              before it (fxmods.h), those lines in it) */
#define LOOP_BK  0x10000u                                  /* an overdub's first 1.37 s, kept for its undo */
__attribute__((section(".looper"))) static int16_t loop_mem[2][LOOP_CAP];
__attribute__((section(".looper"))) static int16_t loop_bk[LOOP_BK];
__attribute__((section(".looper"))) static int16_t loop_pre[LOOP_PRE];   /* build 140: the loop point's ring */
static uint8_t loop_peak[240];                             /* build 140: the loop's waveform (looper_peaks) */
static uint32_t loop_peak_at;
static uint16_t loop_peak_gen;
static uint32_t loop_load_len;                             /* build 140: loopload's samples (0: no load going on) */
static struct looper LP;
static OCRAM_BUF float loop_in[AUDIO_BLOCK_MAX], loop_out[AUDIO_BLOCK_MAX];   /* (DTCM is full: the stack margin) */
static volatile float s_loop_pos = 0, s_loop_after = 0, s_loop_level = 0;
/* build 140: Stop (Immediate, Fade out, End of loop), Sync to the drums, Record starts (On press, When you play),
 * Overdub decay (loop_decay_tab), Undo (Several levels, Last layer only: as before); and, not saved: Half speed,
 * Reverse */
static volatile float s_loop_stop = 0, s_loop_sync = 0, s_loop_auto = 0, s_loop_decay = 0, s_loop_undo = 0;
static volatile float s_loop_half = 0, s_loop_rev = 0;
static const float loop_decay_tab[] = {1.0f, 0.891f, 0.794f, 0.708f, 0.501f};   /* Off, -1, -2, -3, -6 dB a lap */
#define LOOP_THRESH 0.0316f                                /* Record starts: When you play: -30 dBFS */
static volatile float s_dr_pat = 1, s_dr_bpm = 100, s_dr_level = -6, s_dr_tap = 1, s_dr_via = 0;   /* v51: Drums */
/* v52: the button pairs open the Looper / Drums page (1; 0: they just switch, as v46 / v51); the pages' On / Off */
static volatile float s_loop_page = 1, s_dr_page = 1, s_loop_on = 0, s_dr_run = 0;
/* v52b: Looper mode (the footswitches) 0 only while its page shows: leaving the page goes back to the mode before;
 * 1 until switched off (v52) */
static volatile float s_loop_keep = 0;
/* v55: assignable MIDI CCs (ccmap.h): the "volume" target (x the master knob, for the chain; 1 at power-on) */
static volatile float cc_vol = 1.0f;
static volatile float exp_vol = 1.0f;                       /* v60: the expression pedal (expr.h): x the level */
/* build 92 (#19): the Mixer's Guitar (setting mix_gtr, dB; its bottom, -40, is Off): the chain's output to the outputs,
 * after the looper took its input (so a loop records as before) and apart from USB's Processed */
static volatile float gtr_gain = 1.0f;                      /* (prefs_apply) */
static float s_gtr = 1.0f;                                  /* interrupt: the gain in use, gliding (~10 ms) */
/* build 92: level meters (Settings > Display > Level meters; meters_poll, below). While on, the interrupt raises
 * mtr_pk[] to its peaks: the DSP's (dsp_params meter: each instance's input and output, the chain's output with This
 * preset), then the input after its trim, playback (USB and Bluetooth, at the Playback level), the loop and the drums
 * at their levels; all before the master knob. The main loop reads and zeroes them. */
static volatile int mtr_on;
#define MTR_IN    DSP_METERS
#define MTR_PLAY  (DSP_METERS + 1)
#define MTR_LOOP  (DSP_METERS + 2)
#define MTR_DRUMS (DSP_METERS + 3)
#define MTR_PK    (DSP_METERS + 4)
static float mtr_pk[MTR_PK] OCRAM_BUF;                      /* (not zeroed at start: meters_poll does it first) */
static float pk_of(const float *x, int n, float m)
{
    for (int i = 0; i < n; i++) m = __builtin_fmaxf(m, __builtin_fabsf(x[i]));
    return m;
}
static void mtr_up(int i, float v) { if (v > mtr_pk[i]) mtr_pk[i] = v; }
#define RES_XIP     0x600C0000u                        /* the resource area in flash, read and run in place (app.ld RES) */
#define RES_XIP_LEN 0x40000u
#define SDRAM_CC __attribute__((section(".tuner.cc"), aligned(4)))   /* the CC map's tables: not zeroed (ccmap.h) */
#define CC_G 32                                             /* entries: the global map, a preset's */
#define CC_P 8
struct ccent { uint8_t cc, lo, hi, ch; int16_t t; };        /* t: the target (ccmap.h), -1: none; ch: 1..16, 0 the
                                                              receive channel (build 104) */
#define EXP_CC 128                                          /* v60: the expression pedal's slots A / B as CCs 128 / 129 */
static int ccg_dirty;                                       /* the global map changed: save the settings */
/* v54: opening the page by its button pair also starts it (1, as v52 / v53; 0: just the page, the pair again starts it) */
static volatile float s_loop_start = 0, s_dr_start = 0;
static volatile float loop_gain = 1.0f;
static int loop_do(int cmd);
/* v51: the drum machine (dsp/drums.c): mixed into the outputs (not the looper, not USB recording), at its level x the
 * master knob (muted with the output while tuning) */
static struct drums DR OCRAM_BUF;
static OCRAM_BUF float dr_out[AUDIO_BLOCK_MAX];
static volatile float dr_gain = 0.5f;
static int dr_on;                                          /* the main loop's view: started (DR.run follows a block later) */
static volatile int loop_dr_follow;                        /* build 140: Sync: the loop stopped the drums (its start: back) */
/* v58: the overload guard (Settings > Chain): a block switched on (or added on) while the DSP load just measured, plus
 * what it costs, would pass OVL_LIMIT is kept off, and the main loop says which (chain.h). Costs: % of the block time
 * by kind and type, measured on the pedal (v59h, USB `prof`: each block's share of the worst block, so already on the
 * high side; analysis/free-chain.md); copies run a little slower, the extra reverb (its arena in SDRAM) about twice as
 * slow. A preset change is not guarded: the preset ran when it was saved, and the costs' sum is above its real load. */
#define OVL_LIMIT ((float)ovl_lim_tab[(unsigned)(s_ovl_lim + 0.5f) % 6u])   /* build 101: Settings > Chain > Overload guard: limit */
static int ovl_t(float v, int n) { int t = (int)(v + 0.5f); return t >= 0 && t < n ? t : 0; }
/* An installed module's cost, by instance (0: none, a factory type: the tables below). The main loop sets it from the
 * module file's own measured cost (tools/osfx.py: instructions per block; OVL_INSTR_PCT of them are about 1 % of the
 * DSP, on the high side), fxtypes.h tv_sync. Before (issue #34), an installed module was costed as its kind's first
 * factory type, so a heavy one passed the guard and the DSP could take nearly all of the CPU. */
#define OVL_INSTR_PCT 2000.0f
/* build 139: the second Amp and Cab run from OCRAM, not DTCM: their cost against the first's (measured on the pedal) */
#define OVL_X_AMP 1.3f
#define OVL_X_CAB 1.3f
static volatile float ovl_mcost[NINST];
static float ovl_cost(int inst)                            /* (the audio interrupt: its tables ITCM_RO) */
{
    if (ovl_mcost[inst] > 0.0f) return ovl_mcost[inst];
    static const float ITCM_RO od[10] = {10.4f, 2.4f, 2.4f, 10.4f, 10.4f, 10.4f, 10.4f, 10.4f, 10.4f, 10.4f};
    static const float ITCM_RO eq[3] = {0.7f, 0.6f, 1.0f};
    static const float ITCM_RO mod[9] = {0.9f, 0.6f, 0.8f, 1.4f, 1.7f, 0.7f, 1.1f, 0.8f, 2.0f};
    static const float ITCM_RO dly[5] = {0.7f, 1.6f, 1.8f, 0.8f, 1.7f};
    static const float ITCM_RO rev[5] = {3.1f, 6.4f, 5.1f, 2.7f, 6.1f}, ITCM_RO rev_x[5] = {6.5f, 9.7f, 11.6f, 3.5f, 12.6f};
    int x = inst - DSP_X0;
    float tv = x < 0 ? 0.0f : x_type[x];
    switch (DSP_KIND(inst)) {
    case 0: return 0.6f;
    case 1: return od[ovl_t(x < 0 ? od_type : tv, 10)] * (x < 0 ? 1.0f : 1.12f);
    case 2: return ((x < 0 ? amp_light_run : amp2_light_run) > 0.5f ? 14.0f : 48.0f) * (x < 0 ? 1.0f : OVL_X_AMP);
                                                           /* (the NAM engine runs every model's A2-Lite: one cost;
                                                              v73: Light; build 139: the second Amp, its memory in
                                                              OCRAM) */
    case 3: { uint32_t u = ir_used_at(x >= 0); return (6.0f + 14.0f * (float)(u ? u : IR_MAX) / (float)IR_MAX) *
                                                      (x < 0 ? 1.0f : OVL_X_CAB); }   /* (v73: its Length; none
                                                              loaded: as full; build 139: the second Cab) */
    case 4: return eq[ovl_t(x < 0 ? eq_type : tv, 3)] * (x < 0 ? 1.0f : 1.2f);
    case 5: return mod[ovl_t(x < 0 ? mod_type : tv, 9)] * (x < 0 ? 1.0f : 1.4f);
    case 6: return dly[ovl_t(x < 0 ? delay_type : tv, 5)] * (x < 0 ? 1.0f : 1.1f);
    case 8: return 1.0f;                                   /* v60e: the Wah */
    case 9: return 0.4f;                                   /* build 83: the Split (two copies, the Merge) */
    default: return x < 0 ? rev[ovl_t(rev_type, 5)] : rev_x[ovl_t(tv, 5)];
    }
}
__attribute__((noipa)) static void ovl_guard(int cn)       /* (the audio interrupt, before the chain runs) */
{
    static uint32_t prev;
    uint32_t eff = 0;
    for (int k = 0; k < cn; k++) {
        int b = chain_list[k];
        float on = b < DSP_BLOCKS ? *base_on[b] : x_on[b - DSP_BLOCKS];
        if (on > 0.5f) eff |= 1u << b;
    }
    uint32_t up = eff & ~prev;
    if (preset_cut) up = 0;                                 /* v59h: a preset change (its first block): not guarded */
    if (up && s_ovl_guard > 0.5f) {
        float load = (float)ovl_load10 * 0.1f + ovl_pend[0] + ovl_pend[1];
        for (int b = 0; b < NINST; b++) if ((prev & ~eff) >> b & 1u) load -= ovl_cost(b);   /* (going off now) */
        for (int k = 0; k < cn; k++) {
            int b = chain_list[k];
            if (!(up >> b & 1u)) continue;
            float c = ovl_cost(b);
            if (load + c > OVL_LIMIT) {
                if (b < DSP_BLOCKS) *base_on[b] = 0.0f; else x_on[b - DSP_BLOCKS] = 0.0f;
                eff &= ~(1u << b);
                ovl_veto = b + 1; ovl_veto_pct = (int)(load + c + 0.5f);
            } else { load += c; ovl_pend[1] += c; }
        }
    }
    prev = eff;
}

/* build 157: the input circuit lifts the treble (a first-order shelf, about 1.3 to 3.4 kHz, +8 dB, measured on the
   Lite and the full Dual Stomp); stock takes it out. This is its inverse (unity in the bass), fitted to both
   pedals' sweeps. Off: the input as it arrives (builds before 157); a switch glides over 10 ms. */
static const float *flat_input(const float *in, int n)
{
    const float b0 = 0.442759003f, b1 = -0.284311511f, a1 = -0.841552508f;
    float z = in_flat_z, w0 = in_flat_w, t = in_flat, d = t - w0, st = (float)n / 480.0f;
    float w1 = d > st ? w0 + st : d < -st ? w0 - st : t, inv = 1.0f / (float)n;
    in_flat_w = w1;
    for (int i = 0; i < n; i++) {                          /* (runs either way: no click when it comes on) */
        float x = in[i], y = b0 * x + z;
        z = b1 * x - a1 * y;
        float w = w0 + (w1 - w0) * (float)(i + 1) * inv;
        in_flat_buf[i] = x + w * (y - x);
    }
    in_flat_z = z;
    return w0 == 0.0f && w1 == 0.0f ? in : in_flat_buf;
}

static void proc(const float *in, float *out_l, float *out_r, int n)
{
    in = flat_input(in, n);
    int loop_pre = s_loop_pos > 0.5f, two = out_st;
    const float *dry = in;                                 /* the input as it arrives (USB: Record dry) */
    float x0 = s_tun, st = (float)n / (48000.0f * TUN_FADE_S), x1 = tun_req ? x0 + st : x0 - st;
    x1 = x1 < 0.0f ? 0.0f : x1 > 1.0f ? 1.0f : x1;
    s_tun = x1;
    if (tun_req || x0 > 0.0f) tuner_feed(dry, n);
    float kn = level < 0 ? 0 : level > 1 ? 1 : level, tg = s_tun_out > 0.5f ? 0.0f : 1.0f;
    int mo = mtr_on;
    if (mo) mtr_up(MTR_IN, pk_of(dry, n, 0.0f) * in_gain);   /* build 92 (after the input trim) */
    float g0 = s_tun_g, g1 = g0 + (kn * tg - g0) * ((float)n / (48000.0f * 0.010f)), inv = 1.0f / (float)n;
    s_tun_g = g1;
    if (x0 >= 1.0f && x1 >= 1.0f) {                        /* the tuner alone: the chain rests */
        tun_idle = 1;
        for (int i = 0; i < n; i++) { out_l[i] = dry[i] * (g0 + (g1 - g0) * (float)(i + 1) * inv); rec_tap[i] = dry[i] * tg; }
        if (two) for (int i = 0; i < n; i++) { out_r[i] = out_l[i]; rec_tap_r[i] = rec_tap[i]; }
        if (loop_pre) looper_process(&LP, dry, loop_out, n);   /* (its time runs on; the chain rests: not heard) */
    } else {
        tun_idle = 0;
        if (in_gain != 1.0f || x0 > 0.0f || x1 > 0.0f) {   /* input trim; the chain's input fading for the tuner */
            for (int i = 0; i < n; i++) tin[i] = in[i] * in_gain * (1.0f - (x0 + (x1 - x0) * (float)(i + 1) * inv));
            in = tin;
        }
        if (loop_pre) {                                    /* the looper before the chain: records the input, plays in */
            looper_process(&LP, in, loop_out, n);
            float lg = loop_gain;
            if (mo) mtr_up(MTR_LOOP, pk_of(loop_out, n, 0.0f) * lg);
            for (int i = 0; i < n; i++) tin[i] = in[i] + loop_out[i] * lg;
            in = tin;
        }
        ovl_guard(chain_len);                              /* v58: (before the switches are read) */
        struct dsp_params p = {                            /* (the types and their knobs, the chain: below; the fields
                                                              unused since v34: 0) */
            .gate_on = gate_on, .gate_thresh_db = gate_thr, .drive_on = drive_on, .drive = drive, .tone = tone, .mix = mix,
            .amp_on = amp_on, .amp_in_db = amp_in, .amp_out_db = amp_out + amp_norm_db, .amp_light = amp_light_run,
            .cab_on = cab_on, .cab_level_db = cab_level, .cab_lcut = cab_lcut, .cab_hcut = cab_hcut,
            .delay_on = delay_on, .delay_ms = delay_time, .eq_on = eq_on, .mod_on = mod_on, .rev_on = rev_on,
            .od_type = od_type, .level = level * cc_vol * exp_vol, .tap = rec_tap,
            .out_stereo = two ? 1.0f : 0.0f, .out_r = two ? out_r : 0, .tap_r = two ? rec_tap_r : 0,
            .tails = (uint8_t)(s_tails + 0.5f), .vol_db = p_vol, .meter = mo ? mtr_pk : 0,   /* (build 92: the preset's
                                                              volume, the meters) */
        };
        for (int b = 0; b < 4; b++)                        /* v77: installed modules' knobs on the main blocks */
            for (int j = 0; j < OSFX_MAX_KNOBS; j++) p.mk[b][j] = mk[b][j];
        if (preset_cut) { p.cut = 1; preset_cut = 0; }     /* v59e: the first block after a preset change */
        for (int k = 0; k < DSP_BLOCKS; k++) p.order[k] = (int8_t)k;
        int cn = chain_len;                                /* v58: the chain as a list (fixed: the eight) */
        p.chain_n = (int8_t)(cn ? cn : -1);
        for (int k = 0; k < cn; k++) p.chain[k] = chain_list[k];
        for (int b = 0; b < NINST; b++) { p.row[b] = (int8_t)(chain_row[b] + 0.5f); p.st_mono[b] = (int8_t)(st_mono[b] > 0.5f); }
        for (int i = 0; i < DSP_NX; i++) {
            p.x[i].on = x_on[i]; p.x[i].type = x_type[i];
            for (int j = 0; j < DSP_XK; j++) p.x[i].k[j] = xk[i][j];
        }
        p.x[DSP_AMP2].k[1] += amp2_norm_db;                /* build 139: the second Amp's level match and engine */
        p.x[DSP_AMP2].k[2] = amp2_light_run;
        int t = (int)(od_type + 0.5f);
        if (t < 0 || t >= OD_TYPES) t = 0;
        for (int k = 0; k < 4; k++) p.od_k[k] = od_k[t][k];
        int et = eq_t();
        p.eq_type = (float)et;
        eq_knobs(et, p.eq_k);
        p.geq_on = geq_on;
        for (int k = 0; k < EQ_K; k++) p.geq_k[k] = geq[k];
        int mt = (int)(mod_type + 0.5f), dt = (int)(delay_type + 0.5f), rt = (int)(rev_type + 0.5f);
        mt = mt < 0 || mt >= MOD_N ? 0 : mt; dt = dt < 0 || dt >= DLY_N ? 0 : dt; rt = rt < 0 || rt >= REV_N ? 0 : rt;
        p.mod_type = (float)mt; p.delay_type = (float)dt; p.rev_type = (float)rt;
        if (mod_type >= (float)OSFX_NUM_BASE) p.mod_type = mod_type;    /* v77: an installed module (its number) */
        if (delay_type >= (float)OSFX_NUM_BASE) p.delay_type = delay_type;
        if (rev_type >= (float)OSFX_NUM_BASE) p.rev_type = rev_type;
        for (int k = 0; k < 5; k++) p.mod_k[k] = mod_kv[mt][k];
        for (int k = 0; k < 4; k++) { p.delay_k[k] = dly_kv[dt][k]; p.rev_k[k] = rev_kv[rt][k]; }
        dsp_process(in, out_l, n, &p);
        if (x0 > 0.0f || x1 > 0.0f)                        /* crossfading with the tuner's output */
            for (int i = 0; i < n; i++) {
                float x = x0 + (x1 - x0) * (float)(i + 1) * inv, g = g0 + (g1 - g0) * (float)(i + 1) * inv;
                out_l[i] = out_l[i] * (1.0f - x) + dry[i] * g * x;
                rec_tap[i] = rec_tap[i] * (1.0f - x) + dry[i] * tg * x;
                if (two) {
                    out_r[i] = out_r[i] * (1.0f - x) + dry[i] * g * x;
                    rec_tap_r[i] = rec_tap_r[i] * (1.0f - x) + dry[i] * tg * x;
                }
            }
    }
    if (!loop_pre) {                                       /* the looper after the chain (stereo: records the mix) */
        float k = kn > 0.05f ? kn : 0.05f, ik = 1.0f / k;
        if (two) for (int i = 0; i < n; i++) loop_in[i] = 0.5f * (out_l[i] + out_r[i]) * ik;
        else for (int i = 0; i < n; i++) loop_in[i] = out_l[i] * ik;
        looper_process(&LP, loop_in, loop_out, n);
        if (mo) mtr_up(MTR_LOOP, pk_of(loop_out, n, 0.0f) * loop_gain);
    }
    {                                                      /* build 92: the Mixer's Guitar, gliding (1: as before) */
        float a0 = s_gtr, a1 = a0 + (gtr_gain - a0) * ((float)n / ((float)n + 480.0f));
        if (a1 - gtr_gain < 1e-5f && gtr_gain - a1 < 1e-5f) a1 = gtr_gain;
        s_gtr = a1;
        if (a0 != 1.0f || a1 != 1.0f)
            for (int i = 0; i < n; i++) {
                float g = a0 + (a1 - a0) * (float)(i + 1) * inv;
                out_l[i] *= g;
                if (two) out_r[i] *= g;
            }
    }
    if (!loop_pre) {
        float lg = loop_gain * kn;
        for (int i = 0; i < n; i++) out_l[i] += loop_out[i] * lg;
        if (two) for (int i = 0; i < n; i++) out_r[i] += loop_out[i] * lg;
    }
    /* v51: the master knob; build 91: muted only while the tuner is open and muted (x1: its crossfade; before, g1 made
     * them silent all the time with Output while tuning: Mute) */
    DR.level = dr_gain * kn * (1.0f - x1 * (1.0f - tg));
    if (LP.ev_irq) {                                       /* build 140: Sync to drums: they start with the loop's top */
        uint32_t e = LP.ev_irq;                            /* and stop with it (here: on the sample) */
        LP.ev_irq = 0;
        if (s_loop_sync > 0.5f && dr_on) { if (e & LOOP_EV_STOP) DR.cmd = 2; else if (e & LOOP_EV_START) DR.cmd = 1; }
        else if (s_loop_sync > 0.5f && (e & LOOP_EV_START) && loop_dr_follow) DR.cmd = 1;
    }
    drums_process(&DR, dr_out, n);
    if (mo && g1 > 1e-3f) mtr_up(MTR_DRUMS, pk_of(dr_out, n, 0.0f) / g1);   /* (build 92: at their level, not the knob's) */
    const float *rl = rec_src == 1 ? dry : rec_tap, *rr = rec_src == 0 ? rec_tap : dry;   /* processed / dry / both */
    float rg = rec_gain;
    if (two && rec_src == 0) rr = rec_tap_r;               /* stereo: Processed is both sides */
    for (int i = 0; i < n; i++) { rec_l[i] = rl[i] * rg; rec_r[i] = rr[i] * rg; }
    if (two && rec_src == 2)                               /* stereo, Both: their mix left, dry right */
        for (int i = 0; i < n; i++) rec_l[i] = 0.5f * (rec_tap[i] + rec_tap_r[i]) * rg;
    usb_audio_record(rec_l, rec_r, n);
    usb_audio_play(usb_l, usb_r, n);
    float u0 = usb_level, u1 = (s_play_knob > 0.5f ? kn : 1.0f) * play_gain, du = (u1 - u0) / (float)n, mon = monitor;
    float b0 = bt_level, b1 = bt_audio ? u1 * BT_GAIN : 0.0f, db = (b1 - b0) / (float)n;   /* v48c: as USB playback */
    const float *bl, *br;
    audio_aux(&bl, &br);
    if (mo) {                                              /* build 92: playback at its level (not the knob's) */
        float pu = pk_of(usb_r, n, pk_of(usb_l, n, 0.0f)) * play_gain;
        if (bt_audio) pu = __builtin_fmaxf(pu, pk_of(br, n, pk_of(bl, n, 0.0f)) * play_gain * BT_GAIN);
        mtr_up(MTR_PLAY, pu);
    }
    for (int i = 0; i < n; i++) {
        float g = u0 + du * (float)(i + 1), gb = b0 + db * (float)(i + 1), x = out_l[i] * mon + dr_out[i];
        float xr = two ? out_r[i] * mon + dr_out[i] : x;
        out_l[i] = x + usb_l[i] * g + bl[i] * gb;
        out_r[i] = xr + usb_r[i] * g + br[i] * gb;
    }
    usb_level = u1;
    bt_level = b1;
}

/* ---- edit knob: the stock firmware's decoder, polled from the DSP interrupt ------------------
 * A going low arms and records B; A going high again emits a step if B changed meanwhile. */
static volatile int32_t enc_steps;
static volatile uint32_t enc_raw[2];
static uint8_t enc_state;
static uint32_t enc_a = ENC_A, enc_b = ENC_B;                    /* (v61: the Tiny Stomp's are others, tiny_setup) */
static void enc_tick(void)
{
    uint32_t dr = GPIO_DR(ENC_PORT);
    int a = (dr >> enc_a) & 1, b = (dr >> enc_b) & 1;
    if (!(enc_state & 1)) {
        if (!a) enc_state = (uint8_t)(1 | (b << 1));            /* armed, B recorded */
    } else if (a) {
        int was_b = (enc_state >> 1) & 1;
        enc_state = 0;
        /* direction confirmed on hardware 2026-12-06: stock event 2 = clockwise */
        if (was_b && !b) { enc_steps++; enc_raw[1]++; }         /* stock event 2: clockwise */
        else if (!was_b && b) { enc_steps--; enc_raw[0]++; }    /* stock event 1: counter-clockwise */
    }
}

/* ---- buttons, debounced in the DSP interrupt too (v35) ---------------------------------------
 * Every button is read each audio block (0.67 ms) and changes state once it has read the same BT_STABLE times in
 * a row (4 ms); every press is counted, with its time, and the main loop takes the presses whenever it gets to
 * them. (Before v35 the main loop read the buttons every 10 ms and wanted two equal reads: a press shorter than a
 * long redraw could be missed, so a button sometimes had to be pressed twice.) */
enum { BT_FL, BT_FR, BT_EDIT, BT_HOME, BT_SYS, BT_SAVE, BT_GEQ, BT_MOD0 };
#define NBTN (BT_MOD0 + (int)NMOD)
#define BT_STABLE 6
static struct { uint32_t port, bit; } bt_pin[BT_MOD0] = {     /* (v61: tiny_setup changes them on the Tiny Stomp) */
    {FS_LEFT_PORT, FS_LEFT_BIT}, {FS_RIGHT_PORT, FS_RIGHT_BIT}, {KEY_EDIT_PORT, KEY_EDIT_BIT},
    {KEY_HOME_PORT, KEY_HOME_BIT}, {KEY_SYS_PORT, KEY_SYS_BIT}, {KEY_SAVE_PORT, KEY_SAVE_BIT}, {KEY_GEQ_PORT, KEY_GEQ_BIT}};
static volatile uint32_t bt_down = (1u << NBTN) - 1u;  /* held (debounced); "held" at start: a press needs a release first */
static uint32_t bt_used = (1u << NBTN) - 1u;          /* v61: the buttons this pedal has; the others read as released */
static volatile uint8_t bt_presses[NBTN];             /* presses counted (wrapping) */
static volatile uint32_t bt_press_cyc[NBTN];          /* DWT_CYCCNT at the last press */
static volatile uint32_t bt_ticks;
static uint8_t bt_cnt[NBTN], bt_seen[NBTN];
static void bt_sample(void)
{
    uint32_t dr[3] = {GPIO_DR(GPIO1_BASE), GPIO_DR(GPIO2_BASE), GPIO_DR(GPIO3_BASE)}, down = bt_down;
    for (int i = 0; i < NBTN; i++) {
        uint32_t port = i < BT_MOD0 ? bt_pin[i].port : mod_btn[i - BT_MOD0].port;
        uint32_t bit = i < BT_MOD0 ? bt_pin[i].bit : mod_btn[i - BT_MOD0].bit, k = (port - GPIO1_BASE) >> 14;
        uint32_t lvl = (k < 3 ? dr[k] : GPIO_DR(port)) >> bit & 1u;
        uint32_t now = (bt_used >> i & 1u) && !lvl, was = down >> i & 1u;
        if (now == was) { bt_cnt[i] = 0; continue; }
        if (++bt_cnt[i] < BT_STABLE) continue;
        bt_cnt[i] = 0;
        down ^= 1u << i;
        if (now) { bt_press_cyc[i] = DWT_CYCCNT; bt_presses[i]++; }
    }
    bt_down = down;
    bt_ticks++;
}
static void lights_tick(void);                             /* v57: lights.h (the footswitch lights' PWM) */
static int lights_ready;                                   /* (lights_init done: the interrupt may drive them) */
static void input_tick(void) { enc_tick(); bt_sample(); ble_tick(); if (lights_ready) lights_tick(); }
static int bt_take(int i)                             /* presses since the last call (at most 4) */
{
    uint8_t c = bt_presses[i];
    int n = (uint8_t)(c - bt_seen[i]);
    bt_seen[i] = c;
    return n > 4 ? 4 : n;
}
static uint32_t bt_ms(int i, uint32_t now_ms)          /* when button i was last pressed, on the main loop's clock */
{
    return now_ms - (DWT_CYCCNT - bt_press_cyc[i]) / CYCLES_PER_MS;
}

/* ---- helpers --------------------------------------------------------------------------------- */
static char *put(char *o, const char *s) { return ui_put(o, s); }   /* (ui.c's: one copy in the image) */

/* v66: `n` bytes (at most 1536, a multiple of 3 but for the last piece) as base64 into `buf`, then out ('fb', 'flashread') */
static void b64_out(char *buf, const uint8_t *src, uint32_t n)
{
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *o = buf;
    for (uint32_t k = 0; k < n; k += 3) {
        uint32_t v = (uint32_t)src[k] << 16 | (k + 1 < n ? (uint32_t)src[k + 1] << 8 : 0u) | (k + 2 < n ? src[k + 2] : 0u);
        *o++ = b64[v >> 18]; *o++ = b64[v >> 12 & 63];
        *o++ = k + 1 < n ? b64[v >> 6 & 63] : '='; *o++ = k + 2 < n ? b64[v & 63] : '=';
    }
    *o = 0;
    out_write(buf);
}

/* CRC-32 (IEEE) that continues: start with 0xFFFFFFFF, finish with ~ */
static uint32_t crc_more(uint32_t c, const uint8_t *p, uint32_t n)
{
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1u)); }
    return c;
}
static char *fmt_u(char *o, uint32_t v) { return ui_put_u(o, v); }
static char *fmt_fix(char *o, int32_t v, int dec)
{
    if (v < 0) { *o++ = '-'; v = -v; }
    int32_t p = 1;
    for (int i = 0; i < dec; i++) p *= 10;
    o = fmt_u(o, (uint32_t)(v / p));
    if (dec) {
        *o++ = '.';
        int32_t f = v % p;
        for (int i = dec - 1; i >= 0; i--) { int32_t q = 1; for (int k = 0; k < i; k++) q *= 10; *o++ = (char)('0' + f / q % 10); }
    }
    *o = 0;
    return o;
}
/* a key's value in thousandths; from a million on (colours, v77 installed modules' numbers: past int32 in
 * thousandths) whole, ".000" */
static char *fmt_val(char *o, float v)
{
    if (v >= 1e6f || v <= -1e6f) {                          /* (from 2^23 on a float is whole: + 0.5 would round up) */
        if (v < 0) { *o++ = '-'; v = -v; }
        return put(fmt_u(o, (uint32_t)(v < 8388608.0f ? v + 0.5f : v)), ".000");
    }
    return fmt_fix(o, (int32_t)(v * 1000.0f + (v < 0 ? -0.5f : 0.5f)), 3);
}
static char *fmt_hex(char *o, uint32_t v)
{
    for (int i = 7; i >= 0; i--) { uint32_t n = (v >> (4 * i)) & 0xF; *o++ = (char)(n < 10 ? '0' + n : 'a' + n - 10); }
    *o = 0;
    return o;
}
static const char *parse_u(const char *s, uint32_t *out)   /* v77: decimal digits (all of a u32) -> past them */
{
    uint32_t v = 0;
    for (; *s >= '0' && *s <= '9'; s++) v = v * 10u + (uint32_t)(*s - '0');
    *out = v;
    return s;
}
static char *put_pct(char *o, const char *s)              /* v77: s, any byte outside A-Za-z0-9._- as %XX */
{
    for (; *s; s++) {
        char ch = *s;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' ||
            ch == '-') *o++ = ch;
        else { *o++ = '%'; *o++ = "0123456789ABCDEF"[(uint8_t)ch >> 4]; *o++ = "0123456789ABCDEF"[ch & 15]; }
    }
    *o = 0;
    return o;
}
static int parse_float(const char *s, float *out)
{
    float v = 0, frac = 0.1f; int neg = 0, any = 0, dot = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; }
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') { any = 1; if (dot) { v += (float)(*s - '0') * frac; frac *= 0.1f; } else v = v * 10 + (float)(*s - '0'); }
        else if (*s == '.' && !dot) dot = 1;
        else break;
    }
    *out = neg ? -v : v;
    return any;
}
static const char *word(const char *s, const char *w)   /* s starts with word w? -> rest */
{
    while (*w) if (*s++ != *w++) return 0;
    return (*s == ' ' || *s == 0) ? s : 0;
}
static int db10(uint32_t p)
{
    static const uint8_t frac[8] = {0, 10, 19, 28, 35, 42, 49, 55};
    if (!p) return -999;
    int bits = 31 - __builtin_clz(p);
    int k = bits >= 3 ? (p >> (bits - 3)) & 7 : 0;
    return (bits - 31) * 602 / 10 + frac[k];
}

/* od: the type a key belongs to (0: any): OD/FX 1..9, EQ 20 + type, Mod 30 + type, Delay 50 + type, Reverb 70 + type;
 * the status line shows only the selected types' keys */
static const struct { const char *key; volatile float *v; float lo, hi; uint8_t od; } keys[] = {
    {"gate", &gate_on, 0, 1, 0}, {"gate_thresh", &gate_thr, -80, -20, 0}, {"drive_on", &drive_on, 0, 1, 0},
    {"drive", &drive, 0, 1, 0}, {"tone", &tone, 0, 1, 0}, {"mix", &mix, 0, 1, 0}, {"amp", &amp_on, 0, 1, 0},
    {"amp_in", &amp_in, -24, 24, 0}, {"amp_out", &amp_out, -36, 12, 0}, {"amp_model", &amp_model, 0, M_COUNT - 1, 0},
    {"amp_mode", &amp_mode, 0, 1, 0}, {"cab_len", &cab_len, 0, CAB_LENS - 1, 0},                 /* v73 */
    {"cab", &cab_on, 0, 1, 0}, {"cab_ir", &cab_ir, 0, M_COUNT - 1, 0}, {"cab_level", &cab_level, -24, 12, 0},
    {"eq", &eq_on, 0, 1, 0}, {"eq_type", &eq_type, 0, EQ_TYPES - 1, 0},
    {"eq_lcut", &eq_par[0], 20, 1000, 20}, {"eq_bass", &eq_par[1], -15, 15, 20}, {"eq_bass_hz", &eq_par[2], 40, 500, 20},
    {"eq_lmid", &eq_par[3], -15, 15, 20}, {"eq_lmid_hz", &eq_par[4], 50, 1000, 20}, {"eq_lmid_q", &eq_par[5], 0.3f, 6, 20},
    {"eq_mid", &eq_par[6], -15, 15, 20}, {"eq_mid_hz", &eq_par[7], 150, 5000, 20}, {"eq_mid_q", &eq_par[8], 0.3f, 6, 20},
    {"eq_hmid", &eq_par[9], -15, 15, 20}, {"eq_hmid_hz", &eq_par[10], 800, 12000, 20}, {"eq_hmid_q", &eq_par[11], 0.3f, 6, 20},
    {"eq_treble", &eq_par[12], -15, 15, 20}, {"eq_treble_hz", &eq_par[13], 1000, 10000, 20},
    {"eq_hcut", &eq_par[14], 1000, 20000, 20}, {"eq_level", &eq_par[15], -12, 12, 20},
    {"eq6_100", &eq_g6[0], -12, 12, 21}, {"eq6_220", &eq_g6[1], -12, 12, 21}, {"eq6_500", &eq_g6[2], -12, 12, 21},
    {"eq6_1k2", &eq_g6[3], -12, 12, 21}, {"eq6_2k5", &eq_g6[4], -12, 12, 21}, {"eq6_6k4", &eq_g6[5], -12, 12, 21},
    {"eq6_level", &eq_g6[6], -12, 12, 21},
    {"eq10_31", &eq_g10[0], -12, 12, 22}, {"eq10_62", &eq_g10[1], -12, 12, 22}, {"eq10_125", &eq_g10[2], -12, 12, 22},
    {"eq10_250", &eq_g10[3], -12, 12, 22}, {"eq10_500", &eq_g10[4], -12, 12, 22}, {"eq10_1k", &eq_g10[5], -12, 12, 22},
    {"eq10_2k", &eq_g10[6], -12, 12, 22}, {"eq10_4k", &eq_g10[7], -12, 12, 22}, {"eq10_8k", &eq_g10[8], -12, 12, 22},
    {"eq10_16k", &eq_g10[9], -12, 12, 22}, {"eq10_level", &eq_g10[10], -12, 12, 22},
    {"mod", &mod_on, 0, 1, 0}, {"mod_type", &mod_type, 0, 8, 0},
    {"mod_rate", &mod_kv[0][0], 0.1f, 5, 30}, {"mod_depth", &mod_kv[0][1], 0, 1, 30}, {"mod_mix", &mod_kv[0][2], 0, 1, 30},
    {"vib_rate", &mod_kv[1][0], 0.2f, 10, 31}, {"vib_depth", &mod_kv[1][1], 0, 1, 31},
    {"flg_rate", &mod_kv[2][0], 0.05f, 5, 32}, {"flg_depth", &mod_kv[2][1], 0, 1, 32}, {"flg_fb", &mod_kv[2][2], 0, 0.95f, 32},
    {"flg_mix", &mod_kv[2][3], 0, 1, 32},
    {"pha_rate", &mod_kv[3][0], 0.05f, 5, 33}, {"pha_depth", &mod_kv[3][1], 0, 1, 33}, {"pha_fb", &mod_kv[3][2], 0, 0.9f, 33},
    {"pha_mix", &mod_kv[3][3], 0, 1, 33},
    {"vibe_rate", &mod_kv[4][0], 0.2f, 8, 34}, {"vibe_int", &mod_kv[4][1], 0, 1, 34}, {"vibe_mode", &mod_kv[4][2], 0, 1, 34},
    {"trem_rate", &mod_kv[5][0], 0.5f, 15, 35}, {"trem_depth", &mod_kv[5][1], 0, 1, 35}, {"trem_shape", &mod_kv[5][2], 0, 1, 35},
    {"rot_speed", &mod_kv[6][0], 0, 1, 36}, {"rot_depth", &mod_kv[6][1], 0, 1, 36}, {"rot_mix", &mod_kv[6][2], 0, 1, 36},
    {"env_sens", &mod_kv[7][0], 0, 1, 37}, {"env_range", &mod_kv[7][1], 0, 1, 37}, {"env_q", &mod_kv[7][2], 0, 1, 37},
    {"env_mode", &mod_kv[7][3], 0, 1, 37}, {"env_mix", &mod_kv[7][4], 0, 1, 37},
    {"det_cents", &mod_kv[8][0], 0, 30, 38}, {"det_mix", &mod_kv[8][1], 0, 1, 38},
    {"delay", &delay_on, 0, 1, 0},
    {"delay_ms", &delay_time, 20, 2000, 0}, {"delay_type", &delay_type, 0, 4, 0}, {"delay_note", &delay_note, 0, 4, 0},
    {"delay_sync", &delay_sync, 0, 1, 0},
    {"delay_fb", &dly_kv[0][0], 0, 0.95f, 50}, {"delay_mix", &dly_kv[0][1], 0, 1, 50},
    {"ana_fb", &dly_kv[1][0], 0, 1.05f, 51}, {"ana_mix", &dly_kv[1][1], 0, 1, 51}, {"ana_tone", &dly_kv[1][2], 0, 1, 51},
    {"tape_fb", &dly_kv[2][0], 0, 1.05f, 52}, {"tape_mix", &dly_kv[2][1], 0, 1, 52}, {"tape_wow", &dly_kv[2][2], 0, 1, 52},
    {"tape_age", &dly_kv[2][3], 0, 1, 52},
    {"dmod_fb", &dly_kv[3][0], 0, 0.95f, 53}, {"dmod_mix", &dly_kv[3][1], 0, 1, 53}, {"dmod_rate", &dly_kv[3][2], 0.1f, 3, 53},
    {"dmod_depth", &dly_kv[3][3], 0, 1, 53},
    {"rdly_fb", &dly_kv[4][0], 0, 0.95f, 54}, {"rdly_mix", &dly_kv[4][1], 0, 1, 54},
    {"rev", &rev_on, 0, 1, 0}, {"rev_type", &rev_type, 0, 4, 0},
    {"rev_decay", &rev_kv[0][0], 0, 1, 70}, {"rev_tone", &rev_kv[0][1], 0, 1, 70}, {"rev_mix", &rev_kv[0][2], 0, 1, 70},
    {"hall_decay", &rev_kv[1][0], 0, 1, 71}, {"hall_pre", &rev_kv[1][1], 0, 99, 71}, {"hall_tone", &rev_kv[1][2], 0, 1, 71},
    {"hall_mix", &rev_kv[1][3], 0, 1, 71},
    {"plate_decay", &rev_kv[2][0], 0, 1, 72}, {"plate_pre", &rev_kv[2][1], 0, 99, 72}, {"plate_tone", &rev_kv[2][2], 0, 1, 72},
    {"plate_mix", &rev_kv[2][3], 0, 1, 72},
    {"spr_decay", &rev_kv[3][0], 0, 1, 73}, {"spr_tone", &rev_kv[3][1], 0, 1, 73}, {"spr_mix", &rev_kv[3][2], 0, 1, 73},
    {"shim_decay", &rev_kv[4][0], 0, 1, 74}, {"shim_amt", &rev_kv[4][1], 0, 1, 74}, {"shim_tone", &rev_kv[4][2], 0, 1, 74},
    {"shim_mix", &rev_kv[4][3], 0, 1, 74},
    {"pos_gate", &chain_pos[0], -1, 11, 0}, {"pos_drive", &chain_pos[1], -1, 11, 0}, {"pos_amp", &chain_pos[2], -1, 11, 0},
    {"pos_cab", &chain_pos[3], -1, 11, 0}, {"pos_eq", &chain_pos[4], -1, 11, 0}, {"pos_mod", &chain_pos[5], -1, 11, 0},
    {"pos_delay", &chain_pos[6], -1, 11, 0}, {"pos_rev", &chain_pos[7], -1, 11, 0},
    /* v58: the free chain (-1: not in it), the copies' positions, then each copy's on, type and controls (od 100 + i:
     * reported only while it is in the chain) */
    {"chain_free", &chain_free, 0, 1, 0},
    {"pos_drive2", &chain_pos[8], -1, 11, 0}, {"pos_drive3", &chain_pos[9], -1, 11, 0}, {"pos_eq2", &chain_pos[10], -1, 11, 0},
    {"pos_eq3", &chain_pos[11], -1, 11, 0}, {"pos_mod2", &chain_pos[12], -1, 11, 0}, {"pos_mod3", &chain_pos[13], -1, 11, 0},
    {"pos_delay2", &chain_pos[14], -1, 11, 0}, {"pos_delay3", &chain_pos[15], -1, 11, 0}, {"pos_rev2", &chain_pos[16], -1, 11, 0},
    {"pos_wah", &chain_pos[WAH_I], -1, 11, 0},             /* v60e: the Wah block (its on, model and controls below) */
    {"pos_split", &chain_pos[SPLIT_I], -1, 11, 0},         /* build 83: the Split (its on and the Merge's levels, pans) */
#define XKEY(p, i, j) {p "_k" #j, &xk[i][j], -1e6f, 1e6f, 100 + i}
#define XHEAD(p, i, th) {p, &x_on[i], 0, 1, 100 + i}, {p "_type", &x_type[i], 0, th, 100 + i}
#define XK4(p, i) XKEY(p, i, 0), XKEY(p, i, 1), XKEY(p, i, 2), XKEY(p, i, 3)
    XHEAD("drive2", 0, 9), XK4("drive2", 0), XHEAD("drive3", 1, 9), XK4("drive3", 1),
    XHEAD("eq2", 2, 2), XK4("eq2", 2), XKEY("eq2", 2, 4), XKEY("eq2", 2, 5), XKEY("eq2", 2, 6), XKEY("eq2", 2, 7),
    XKEY("eq2", 2, 8), XKEY("eq2", 2, 9), XKEY("eq2", 2, 10), XKEY("eq2", 2, 11), XKEY("eq2", 2, 12), XKEY("eq2", 2, 13),
    XKEY("eq2", 2, 14), XKEY("eq2", 2, 15),
    XHEAD("eq3", 3, 2), XK4("eq3", 3), XKEY("eq3", 3, 4), XKEY("eq3", 3, 5), XKEY("eq3", 3, 6), XKEY("eq3", 3, 7),
    XKEY("eq3", 3, 8), XKEY("eq3", 3, 9), XKEY("eq3", 3, 10), XKEY("eq3", 3, 11), XKEY("eq3", 3, 12), XKEY("eq3", 3, 13),
    XKEY("eq3", 3, 14), XKEY("eq3", 3, 15),
    XHEAD("mod2", 4, 8), XK4("mod2", 4), XKEY("mod2", 4, 4), XHEAD("mod3", 5, 8), XK4("mod3", 5), XKEY("mod3", 5, 4),
    XHEAD("delay2", 6, 4), XK4("delay2", 6), XKEY("delay2", 6, 4), XKEY("delay2", 6, 5),
    XHEAD("delay3", 7, 4), XK4("delay3", 7), XKEY("delay3", 7, 4), XKEY("delay3", 7, 5),
    XHEAD("rev2", 8, 4), XK4("rev2", 8),
    XHEAD("wah", 9, DSP_WAH_MODELS - 1), {"wah_pos", &xk[9][0], 0, 1, 109}, {"wah_mix", &xk[9][1], 0, 1, 109},
    {"wah_level", &xk[9][2], -24, 12, 109},
    {"split", &x_on[DSP_SPLIT], 0, 1, 110}, {"split_lvl_a", &xk[DSP_SPLIT][0], -60, 12, 110},
    {"split_lvl_b", &xk[DSP_SPLIT][1], -60, 12, 110}, {"split_pan_a", &xk[DSP_SPLIT][2], -1, 1, 110},
    {"split_pan_b", &xk[DSP_SPLIT][3], -1, 1, 110},
    /* build 83: a block's row (od 200 + b: shown while it and the Split are in the chain), Stereo / Mono (180 + b) */
#define ROWK(n, b) {"row_" n, &chain_row[b], 0, 2, 200 + (b)}   /* (build 139: 200 + b, was 160) */
#define MONOK(n, b) {"mono_" n, &st_mono[b], 0, 1, 180 + (b)}
    ROWK("drive", 1), ROWK("eq", 4), ROWK("mod", 5), ROWK("delay", 6), ROWK("rev", 7), ROWK("drive2", 8),
    ROWK("drive3", 9), ROWK("eq2", 10), ROWK("eq3", 11), ROWK("mod2", 12), ROWK("mod3", 13), ROWK("delay2", 14),
    ROWK("delay3", 15), ROWK("rev2", 16), ROWK("wah", 17),
    MONOK("drive", 1), MONOK("mod", 5), MONOK("delay", 6), MONOK("rev", 7), MONOK("drive2", 8), MONOK("drive3", 9),
    MONOK("mod2", 12), MONOK("mod3", 13), MONOK("delay2", 14), MONOK("delay3", 15), MONOK("rev2", 16),
    {"od_type", &od_type, 0, 9, 0},
    {"redcomp_output", &od_k[1][0], 0, 1, 1}, {"redcomp_sens", &od_k[1][1], 0, 1, 1},
    {"rscomp_sustain", &od_k[2][0], 0, 1, 2}, {"rscomp_level", &od_k[2][1], 0, 1, 2},
    {"ydist_output", &od_k[3][0], 0, 1, 3}, {"ydist_dist", &od_k[3][1], 0, 1, 3},
    {"boostrc_gain", &od_k[4][0], 0, 1, 4}, {"boostrc_volume", &od_k[4][1], 0, 1, 4},
    {"boostrc_bass", &od_k[4][2], 0, 1, 4}, {"boostrc_treble", &od_k[4][3], 0, 1, 4},
    {"boostac_gain", &od_k[5][0], 0, 1, 5}, {"boostac_volume", &od_k[5][1], 0, 1, 5},
    {"boostac_bass", &od_k[5][2], 0, 1, 5}, {"boostac_treble", &od_k[5][3], 0, 1, 5},
    {"reddrive_drive", &od_k[6][0], 0, 1, 6}, {"reddrive_tone", &od_k[6][1], 0, 1, 6}, {"reddrive_level", &od_k[6][2], 0, 1, 6},
    {"crunch_volume", &od_k[7][0], 0, 1, 7}, {"crunch_tone", &od_k[7][1], 0, 1, 7}, {"crunch_gain", &od_k[7][2], 0, 1, 7},
    {"fuzz_gain", &od_k[8][0], 0, 1, 8}, {"fuzz_tone", &od_k[8][1], 0, 1, 8}, {"fuzz_output", &od_k[8][2], 0, 1, 8},
    {"stdrive_volume", &od_k[9][0], 0, 1, 9}, {"stdrive_gain", &od_k[9][1], 0, 1, 9}, {"stdrive_filter", &od_k[9][2], 0, 1, 9},
    {"cab_lcut", &cab_lcut, EQ_LCUT_OFF, 1000, 0}, {"cab_hcut", &cab_hcut, 1000, EQ_HCUT_OFF, 0},   /* v39 (older presets: off) */
    /* v77: an installed module's knobs (od 90..93: shown while that block plays one); the copies' last four */
#define MK(p, b) {p "_m0", &mk[b][0], -1e6f, 1e6f, 90 + b}, {p "_m1", &mk[b][1], -1e6f, 1e6f, 90 + b}, \
    {p "_m2", &mk[b][2], -1e6f, 1e6f, 90 + b}, {p "_m3", &mk[b][3], -1e6f, 1e6f, 90 + b}, \
    {p "_m4", &mk[b][4], -1e6f, 1e6f, 90 + b}, {p "_m5", &mk[b][5], -1e6f, 1e6f, 90 + b}, \
    {p "_m6", &mk[b][6], -1e6f, 1e6f, 90 + b}, {p "_m7", &mk[b][7], -1e6f, 1e6f, 90 + b}
    MK("od", 0), MK("mod", 1), MK("dly", 2), MK("rev", 3),
    XKEY("drive2", 0, 4), XKEY("drive2", 0, 5), XKEY("drive2", 0, 6), XKEY("drive2", 0, 7),
    XKEY("drive3", 1, 4), XKEY("drive3", 1, 5), XKEY("drive3", 1, 6), XKEY("drive3", 1, 7),
    XKEY("mod2", 4, 5), XKEY("mod2", 4, 6), XKEY("mod2", 4, 7), XKEY("mod3", 5, 5), XKEY("mod3", 5, 6), XKEY("mod3", 5, 7),
    XKEY("delay2", 6, 6), XKEY("delay2", 6, 7), XKEY("delay3", 7, 6), XKEY("delay3", 7, 7),
    XKEY("rev2", 8, 4), XKEY("rev2", 8, 5), XKEY("rev2", 8, 6), XKEY("rev2", 8, 7),
    {"p_vol", &p_vol, -24, 12, 0},                         /* build 92 (#19): This preset (older presets: 0 dB) */
    {"map_own", &p_map_own, -1, 1, 0},                     /* build 122 (#64): Follow Global off */
    /* build 139: the second Amp and Cab (od 100 + i: reported while in the chain); the Amps and Cabs in the Split's rows */
    {"pos_amp2", &chain_pos[AMP2_I], -1, 11, 0}, {"pos_cab2", &chain_pos[CAB2_I], -1, 11, 0},
    {"amp2", &x_on[DSP_AMP2], 0, 1, 100 + DSP_AMP2}, {"amp2_model", &x_type[DSP_AMP2], 0, M_COUNT - 1, 100 + DSP_AMP2},
    {"amp2_in", &xk[DSP_AMP2][0], -24, 24, 100 + DSP_AMP2}, {"amp2_out", &xk[DSP_AMP2][1], -36, 12, 100 + DSP_AMP2},
    {"amp2_mode", &xk[DSP_AMP2][2], 0, 1, 100 + DSP_AMP2},
    {"cab2", &x_on[DSP_CAB2], 0, 1, 100 + DSP_CAB2}, {"cab2_ir", &x_type[DSP_CAB2], 0, M_COUNT - 1, 100 + DSP_CAB2},
    {"cab2_level", &xk[DSP_CAB2][0], -24, 12, 100 + DSP_CAB2},
    {"cab2_lcut", &xk[DSP_CAB2][1], EQ_LCUT_OFF, 1000, 100 + DSP_CAB2},
    {"cab2_hcut", &xk[DSP_CAB2][2], 1000, EQ_HCUT_OFF, 100 + DSP_CAB2},
    {"cab2_len", &xk[DSP_CAB2][3], 0, CAB_LENS - 1, 100 + DSP_CAB2},
    ROWK("amp", 2), ROWK("cab", 3), ROWK("amp2", AMP2_I), ROWK("cab2", CAB2_I),
};
/* v77: a block's type: a factory index (as the key's range says) or an installed module's number (exact in a float) */
static int type_key(unsigned k)
{
    volatile float *v = keys[k].v;
    return v == &od_type || v == &mod_type || v == &delay_type || v == &rev_type ||
           (v >= &x_type[0] && v < &x_type[DSP_NX] && v != &x_type[2] && v != &x_type[3] && v != &x_type[DSP_WAH] &&
            v != &x_type[DSP_SPLIT] && v != &x_type[DSP_AMP2] && v != &x_type[DSP_CAB2]);
}
static float key_clamp(unsigned k, float v)               /* (NaN: its low end) */
{
    if (type_key(k) && v >= (float)OSFX_NUM_BASE && v < 16777216.0f) return (float)(int32_t)v;
    if (!(v >= keys[k].lo)) v = keys[k].lo;
    if (v > keys[k].hi) v = keys[k].hi;
    return v;
}
#define NKEYS (sizeof keys / sizeof keys[0])
/* (v58: more keys than a preset holds: a preset stores the values that differ from the defaults, p_save_named) */
#define SDRAM_KEYS __attribute__((section(".tuner.keys"), aligned(4)))   /* (v58: DTCM is full; not zeroed: set at start) */
struct preset;                                             /* (v55: ccmap.h, below) */
static int cc_load_entry(int pre, const char *key, float v);
static int nccp;                                            /* (ccmap.h: the preset's map's entries) */
static void cc_preset_clear(void);
static void cc_preset_saved(void);
static int cc_preset_edited(void);
static int cc_preset_append(struct preset *p, uint32_t *k);
static int cc_settings_append(struct preset *p, uint32_t *k);
static void cc_settings_reset(void);
static int fsm_load_entry(const char *key, float v);        /* build 117 (#57): fsmap.h, below */
static void fsm_clear(void);
static void fsm_saved(void);
static int fsm_edited(void);
static int fsm_append(struct preset *p, uint32_t *n);
static const char *fsm_bar(int side, int pp, const char **st);
static void x_sync(void);                                  /* v58 (chain.h) */

/* ---- presets: every parameter in keys[] by name (not the master level) -------------------------
 * Loading sets every parameter to its power-on default first, then applies the preset's values, so a
 * preset saved before a parameter existed gets that parameter's default. "Edited" compares against
 * a snapshot taken once the preset's model and IR have been picked (a missing slot moves the pick). */
static struct preset pbuf OCRAM_BUF;
static SDRAM_KEYS float key_default[NKEYS];
static char preset_names[PRESET_COUNT][PRESET_NAME] OCRAM_BUF;
static uint8_t preset_used[PRESET_COUNT];
static int hw_model;                                       /* the unit config's "BOOT JME=n": 1 full Dual Stomp, 2 Lite,
                                                              3 Tiny Stomp */
static int tiny;                                           /* v61: model 3, the Tiny Stomp (tiny_setup) */
static int preset_cur = -1, preset_settle;
/* v76: a preset load keeps the DSP resting until the main loop's next model / IR pickers have run (pk_update), so a
 * preset change is one silence. Before, the DSP ran again between the values (the footswitch, at the end of a pass)
 * and the model / IR load (the next pass): with a USB reply in between (Open Stomp Manager polls "settings"), that
 * was heard as two or three dropouts. */
static int preset_hold;
static unsigned preset_gen;
static unsigned preset_list_gen;                           /* build 131: pgen=, changes only when the list does (a scan
                                                              alone, e.g. "presets", must not: the Manager reads the list
                                                              when it changes, and that read scans) */

static void presets_scan(void)
{
    static uint32_t was;
    uint32_t h = 2166136261u;
    for (int i = 0; i < PRESET_COUNT; i++) {
        preset_used[i] = flash_ok && preset_info(i, preset_names[i]) == 1;
        h = (h ^ (uint32_t)preset_used[i]) * 16777619u;
        for (const char *q = preset_used[i] ? preset_names[i] : ""; *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
        h = (h ^ 0xFFu) * 16777619u;
    }
    if (h != was) preset_list_gen++;
    was = h;
    preset_gen++;
}

static const char *p_name(int i) { return i >= 0 && i < PRESET_COUNT && preset_used[i] ? preset_names[i] : 0; }
static int p_current(void) { return preset_cur; }
static unsigned p_gen(void) { return preset_gen; }
/* ---- scenes (v42) ----------------------------------------------------------------------------------------------
 * Four sounds inside one preset, switched without loading anything: the values change in place, so the NAM model and
 * the IR stay loaded and delay / reverb tails ring on. Scene 1 is the preset as before; scenes 2..4 are stored in the
 * same record as only the values that differ from scene 1, under the key with the scene's digit in front ("2drive":
 * older firmware ignores them). Not in scenes (the same in all four: changing them means a gap): the amp model, the
 * IR and the chain order. Scenes start as copies of scene 1. An edit in scene 1 to a value no scene changes goes to
 * all four (a preset that doesn't use scenes stays one sound); an edit in scenes 2..4, or to a value some scene
 * changes, is that scene's. Edits stay with their scene until another preset loads (switching away and back keeps
 * them); SAVE stores all four, the current sound as the current scene.
 * sc_saved: what flash holds (for "edited"); sc_live: with the unsaved edits (the current scene: the values in
 * use, copied in when switching away or saving). */
#define SCENES 4
#define SCENE_FULL UI_SAVE_SCENE_FULL                     /* p_save: more scene values than the record holds */
static SDRAM_KEYS float sc_saved[SCENES][NKEYS], sc_live[SCENES][NKEYS];
static int scene_cur, scene_vals, scene_pend = -1, scene_pend_src;
/* a model or IR pick (a load each): not in scenes, nor a MIDI CC's target (build 139: the second Amp's, Cab's too) */
static int pick_key(const volatile float *v)
{
    return v == &amp_model || v == &cab_ir || v == &x_type[DSP_AMP2] || v == &x_type[DSP_CAB2];
}
static int key_scened(unsigned k)                          /* a key that scenes can change */
{
    volatile float *v = keys[k].v;
    return !pick_key(v) && v != &chain_free && !(v >= &chain_pos[0] && v < &chain_pos[NINST])
           && !(v >= &chain_row[0] && v < &chain_row[NINST]) && !(v >= &st_mono[0] && v < &st_mono[NINST])
           && v != &xk[DSP_WAH][0]                         /* (v60e: the Wah's position: the pedal's, not a scene's) */
           && v != &p_vol                                  /* (build 92: the preset's volume, the same in every scene) */
           && v != &p_map_own;                             /* (build 122: so are its mappings) */
}
__attribute__((noipa)) static void scenes_reset(void)       /* all four = the values in use (no preset, or a load); tests call it */
{
    for (int c = 0; c < SCENES; c++)
        for (unsigned k = 0; k < NKEYS; k++) sc_saved[c][k] = sc_live[c][k] = *keys[k].v;
    scene_cur = 0;
    scene_vals = 0;
}
/* the values in use -> the current scene (when switching away and when saving), by the rule above */
static void scene_capture(void)
{
    for (unsigned k = 0; k < NKEYS; k++) {
        float v = *keys[k].v, old = sc_live[scene_cur][k];
        if (v == old) continue;
        int all = !key_scened(k);
        if (!all && scene_cur == 0) {
            all = 1;
            for (int c = 1; c < SCENES; c++) if (sc_live[c][k] != old) all = 0;
        }
        if (all) for (int c = 0; c < SCENES; c++) sc_live[c][k] = v;
        else sc_live[scene_cur][k] = v;
    }
}
/* build 86: a delay's time while it follows the tempo: the tempo's, not an edit */
static int dly_tempo_key(const volatile float *v)
{
    return (v == &delay_time && dly_follows(-1)) || (v == &xk[6][4] && dly_follows(6)) || (v == &xk[7][4] && dly_follows(7));
}
static int p_edited(void)
{
    if (preset_cur < 0 || preset_settle) return 0;
    if (cc_preset_edited() || fsm_edited()) return 1;      /* v55: its CC map; build 117: its Per Preset footswitches */
    for (unsigned k = 0; k < NKEYS; k++)                   /* (v60e: moving the pedal is not an edit) */
        if (*keys[k].v != sc_saved[scene_cur][k] && keys[k].v != &xk[DSP_WAH][0] && !dly_tempo_key(keys[k].v)) return 1;
    for (int c = 0; c < SCENES; c++)
        if (c != scene_cur)
            for (unsigned k = 0; k < NKEYS; k++) if (sc_live[c][k] != sc_saved[c][k] && !dly_tempo_key(keys[k].v)) return 1;
    return 0;
}

/* positions -> order: by position, ties by block id; then write the positions back as 0..n-1. Fixed chain: the eight,
 * always (one at -1 goes last), no copies. Free (v58): the instances at a position >= 0, at most DSP_CHAIN (the rest
 * leave); the others -1. The DSP's copy changes with interrupts off, so the audio interrupt never sees half an order.
 * Returns 1 if it changed. */
static void sort_by_key(int8_t *o, int n, const float *key)   /* o[0..n) by key[o[i]]: insertion sort, stable */
{
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && key[o[j]] < key[o[j - 1]]; j--) { int8_t t = o[j]; o[j] = o[j - 1]; o[j - 1] = t; }
}
__attribute__((noipa)) static int chain_normalize(void)
{
    int8_t o[NINST];
    float key[NINST];
    int n = 0, fr = chain_free > 0.5f;
    for (int b = 0; b < NINST; b++) {
        float v = chain_pos[b];
        int fx = b >= DSP_BLOCKS && !(b == WAH_I && s_wah_fixed > 0.5f);   /* (v60e: a fixed chain holds the Wah) */
        if (fr ? !(v >= -0.5f) : fx) { if (v != -1.0f) chain_pos[b] = -1.0f; continue; }
        key[b] = v == -1.0f || v != v ? (b == WAH_I ? -0.5f : 100.0f + (float)b) : v;   /* (fixed: any value sorts, as
                                                              before v58; v59h: one taken out of a free chain (-1), or
                                                              NaN, goes last; the Wah new: first) */
        o[n++] = (int8_t)b;
    }
    /* build 83: the Split's rows right after it (A: + 0.25.., B: + 0.5..; in a row by their places, so one that joins
     * from before the Split goes first, from after the Merge last; one that left goes right after the Merge); no Split
     * (or a fixed chain): no rows; a row past ROW_MAX: the last leave it */
    int sp = fr && chain_pos[SPLIT_I] >= -0.5f;
    int in_row[3] = {0, 0, 0};
    for (int i = 0; i < n; i++) {
        int b = o[i], r = (int)(chain_row[b] + 0.5f);
        if (r < 0 || r > 2 || !sp || !row_ok(b)) r = 0;
        if ((float)r != chain_row[b]) chain_row[b] = (float)r;
        if (!sp) continue;
        float ps = key[b] < 0 ? 0 : key[b] > 99 ? 99 : key[b], ks = key[SPLIT_I];
        if (r) key[b] = ks + 0.25f * (float)r + ps * 0.001f;
        else if (row_was[b] > 0.5f && b != SPLIT_I) key[b] = ks + 0.9f;
    }
    sort_by_key(o, n, key);
    for (int i = 0; i < n; i++) {                           /* (in order: the first ROW_MAX of a row stay) */
        int b = o[i], r = (int)chain_row[b];
        if (r && ++in_row[r] > ROW_MAX) { chain_row[b] = 0.0f; key[b] = key[SPLIT_I] + 0.9f; }
    }
    for (int b = 0; b < NINST; b++) { if (!(chain_pos[b] >= -0.5f) || !fr) chain_row[b] = 0.0f; row_was[b] = chain_row[b]; }
    sort_by_key(o, n, key);                                 /* (again: a row's extra blocks out of it) */
    for (; n > DSP_CHAIN; n--) chain_pos[o[n - 1]] = -1.0f;
    int changed = n != chain_len;
    for (int k = 0; k < n; k++) {
        if (chain_pos[o[k]] != (float)k) chain_pos[o[k]] = (float)k;
        changed |= k >= chain_len || chain_list[k] != o[k];
    }
    if (changed) {
        irq_off();
        for (int k = 0; k < n; k++) chain_list[k] = o[k];
        chain_len = n;
        irq_on();
    }
    return changed;
}

static int keyeq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

static int p_load_(int i, int record)                     /* record: remember it for power-on */
{
    if (!flash_ok || i < 0 || i >= PRESET_COUNT) return -1;
    int e = preset_read(i, &pbuf);
    if (e) return e;
    /* v59e: the DSP rests (silent) while the values change and the chain follows: otherwise, for a few dozen ms, the
     * old chain ran with the new values (preset A's three OD/FX with preset B's Cab: past 100 %, and the overload
     * relief switched the Amp off) */
    audio_dsp_pause(1);
    for (unsigned k = 0; k < NKEYS; k++) *keys[k].v = key_default[k];
    cc_preset_clear();
    fsm_clear();
    for (uint32_t j = 0; j < pbuf.n; j++)                  /* v55: its CC map; build 117: its Per Preset footswitches */
        if (!cc_load_entry(1, pbuf.e[j].key, pbuf.e[j].v)) fsm_load_entry(pbuf.e[j].key, pbuf.e[j].v);
    for (uint32_t j = 0; j < pbuf.n; j++)
        for (unsigned k = 0; k < NKEYS; k++)
            if (keyeq(pbuf.e[j].key, keys[k].key)) {
                *keys[k].v = key_clamp(k, pbuf.e[j].v);       /* (also NaN) */
            }
    if (p_map_own < 0.0f) p_map_own = nccp ? 1.0f : 0.0f;  /* build 122: older presets keep using their own mappings */
    scenes_reset();                                        /* scene 1 = the above; 2..4: it, plus their own values */
    for (uint32_t j = 0; j < pbuf.n; j++) {
        const char *key = pbuf.e[j].key;
        int c = key[0] - '1';
        if (c < 1 || c >= SCENES) continue;
        for (unsigned k = 0; k < NKEYS; k++)
            if (key_scened(k) && keyeq(key + 1, keys[k].key)) {
                sc_saved[c][k] = sc_live[c][k] = key_clamp(k, pbuf.e[j].v);
                scene_vals++;
            }
    }
    scene_pend = -1;
    preset_cur = i;
    cc_preset_saved();
    fsm_saved();
    x_sync();                                              /* v58: the copies' types as loaded (no reset to defaults) */
    dly_hold = s_dly_keep > 0.5f;                          /* build 86: (the old way: the saved delay times) */
    chain_normalize();                                     /* v59e: the new chain before the DSP runs again */
    amp_sync();                                            /* v73: (Native warmed while silent, if it was idle) */
    preset_cut = 1;
    preset_ms = main_ms;
    preset_hold = 1;                                       /* v76: (the main loop resumes the DSP after the pickers) */
    preset_settle = 1;                                     /* snapshot after the pickers follow */
    if (record) preset_set_last(i);
    return 0;
}
static int p_load(int i) { return p_load_(i, 1); }

/* Save the current sound to i. Name: the given one, else the current preset's (save as), else the
 * slot's own, else "Preset NN". */
static int p_save_named(int i, const char *name)
{
    if (!flash_ok || i < 0 || i >= PRESET_COUNT) return -1;
    const char *nm = name && *name ? name : preset_cur >= 0 && preset_used[preset_cur] ? preset_names[preset_cur] :
                     preset_used[i] ? preset_names[i] : 0;
    char def[PRESET_NAME] = "Preset ";
    if (!nm) { fmt_u(def + 7, (uint32_t)i + 1); nm = def; }
    int k = 0;
    for (; k < PRESET_NAME - 1 && nm[k]; k++) pbuf.name[k] = nm[k] >= 32 && nm[k] < 127 ? nm[k] : '?';
    pbuf.name[k] = 0;
    scene_capture();                                       /* the sound in use is the current scene's */
    uint32_t n = 0, n1 = 0;
    for (int c = 0; c < SCENES; c++)
        for (unsigned j = 0; j < NKEYS; j++) {
            if (c && (!key_scened(j) || sc_live[c][j] == sc_live[0][j])) continue;
            if (!c && sc_live[0][j] == key_default[j]) continue;   /* v58: defaults aren't stored (a load starts from
                                                                       them; more keys than a preset holds) */
            if (n >= PRESET_MAX) return SCENE_FULL;
            if (!c) n1++;
            char *kk = pbuf.e[n].key;
            int q = 0;
            if (c) kk[q++] = (char)('1' + c);
            for (int r = 0; q < PRESET_KEY - 1 && keys[j].key[r]; r++) kk[q++] = keys[j].key[r];
            for (; q < PRESET_KEY; q++) kk[q] = 0;
            pbuf.e[n++].v = sc_live[c][j];
        }
    uint32_t nv = n;
    if (cc_preset_append(&pbuf, &n) || fsm_append(&pbuf, &n)) return SCENE_FULL;   /* v55: its CC map; build 117 */
    pbuf.n = n;
    int e = preset_write(i, &pbuf);
    presets_scan();
    if (e) return e;
    preset_cur = i;
    preset_settle = 0;
    for (int c = 0; c < SCENES; c++) for (unsigned j = 0; j < NKEYS; j++) sc_saved[c][j] = sc_live[c][j];
    cc_preset_saved();
    fsm_saved();
    scene_vals = (int)(nv - n1);
    preset_set_last(i);
    return 0;
}
static int p_save(int i, const char *name) { return p_save_named(i, name); }

/* Footswitch: the next saved preset in direction dir (wrapping), and its name in the hint line.
 * Unsaved edits are dropped, like on any pedal. Returns the preset loaded, or -1. */
__attribute__((noipa)) static int preset_step(int dir)       /* noipa: tests call it */
{
    int i = preset_cur < 0 ? (dir > 0 ? -1 : PRESET_COUNT) : preset_cur;
    for (int k = 0; k < PRESET_COUNT; k++) {
        i += dir;
        if (i < 0 || i >= PRESET_COUNT) {                  /* past the end: wrap (Settings), or stop */
            if (s_wrap < 0.5f && preset_cur >= 0) { ui_message(dir > 0 ? "Last preset" : "First preset", ""); return -1; }
            i = (i + PRESET_COUNT) % PRESET_COUNT;
        }
        if (preset_used[i]) {
            if (p_load(i)) break;
            char num[6];
            put(fmt_u(num, (uint32_t)i + 1), " ");
            ui_note(num, preset_names[i], 0);
            return i;
        }
    }
    ui_message(!flash_ok ? "Presets unavailable (flash)" : tiny ? "No presets yet: the gear > Save / rename"
                                                             : "No presets yet: press SAVE to store one", "");
    return -1;
}

/* v59c: a new preset in the empty slot i (the preset list: press an empty one): every value at its default, a free
 * chain with no blocks, or the fixed chain; named "Preset NN", saved, and in use */
static void names_update(void);
static void x_sync(void);
__attribute__((noipa)) static int p_create(int i, int fr)   /* noipa: tests call it */
{
    if (!flash_ok || i < 0 || i >= PRESET_COUNT || preset_used[i]) return -1;
    audio_dsp_pause(1);                                    /* (as p_load_) */
    for (unsigned k = 0; k < NKEYS; k++) *keys[k].v = key_default[k];
    amp_mode = s_def_amp; cab_len = s_def_cab;              /* v73: Settings > Amp and Cab */
    cc_preset_clear();
    fsm_clear();                                           /* build 117 */
    if (fr) { chain_free = 1.0f; for (int b = 0; b < NINST; b++) chain_pos[b] = -1.0f; }
    chain_normalize();
    names_update();
    x_sync();
    scenes_reset();
    amp_sync();
    preset_cut = 1;
    preset_ms = main_ms;
    audio_dsp_pause(0);
    char nm[PRESET_NAME] = "Preset ";
    fmt_u(nm + 7, (uint32_t)i + 1);
    preset_cur = -1;
    return p_save_named(i, nm);
}
static const struct ui_presets ui_p = {PRESET_COUNT, p_name, p_current, p_edited, p_gen, p_load, p_save, p_create, &p_vol};
static int ctl_key_of(volatile float *v);
static const struct ui_param *kind_rows(int kind, int t, uint8_t *n);   /* (chain.h) */
static int xslot(int kind, const volatile float *v);
#include "fxtypes.h"                                       /* v77: Type rows from the registry */
#include "chain.h"                                         /* v58: the free chain */

/* ---- pedal settings (SYS page): not part of presets; saved by name in their own flash sector -------
 * charge_usb: charge while a computer is connected. Off = stock's rule (a computer pauses charging,
 * probably to stay inside a computer port's current limit). On by default since build 114 (no trouble reported);
 * a saved Off stays. */
static volatile float set_charge_usb = 1;
/* theme: 0..UI_THEMES-1 = ui_themes (all dark), UI_THEMES = Custom: colours tc[] as 0xRRGGBB (set over USB with
 * theme_color; 0 for a block colour = the block's own). Roles in struct ui_theme's order, then the 8 blocks. */
#define TC_N 16
static volatile float set_theme = 0;
static volatile float tc[TC_N] = {0x0C0E12, 0x1A1E25, 0x2C323E, 0xFFB030, 0xECECEC, 0x969CA8, 0x505560, 0x14171D};
static const char *const tc_role[TC_N] = {"bg", "panel", "sel", "accent", "text", "dim", "off", "track",
                                          "gate", "od", "amp", "cab", "eq", "mod", "delay", "rev"};
static const char *theme_label(int i) { return i >= 0 && i < UI_THEMES ? ui_themes[i].name : i == UI_THEMES ? "Custom" : "?"; }
/* v62: Settings > Menu (the Tiny Stomp only: no HOME / SYS / SAVE / G-EQ). Holding the knob is Back there. Open the
 * menu: 0 the icon on Home and a hold on Home, 1 the icon only, 2 a hold only (always one of them: Settings is in it).
 * Footswitches in menus (away from Home): 0 as on Home, 1 left Back / right Home, 2 left Back / right a knob press. */
static volatile float s_ko_menu = 0, s_ko_fs = 0, s_ko_dbl = 1;   /* (build 111: a double press on Home: the menu) */
static volatile float s_ko_btns = 1;                       /* build 152: the Performance Home's Settings / Save icons */
/* Display */
static volatile float s_name_size = 0, s_tiles = 0, s_bar = 1, s_dsp = 1, s_battery = 0, s_msg = 1;
static volatile float s_edited_word = 0;                   /* v60g: Display > Edited mark */
static volatile float s_meters = 0;                        /* build 92 (#19): Display > Level meters (Off: as before) */
static volatile float s_mix_gtr = 0;                       /* build 92: the Mixer's Guitar, dB (-40: Off; gtr_gain) */
/* Controls */
static volatile float s_knob_rev = 0, s_accel = 1, s_hold = 2, s_list_load = 0, s_module = 0;
/* Footswitches */
static volatile float s_fs_l = 2 + NBLOCKS, s_fs_r = 29, s_wrap = 1, s_fs_lights = 1, s_boot_preset = 0;   /* Stomp: Tap,
                                                              Per Preset (FS_PP; build 117: was 2 + 6, Delay) */
/* v57: Settings > Footswitch lights (lights.h): the colour per mode (Presets, Scenes, Stomp, Looper: lab_fs_col), or
 * always yellow (as before); brightness; unlit: off or dim; the looper's by its state; the tuner's in colour */
#define FS_COLOURS 5
static volatile float s_fsc[4] = {0, 1, 2, 3}, s_fs_colmode = 0, s_fs_bright = 0, s_fs_dim = 0, s_fs_loopc = 1, s_fs_tunc = 1;   /* (v57c: Looper by state) */
/* Footswitch modes (v43): 0 Presets (previous / next), 1 Scenes (previous / next), 2 Stomp (s_fs_l / s_fs_r, any job).
 * Both together (v43c): tapped -> s_both_tap, held (s_tun_hold) -> s_both_hold; each 0 the next mode in the cycle,
 * 1 the tuner, 2 nothing. With Hold: Nothing a tap acts as both go down (Tap: Tuner + Hold: Nothing = before v43). */
static volatile float s_fs_mode = 0, s_cyc_pre = 1, s_cyc_scn = 1, s_cyc_stomp = 1, s_jump_scn = 0;   /* (every preset
                                                              has its 4 scenes: no "skip Scenes when none", v43b) */
static volatile float s_both_tap = 0, s_both_hold = 1, s_tun_hold = 1;
/* v46b: how Looper mode is reached: 0 the EQ + Mod module buttons together (on / off), 1 the footswitches' cycle (tap
 * both, as v45; EQ / Mod then don't wait for each other), 2 both */
static volatile float s_loop_via = 0;
/* list rows (v43): 0 a press opens the list (a hold edits in place), 1 a press edits in place, a hold opens the list */
static volatile float s_list_hold = 0;
/* Home's scene boxes (v43): 0 always (the knob can reach them to make scenes), 1 only when the preset has scenes, one
 * is in use or the footswitches are on scenes */
static volatile float s_show_scn = 0;
/* #79: Home: 0 the Performance Home (the preset big, the chain as a strip: its button opens the chain view), 1 the
 * chain (as before); the chain's tiles: 0 the blocks' icons, 1 their names (as before) */
static volatile float s_home = 0, s_tile_names = 0, s_turn_load = 0;   /* (#79) */
static volatile float s_dbl_def = 1;                       /* build 156: a double press on a dial / slider: its default */
static volatile float s_in_flat = 1;                       /* build 157: the input's treble lift taken out (as stock) */
static volatile float s_dials = 0, s_dial_pos = 0;         /* build 154: block pages: dials (0) / sliders; dials top / bottom */
/* Audio */
static volatile float s_in_trim = 0, s_ovl = 1, s_monitor = 1, s_ovl_warn = 1;
static volatile float s_out_stereo = 1;                    /* build 77: Settings > Audio > Output: 0 Mono, 1 Stereo
                                                              (Stereo by default since build 81) */
/* display speed (v35, analysis/ui-speed.md; USB only): the SDRAM's memory types (mem.h: 0 Device as the boot program
 * leaves it, 1 uncached, 2 write-through, 3 write-back) for the framebuffer and the delay line, the panel's DMA,
 * sending only changed pixels */
static volatile float s_lcd_whole = 1;                     /* v44: Display > Screen updates (0: as before v44) */
static volatile float s_fb_mem = MEM_WB, s_dly_mem = MEM_WB, s_lcd_dma = 1, s_lcd_diff = 0;   /* (off: v37 measured it slower even with the D-cache, analysis/ui-speed.md) */
static volatile float s_dcache = 1;                        /* the CPU's data cache (v36; off at boot, mem.c) */
/* USB */
static volatile float s_rec_src = 0, s_rec_db = 0, s_play = 1;
static volatile float s_play_knob = 1;
/* Power */
static volatile float s_low_bat = 2, s_bat_exact = 1;   /* s_bat_exact: build 130 */
/* Tuner (v39; s_tun_out with the audio code above) */
static volatile float s_tun_ref = 440;
/* MIDI (v41): channel 0 = all (omni), else 1..16; MIDI clock sets the tempo; send the pedal's changes */
static volatile float s_midi_ch = 0, s_midi_clock = 0, s_midi_out = 1, s_ble = 1;   /* s_ble: v47 */
static volatile float s_bt_audio = 1;                     /* v48c: Bluetooth audio to the outputs */
static volatile float s_screen_share = 0;                 /* v64b: 'fbsum' / 'fb' answer (screen mirroring); off by default */

#define LABELS(fn, ...) UI_COLD static const char *fn(int i) { static const char *const t[] = {__VA_ARGS__}; \
    return i >= 0 && i < (int)(sizeof t / sizeof t[0]) ? t[i] : "?"; }
LABELS(lab_name_size, "Auto", "Large", "Medium")
LABELS(lab_tiles, "Setting", "On / Off", "Name only")
LABELS(lab_battery, "% in the icon", "Icon", "%", "Icon and % (as before)")
LABELS(lab_edited, "* by the name", "The word (as before)")                 /* v60g */   /* v60c: 0 was Icon and % */
LABELS(lab_msg, "1 s", "1.5 s", "3 s", "5 s")
LABELS(lab_dir, "Normal", "Reversed")
LABELS(lab_accel, "Off", "Normal", "High")
LABELS(lab_hold, "Off", "0.3 s", "0.5 s", "0.8 s", "1.2 s")
LABELS(lab_list_load, "On press", "As you turn")
LABELS(lab_turn_load, "Where You Stop", "Each One")   /* #79 */
LABELS(lab_module, "Open the page", "Switch on/off")
LABELS(lab_boot, "Last used", "First saved", "None")
LABELS(lab_rec, "Processed", "Dry (DI)", "Both (L/R)")
LABELS(lab_out, "Mono", "Stereo")                          /* build 77 */
LABELS(lab_ovl, "Off\tNo action: blocks stay on, sound may drop out.", "Lighten first\tAmp to Fitted Filter, long Cabs shortened, then blocks off if needed.",
       "Switch blocks off\tThe heaviest block goes off.")   /* issue #49 (1: "On" before) */
LABELS(lab_ovl_lim, "80 %", "85 %", "88 %", "90 %", "92 %", "95 %")   /* build 101: ovl_lim_tab */
LABELS(lab_grace_t, "0.5 s", "1 s", "1.5 s", "2 s", "3 s")            /* build 101: grace_tab */
LABELS(lab_ovl_delay, "At once", "0.5 s", "1 s", "2 s", "3 s")        /* build 101: ovl_delay_tab */
LABELS(lab_warn_t, "1 s", "2 s", "3 s", "5 s", "10 s")                /* build 101: warn_t_tab */
LABELS(lab_low_bat, "Off", "5%", "10%", "20%")
LABELS(lab_fs_mode, "Presets", "Scenes", "Stomp", "Looper")
LABELS(lab_loop_pos, "After the effects", "Before the effects")
LABELS(lab_loop_via, "EQ + Mod buttons", "Footswitch cycle", "Both")
LABELS(lab_loop_after, "Play", "Overdub")
LABELS(lab_loop_stop, "Immediate", "Fade out", "End of loop")   /* build 140 */
LABELS(lab_loop_auto, "On press", "When you play")
LABELS(lab_loop_decay, "Off", "1 dB a lap", "2 dB a lap", "3 dB a lap", "6 dB a lap")
LABELS(lab_loop_undo, "Several levels", "Last layer only")
LABELS(lab_both, "Next mode", "Tuner", "Nothing")
LABELS(lab_tun_hold, "0.5 s", "0.8 s", "1.2 s")
LABELS(lab_list_rows, "Press opens the list", "Hold opens the list")
LABELS(lab_ko_menu, "Icon and hold", "Icon on Home", "Hold on Home")
LABELS(lab_ko_fs, "As on Home", "Left: back, right: Home", "Left: back, right: press")
LABELS(lab_show_scn, "Always", "When the preset has them")
LABELS(lab_home, "Performance", "Chain")
LABELS(lab_tile_lab, "Icons", "Names")
LABELS(lab_dials, "Dials", "Sliders")
LABELS(lab_dial_pos, "Top", "Bottom")
LABELS(lab_lcd_whole, "Faster", "Whole frames")
LABELS(lab_loop_keep, "On its page only", "Until switched off")   /* v52b */
LABELS(lab_dr_via, "Drums", "Blocks only")
LABELS(lab_dly_keep, "Take the tempo", "Keep saved time")
LABELS(lab_tails, "Ring out", "Cut", "As before")          /* build 88 (#1) */  /* build 86 (the other: as before) */   /* v51 (the other: as v50, no wait) */
static const char *lab_dr_pat(int i) { return drums_name(i); }
static const char *lab_bpm(int i)                          /* "120 BPM" */
{
    static char t[2][12];
    static unsigned k;
    char *b = t[k++ & 1];
    put(fmt_u(b, (uint32_t)(i < 0 ? 0 : i)), " BPM");
    return b;
}
static const uint16_t tun_hold_tab[] = {500, 800, 1200};
static const char *lab_midi_ch(int i)                      /* "All channels", "Channel 1".. */
{
    static char t[2][12];
    static unsigned k;
    char *b = t[k++ & 1];
    if (i <= 0) return "All channels";
    fmt_u(put(b, "Channel "), (uint32_t)i)[0] = 0;
    return b;
}
static const uint8_t msg_ticks_tab[] = {20, 30, 60, 100};
static const uint16_t hold_ms_tab[] = {0, 300, 500, 800, 1200};
static const uint8_t low_bat_tab[] = {0, 5, 10, 20};
#define FS_SCENE_PREV (3 + (int)NBLOCKS)                   /* footswitch jobs after Tap tempo (v42) */
#define FS_SCENE_NEXT (4 + (int)NBLOCKS)
#define FS_SCENE_1    (5 + (int)NBLOCKS)                   /* .. FS_SCENE_1 + 3: scene 1..4 */
#define FS_LOOP_A     (FS_SCENE_1 + SCENES)                 /* v45: looper record / play / overdub (hold: undo / redo) */
#define FS_LOOP_B     (FS_LOOP_A + 1)                      /* looper stop / play (hold: clear) */
/* build 115 (#48): the copies, by the name Home shows them by (inst_num: "OD/FX 2" is the second OD/FX in the chain),
 * then the Wah. Kinds as kind_name's (chain.h); after the older jobs, so saved settings keep theirs. */
static const uint8_t fsx_kind[] = {1, 1, 4, 4, 5, 5, 6, 6, 7, 8}, fsx_n[] = {2, 3, 2, 3, 2, 3, 2, 3, 2, 0};
#define FS_X0         (FS_LOOP_B + 1)
#define FS_PP         (FS_X0 + (int)sizeof fsx_n)          /* build 117 (#57): Per Preset (fsmap.h) */
#define FS_LAST       FS_PP
_Static_assert(FS_PP == 29, "s_fs_r's default is Per Preset");
static int sidx(volatile float *v);
/* what footswitch side does now, by the mode (a job number as lab_fs's) */
__attribute__((noipa)) static int fs_job(int side)          /* noipa: tests call it */
{
    int m = sidx(&s_fs_mode);
    if (m == 0) return side;                               /* previous / next preset */
    if (m == 1) return side ? FS_SCENE_NEXT : FS_SCENE_PREV;
    if (m == 3) return side ? FS_LOOP_B : FS_LOOP_A;
    return sidx(side ? &s_fs_r : &s_fs_l);
}
static int scene_job(int a) { return a >= FS_SCENE_PREV && a < FS_SCENE_1 + SCENES; }
/* build 115 (#48): the block (instance) a job switches, -1 for other jobs. A block's job (OD/FX on/off): the first of
 * its kind in the chain (the base block if none is). A copy's job: the one in the chain with that number; if none is,
 * the copy that has it when alone. The Wah: its block. */
__attribute__((noipa)) static int fs_target(int a)          /* noipa: tests call it */
{
    int kind, n;
    if (a >= 2 && a < 2 + (int)NBLOCKS) kind = a - 2, n = -1;
    else if (a >= FS_X0 && a < FS_PP) kind = fsx_kind[a - FS_X0], n = fsx_n[a - FS_X0];
    else return -1;
    if (kind == 8) return WAH_I;
    for (int b = 0; b < NINST; b++)
        if (DSP_KIND(b) == kind && inst_in(b) && (n < 0 || inst_num(b) == n)) return b;
    if (n < 0) return kind;
    for (int b = DSP_BLOCKS; b < NINST; b++) if (DSP_KIND(b) == kind && inst_num(b) == n) return b;
    return -1;
}
static const char *lab_fs(int i)                           /* 0 / 1 presets, 2 + b: block b on / off */
{
    static char t[32];
    if (i == 0) return "Previous preset";
    if (i == 1) return "Next preset";
    if (i == 2 + (int)NBLOCKS) return "Tap tempo";
    if (i == FS_SCENE_PREV) return "Previous scene";
    if (i == FS_SCENE_NEXT) return "Next scene";
    if (i >= FS_SCENE_1 && i < FS_SCENE_1 + SCENES) { fmt_u(put(t, "Scene "), (uint32_t)(i - FS_SCENE_1 + 1))[0] = 0; return t; }
    if (i == FS_LOOP_A) return "Looper: rec / play / dub";
    if (i == FS_LOOP_B) return "Looper: stop / play";
    if (i == FS_PP) return "Per Preset";                   /* build 117 (#57) */
    if (i >= FS_X0 && i < FS_PP) {                         /* build 115: "OD/FX 2 on/off", "Wah on/off" */
        char *o = put(t, kind_name[fsx_kind[i - FS_X0]]);
        if (fsx_n[i - FS_X0]) { *o++ = ' '; o = fmt_u(o, fsx_n[i - FS_X0]); }
        put(o, " on/off");
        return t;
    }
    if (i < 2 || i > 2 + (int)NBLOCKS) return "?";
    put(put(t, blocks[i - 2].name), " on/off");
    return t;
}
static const char *act_reset(int run);
/* v56: Settings > Buttons: what each button, or buttons pressed together, does (buttons.h). Button bits: HOME 0, SYS 1,
 * SAVE 2, G-EQ 3, the module buttons 4..11 (Gate .. Reverb; = BT_HOME + bit). Each action has one set of buttons (0:
 * none), a setting; the defaults are the stock layout (and v46 / v51's pairs). */
#define SDRAM_BTN __attribute__((section(".tuner.btn"), aligned(4)))   /* (DTCM and OCRAM are full: not zeroed) */
#define BB_HOME 1u
#define BB_SYS  2u
#define BB_SAVE 4u
#define BB_GEQ  8u
#define BB_MOD(i) (16u << (i))
#define BB_ALL  0xFFFu
#define BB_N    12
enum { BA_BACK, BA_SET, BA_SAVE, BA_GEQ, BA_HOME, BA_LOOPER, BA_DRUMS, BA_TUNER, BA_TAP, BA_PPREV, BA_PNEXT, BA_SPREV,
       BA_SNEXT, BA_FSMODE, BA_MIXER, BA_BLK0, BA_ON0 = BA_BLK0 + 8, BA_N = BA_ON0 + 8 };   /* (build 92: + Mixer) */
static volatile float bmap[BA_N] SDRAM_BTN;                /* (bind_init: the defaults, before settings_defaults) */
static volatile float s_set_order = 0;                    /* Settings' home (build 104): 0 cards, 1 a list (before: the order) */
LABELS(lab_fs_col, "Yellow", "Blue", "White", "Light blue", "Warm white")   /* v57 (lights.h fs_pal) */
LABELS(lab_fs_colmode, "By mode", "Yellow (as before)")
LABELS(lab_fs_bright, "Full", "Half", "Low")
LABELS(lab_fs_dim, "Off", "Dim")
LABELS(lab_fs_loopc, "Mode colour", "By state")
LABELS(lab_fs_tunc, "Yellow", "Colours")
static const char *bind_row(int a, int run);
static char *btn_usb(char *o, const char *a);
static char *fsl_usb(char *o, const char *a);
#define BIND_FN(i) static const char *act_bind##i(int run) { return bind_row(i, run); }
BIND_FN(0) BIND_FN(1) BIND_FN(2) BIND_FN(3) BIND_FN(4) BIND_FN(5) BIND_FN(6) BIND_FN(7) BIND_FN(8) BIND_FN(9)
BIND_FN(10) BIND_FN(11) BIND_FN(12) BIND_FN(13) BIND_FN(14) BIND_FN(15) BIND_FN(16) BIND_FN(17) BIND_FN(18) BIND_FN(19)
BIND_FN(20) BIND_FN(21) BIND_FN(22) BIND_FN(23) BIND_FN(24) BIND_FN(25) BIND_FN(26) BIND_FN(27) BIND_FN(28) BIND_FN(29)
BIND_FN(30)
_Static_assert(BA_N == 31, "one act_bind function per action");
static const char *act_bind_reset(int run);
#define BROW(name, i) {name, 0, 0, 0, 0, UI_ACTION, 0, act_bind##i}
/* v52: the Looper and Drums pages (EQ + Mod, Delay + Reverb): On / Off = Looper mode / the drums playing (pages_sync),
 * a status panel, then the settings used while playing */
static const struct ui_param p_looper[] = {
    {"Loop level", &s_loop_level, -12, 6, 1, UI_DB, 0, 0},
    {"Position", &s_loop_pos, 0, 1, 1, UI_LIST, 0, lab_loop_pos},
    {"After recording", &s_loop_after, 0, 1, 1, UI_LIST, 0, lab_loop_after},
    {"Footswitches", &s_loop_keep, 0, 1, 1, UI_LIST, 0, lab_loop_keep},   /* (build 104: from Settings > Looper) */
    {"Start on opening", &s_loop_start, 0, 1, 1, UI_ONOFF, 0, 0},
    {"Stop", &s_loop_stop, 0, 2, 1, UI_LIST, 0, lab_loop_stop},   /* build 140 */
    {"Record starts", &s_loop_auto, 0, 1, 1, UI_LIST, 0, lab_loop_auto},
    {"Sync to drums", &s_loop_sync, 0, 1, 1, UI_ONOFF, 0, 0},
    {"Overdub decay", &s_loop_decay, 0, 4, 1, UI_LIST, 0, lab_loop_decay},
    {"Undo", &s_loop_undo, 0, 1, 1, UI_LIST, 0, lab_loop_undo},
    {"Half speed", &s_loop_half, 0, 1, 1, UI_ONOFF, 0, 0},
    {"Reverse", &s_loop_rev, 0, 1, 1, UI_ONOFF, 0, 0},
};
static const struct ui_block looper_page = {"Looper", &s_loop_on, p_looper, 12, RGB565(110, 220, 140), 0, 0, 0, UI_PANEL_LOOPER, 0, 0};
static const struct ui_param p_drums[] = {
    {"Pattern", &s_dr_pat, 0, DRUMS_PATTERNS - 1, 1, UI_LIST, 0, lab_dr_pat},
    {"Tempo", &s_dr_bpm, 40, 240, 1, UI_LIST, 0, lab_bpm},
    {"Level", &s_dr_level, -24, 6, 1, UI_DB, 0, 0},
    {"Tempo follows tap", &s_dr_tap, 0, 1, 1, UI_ONOFF, 0, 0},
    {"Start on opening", &s_dr_start, 0, 1, 1, UI_ONOFF, 0, 0},   /* (build 104: from Settings > Drums) */
};
static const struct ui_block drums_page = {"Drums", &s_dr_run, p_drums, 5, RGB565(250, 120, 190), 0, 0, 0, UI_PANEL_DRUMS, 0, 0};
/* build 92 (#19): the Mixer: a page (Settings > Mixer, a button, the Tiny Stomp's menu) of the levels that are not the
 * master knob's, each with a meter (Level meters on: mixer_mtr). This preset is a preset key, the rest settings; the
 * others stay in their own groups too. */
static const struct ui_param p_mixer[] = {
    {"This preset", &p_vol, -24, 12, 0.5f, UI_DBH, 0, 0},
    {"Guitar", &s_mix_gtr, -40, 6, 1, UI_DBOFF, 0, 0},
    {"Playback", &s_play, 0, 1, 0.05f, UI_PCT, 0, 0},
    {"Looper", &s_loop_level, -12, 6, 1, UI_DB, 0, 0},
    {"Drums", &s_dr_level, -24, 6, 1, UI_DB, 0, 0},
    {"Level meters", &s_meters, 0, 1, 1, UI_ONOFF, 0, 0},
};
static const int8_t mixer_mtr[] = {UI_MTR_OUT, UI_MTR_OUT, UI_MTR_PLAY, UI_MTR_LOOP, UI_MTR_DRUMS, -1};
static const struct ui_block mixer_page = {"Mixer", 0, p_mixer, 6, 0, 0, 0, 0, 0, 0, 0};
/* v55: Settings > MIDI CCs: MIDI learn, Learn into, then the assignments (ccmap.h fills them in) */
static volatile float s_cc_into = 0;
LABELS(lab_cc_into, "Global", "This preset")
static const char *act_cc_learn(int run);
#define CC_IN_FIXED 12                                     /* build 104: MIDI > Incoming: the fixed jobs' rows, then the map's */
static struct ui_param cc_rows[CC_IN_FIXED + 1 + CC_G + CC_P] SDRAM_CC;   /* (DTCM and OCRAM are full; cc_rows_build) */
/* v60: Settings > Expression pedal (expr.h): the full Dual Stomp's pedal and its button. Pedal: Auto = only on that
 * model (the unit's "BOOT JME=1"), Off (ignored, as before v60), On. Slot: A / B (the button switches; unmapped, A is
 * a volume pedal, B the Wah block's position, v60e). Its ends: raw 12-bit ADC readings (the defaults: the unit measured 2026-12-09, a little
 * inside). Button: what the button does (0: switch the slots, as stock's Volume / Wah). */
static volatile float s_exp_en = 0, s_exp_lo = 960, s_exp_hi = 3376, s_exp_btn = 0;   /* (build 124: exp_btn read once:
                                                              the Built-in Pedal's button, pedals.h pd_defaults) */
/* build 122 (#63): the Tiny Stomp's Exp / Ctrl jack. Jack (s_exp_en there): Auto, Off, Expression, Footswitch.
 * Wiring: Auto, Tip (the tip is the wiper: Roland / Boss / M-Audio pedals, a pot on a TS plug), Ring (Yamaha / Korg).
 * Footswitch 2: a TRS dual footswitch's ring switch (the tip's: Pedal Button). Calibration learnt for: 0 nothing yet,
 * 1 the tip, 2 the ring (exp_lo / exp_hi then hold that wiring's readings). */
static volatile float s_exp_wire = 0, s_exp_cal = 0;
/* build 124 (#66): pedals (pedals.h), up to PD_N. Each: its source (pd: 0 none; 1 the pedal's own: the full Dual
 * Stomp's built-in pedal, the Tiny Stomp's Exp / Ctrl jack; 2 a footswitch: buttons only; 3 + ch * 128 + cc a MIDI
 * pedal, ch 1..16), its states (pn: 1..4), two buttons (pb / pc: 0 none; 1 the built-in button or the jack's tip
 * switch, 2 the jack's ring switch; 3 + kind * 4096 + ch * 128 + number a MIDI one: kind 0 a CC, 1 a note, 2 a program
 * change) and what each does (pj / pk: 0 Next State, 1 Toggle Controls, 2 + a footswitch job before Per Preset, then
 * Tuner, Footswitch mode). In the CC maps a pedal's state s is id PD_CC(d, s), a button's controls PD_TG(d, b). */
#define PD_N 8
#define PD_CC(d, s) (EXP_CC + 4 * (d) + (s))
#define PD_TG(d, b) (EXP_CC + 4 * PD_N + 2 * (d) + (b))
#define PD_IDS (6 * PD_N)                                  /* (ids EXP_CC .. EXP_CC + 47) */
#define PA_STATE  0
#define PA_TOGGLE 1
#define PA_JOB    2
#define PA_TUNER  (PA_JOB + FS_PP)
#define PA_FSMODE (PA_TUNER + 1)
/* build 125: a MIDI pedal's ends (pe: heel + 128 * toe, the CC values it reaches; Calibrate; 0 and 127 by default) */
#define PE_DEF (127.0f * 128.0f)
static volatile float s_pe[PD_N] = {PE_DEF, PE_DEF, PE_DEF, PE_DEF, PE_DEF, PE_DEF, PE_DEF, PE_DEF};
static volatile float s_pd[PD_N], s_pn[PD_N] = {1, 1, 1, 1, 1, 1, 1, 1}, s_pb[PD_N][2],
                      s_pa[PD_N][2] = {{1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}};
static volatile float exp_vpos = 1.0f;                     /* the "volume_pedal" target (0..1): exp_vol, its curve */
LABELS(lab_exp_jack, "Auto", "Off", "Expression", "Footswitch")
LABELS(lab_exp_wire, "Auto", "Tip", "Ring")
static unsigned vol_ch = 1;                                /* the master volume's ADC1 input (the Tiny Stomp: 12) */
LABELS(lab_exp_en, "Auto", "Off", "On")
static int exp_here(void);
static const char *act_exp_pos(int run);
static const char *act_exp_calreset(int run);
static void exp_learn_arm(int s);
__attribute__((noipa, used)) static int exp_learn_slot(void);
/* build 124 (#66): Settings > Expression Pedal lists the pedals (exp_rows), a pedal's page its rows (pd_rows), both
 * built by pedals.h; Add a Pedal's page: g_pset */
#define EXP_ROWS (PD_N + 4)
#define PD_ROWS 96
static struct ui_param exp_rows[EXP_ROWS] SDRAM_CC, pd_rows[PD_ROWS] SDRAM_CC;
static const char *exp_help[EXP_ROWS] SDRAM_CC, *pd_help[PD_ROWS] SDRAM_CC;
static const char *act_pset(int run);
static const char *act_pset_cancel(int run);
static const char *act_pc_pos(int run), *act_pc_range(int run), *act_pc_done(int run), *act_pc_cancel(int run);
static const char *act_pfs_add(int run), *act_pfs_skip(int run);
/* build 125: Add a Pedal's last step: the pedal's own footswitch (a toe switch, one on its own cable), if it has one */
static const struct ui_param g_pfs[] = {
    {"Add Its Footswitch", 0, 0, 0, 0, UI_ACTION, 0, act_pfs_add}, {"No Footswitch", 0, 0, 0, 0, UI_ACTION, 0, act_pfs_skip},
};
static const char *const h_pfs[] = {
    "Does it have a footswitch (a toe switch, or one on its own cable)? Press, then press the footswitch.",
    "On to its page. Add a Footswitch is there too.",
};
/* build 125: Calibrate (a pedal's page, the Preset page, and after Add a Pedal): rock it, Done keeps the ends reached */
static const struct ui_param g_pcal[] = {
    {"Position", 0, 0, 0, 0, UI_ACTION, UI_RO, act_pc_pos}, {"Range", 0, 0, 0, 0, UI_ACTION, UI_RO, act_pc_range},
    {"Done", 0, 0, 0, 0, UI_ACTION, 0, act_pc_done}, {"Cancel", 0, 0, 0, 0, UI_ACTION, 0, act_pc_cancel},
};
static const char *const h_pcal[] = {
    "Where it is now (the reading).", "Rock it fully back and fully forward: the ends it has reached.",
    "Keep these ends.", "Leave its ends as they were.",
};
static const struct ui_param g_pset[] = {
    {"Listening", 0, 0, 0, 0, UI_ACTION, 0, act_pset}, {"Cancel", 0, 0, 0, 0, UI_ACTION, 0, act_pset_cancel},
};
static const char *const h_pset[] = {
    "Move the pedal, or press the footswitch: MIDI (Bluetooth, USB, a MIDI interface) or the Exp / Ctrl jack.",
    "Stop listening.",
};
/* v59: the Preset page (Home's gear, right of the name): what belongs to this preset, apart from the pedal's Settings */
static volatile int pp_save;                               /* Save / rename picked: the main loop opens the save list */
static const char *act_pp_save(int k) { if (k) pp_save = 1; return k ? 0 : ""; }
/* v60e: Delete preset: the first press arms it, a second within 3 s deletes the preset in use (the main loop: flash);
 * the sound stays as it is, with no preset loaded */
static volatile int pp_del;
static void pp_delete(void);
static uint32_t pp_del_ms;
static int pp_del_armed;
__attribute__((noipa)) static const char *act_pp_delete(int k)
{
    if (pp_del_armed && main_ms - pp_del_ms > 3000u) pp_del_armed = 0;
    if (!k) return pp_del_armed ? "Press again" : "";
    if (!pp_del_armed) { pp_del_armed = 1; pp_del_ms = main_ms; return "Press again to delete it"; }
    pp_del_armed = 0;
    pp_del = 1;
    return 0;
}
static const struct ui_param g_preset[] = {
    {"Volume", &p_vol, -24, 12, 0.5f, UI_DBH, 0, 0},       /* build 92 (#19): the Mixer's This preset */
    {"Chain", 0, 0, 0, 0, UI_ACTION, 0, act_chain},
    {"Clear the chain", 0, 0, 0, 0, UI_ACTION, 0, act_chain_clear},
    {"Save / rename", 0, 0, 0, 0, UI_ACTION, 0, act_pp_save},
    {"Delete preset", 0, 0, 0, 0, UI_ACTION, 0, act_pp_delete},   /* v60e */
};
/* build 122 (#64): then Mappings: Follow Global (the preset uses the global MIDI CC and expression mappings; off: its
 * own take over for their CC / slot), and while it is off the preset's own, a row each (a press: the CC editor), and
 * Add rows (pp_rows_build, settings.h). The page's second group is the CC editor (its rows: g_cced). */
#define PP_FIXED (sizeof g_preset / sizeof g_preset[0])
#define PP_ROWS (PP_FIXED + 2 + 9 * PD_N + CC_P + 6)       /* (build 124: each pedal: heading, position, an Add
                                                              Control per state and toggle button; its controls) */
static struct ui_param pp_rows[PP_ROWS] SDRAM_CC;
static struct ui_group preset_page[5] SDRAM_CC;           /* (pp_init; build 124: + Add a Pedal; 125: Calibrate, its
                                                              footswitch) */
static volatile float s_pp_follow = 1;                     /* the Follow Global switch (mirrors p_map_own: pp_map_poll) */
/* v62: the menu (knob only: the Tiny Stomp): what HOME / SYS / G-EQ and the button pairs reach on the Lite (v62b: the
 * menu icon left of the preset name; SAVE is the gear's Save / rename).
 * A row picked: menu_go = 1 + the row; the main loop closes the menu, then does it (menu_do). */
static volatile int menu_go;
#define MENU_ROW(i) static const char *act_menu##i(int k) { if (k) menu_go = i + 1; return k ? 0 : ""; }
MENU_ROW(0) MENU_ROW(2) MENU_ROW(3) MENU_ROW(4) MENU_ROW(5) MENU_ROW(6)   /* (v62b: no Save preset: it is the gear's
                                                              Save / rename; build 92: + Mixer) */
static const struct ui_param g_menu[] = {
    {"Settings", 0, 0, 0, 0, UI_ACTION, 0, act_menu0},
    {"Global EQ", 0, 0, 0, 0, UI_ACTION, 0, act_menu2}, {"Tuner", 0, 0, 0, 0, UI_ACTION, 0, act_menu3},
    {"Looper", 0, 0, 0, 0, UI_ACTION, 0, act_menu4}, {"Drums", 0, 0, 0, 0, UI_ACTION, 0, act_menu5},
    {"Mixer", 0, 0, 0, 0, UI_ACTION, 0, act_menu6},
};
static const struct ui_group menu_page[] = {{"Menu", g_menu, sizeof g_menu / sizeof g_menu[0], 0, 0, 0, 0, 0, 0}};
/* ---- Settings (build 104, the Settings overhaul): a home of cards (the groups with an icon), each a page of sections
 * (UI_HEAD), rows and a help line per row; rows that open sub-pages (UI_GO). The tables are read-only data (the
 * resource area); their functions UI_COLD (they run from flash). groups[] is the shown copy: rows that vary (Incoming,
 * Expression pedal), the model's (the Tiny Stomp has no buttons or lights), the CC editor's title. */
#include "icons.h"
enum { GR_FS, GR_KB, GR_SOUND, GR_MIXER, GR_DSP, GR_LOOK, GR_MIDI, GR_USBBT, GR_POWER, GR_EXP, GR_INFO, GR_DEV,   /* cards */
       GR_FSL, GR_CYCLE, GR_BTN, GR_BTNP, GR_BTNO, GR_GEQ, GR_IN, GR_CCED, GR_OUT, GR_MON, GR_INFOP, GR_PINS, GR_FIND,
       GR_CTRL, GR_AUDIO, GR_BATT, GR_CRASH, GR_ADV, GR_PEDAL, GR_PSET, GR_PCAL, GR_PFS, NGROUPS };
#define HEAD(t)       {t, 0, 0, 0, 0, UI_HEAD, 0, 0}
#define GO(t, g, lab) {t, 0, g, 0, 0, UI_GO, 0, lab}
#define ACT(t, f)     {t, 0, 0, 0, 0, UI_ACTION, 0, f}
#define SW(t, v)      {t, v, 0, 1, 1, UI_ONOFF, 0, 0}
#define LST(t, v, hi, lab) {t, v, 0, hi, 1, UI_LIST, 0, lab}
#define DEP(t, v, hi, lab) {t, v, 0, hi, 1, UI_LIST, UI_DEP, lab}
UI_COLD static const char *lab_cycle(int k)               /* "Presets, Scenes, Stomp" */
{
    static char t[40];
    char *o = t;
    static const char *const nm[3] = {"Presets", "Scenes", "Stomp"};
    volatile float *v[3] = {&s_cyc_pre, &s_cyc_scn, &s_cyc_stomp};
    (void)k;
    for (int i = 0; i < 3; i++) if (*v[i] > 0.5f) { if (o != t) o = put(o, ", "); o = put(o, nm[i]); }
    if (o == t) put(o, "None");
    if (*v[0] > 0.5f && *v[1] > 0.5f && *v[2] > 0.5f) put(t, "All three");   /* (build 105: fits) */
    return t;
}
UI_COLD static const char *lab_fsl(int k) { (void)k; return s_fs_lights < 0.5f ? "Off" : s_fs_colmode < 0.5f ? "On, by mode" : "On, yellow"; }
UI_COLD static const char *lab_geq(int k) { (void)k; return geq_on > 0.5f ? "On" : "Off"; }
static const struct ui_param g_fs[] = {
    HEAD("Modes"), LST("Mode", &s_fs_mode, 3, lab_fs_mode), GO("Mode Cycle", GR_CYCLE, lab_cycle),
    LST("Looper Mode", &s_loop_via, 2, lab_loop_via),
    HEAD("Stomp Mode"), LST("Left Footswitch", &s_fs_l, FS_LAST, lab_fs), LST("Right Footswitch", &s_fs_r, FS_LAST, lab_fs),
    HEAD("Both Footswitches"), LST("Tap Both", &s_both_tap, 2, lab_both), LST("Hold Both", &s_both_hold, 2, lab_both),
    LST("Hold Time", &s_tun_hold, 2, lab_tun_hold),
    HEAD("Presets"), SW("Wrap Around", &s_wrap), SW("After a Preset: Scenes", &s_jump_scn),
    LST("Preset at Power-On", &s_boot_preset, 2, lab_boot),
    HEAD("Lights"), GO("Footswitch Lights", GR_FSL, lab_fsl),   /* (the last two: not on the Tiny Stomp) */
};
static const char *const h_fs[] = {
    0, "What the footswitches do now.", "The modes tapping both goes through.", "How Looper mode is reached.",
    0, "Its action in Stomp mode.", "Its action in Stomp mode.",
    0, "Both footswitches tapped together.", "Both footswitches held.", "How long a hold is.",
    0, "From the last preset to the first.", "Footswitches on Scenes after a preset loads.", "The preset loaded at start.",
    0, "Colours, brightness, unlit lights.",
};
static const struct ui_param g_cycle[] = {
    HEAD("In the Cycle"), SW("Presets", &s_cyc_pre), SW("Scenes", &s_cyc_scn), SW("Stomp", &s_cyc_stomp),
};
static const char *const h_cycle[] = {0, "Previous / next preset.", "Previous / next scene.", "The footswitches' own actions."};
static const struct ui_param g_fsl[] = {
    HEAD("Lights"), SW("Lights", &s_fs_lights), LST("Brightness", &s_fs_bright, 2, lab_fs_bright),
    LST("Unlit Lights", &s_fs_dim, 1, lab_fs_dim),
    HEAD("Colours"), LST("Colours", &s_fs_colmode, 1, lab_fs_colmode),
    {"Presets", &s_fsc[0], 0, FS_COLOURS - 1, 1, UI_LIST, UI_DEPN, lab_fs_col},
    {"Scenes", &s_fsc[1], 0, FS_COLOURS - 1, 1, UI_LIST, UI_DEPN, lab_fs_col},
    {"Stomp", &s_fsc[2], 0, FS_COLOURS - 1, 1, UI_LIST, UI_DEPN, lab_fs_col},
    {"Looper", &s_fsc[3], 0, FS_COLOURS - 1, 1, UI_LIST, UI_DEPN, lab_fs_col},
    HEAD("Looper and Tuner"), LST("Looper Lights", &s_fs_loopc, 1, lab_fs_loopc), LST("Tuner Lights", &s_fs_tunc, 1, lab_fs_tunc),
};
static const char *const h_fsl[] = {
    0, "The footswitch lights on or off.", "How bright a lit one is.", "Unlit ones: off, or dimly lit.",
    0, "By mode: a colour per footswitch mode.", "The colour in Presets mode.", "The colour in Scenes mode.",
    "The colour in Stomp mode.", "The colour in Looper mode.",
    0, "The mode's colour, or by the looper's state.", "Yellow, or a colour by the tuning.",
};
static const struct ui_param g_kb[] = {
    HEAD("Knob"), LST("Direction", &s_knob_rev, 1, lab_dir), LST("Fast Turning", &s_accel, 2, lab_accel),
    LST("Hold to Move a Block", &s_hold, 4, lab_hold), LST("Turning on Home Loads", &s_turn_load, 1, lab_turn_load),
    SW("Double Press Resets", &s_dbl_def),                                          /* build 156 */
    HEAD("Lists"), LST("Preset List Loads", &s_list_load, 1, lab_list_load), LST("List Settings", &s_list_hold, 1, lab_list_rows),
    HEAD("Buttons"), LST("Block Buttons", &s_module, 1, lab_module), GO("Button Shortcuts", GR_BTN, 0),
    ACT("Reset the Buttons", act_bind_reset),
    HEAD("Looper and Drums Buttons"), SW("EQ + Mod: Looper Page", &s_loop_page),
    LST("Delay + Reverb Buttons", &s_dr_via, 1, lab_dr_via), SW("Delay + Reverb: Drums Page", &s_dr_page),
};
static const char *const h_kb[] = {
    0, "Which way turning goes.", "Fast turns while editing go further.", "Hold the knob on a block to move it.",
    "The preset you stop on, or each one you pass.", "Press a dial or slider twice: its default.",
    0, "Turning the preset list loads at once, or not.", "A press opens the list, or edits in place.",
    0, "A block button opens its page, or switches it.", "Button assignments for pages and actions.",
    "The buttons as they came.",
    0, "EQ + Mod open the Looper page, or just switch it.", "Start / stop the drums, or their blocks only.",
    "Delay + Reverb open the Drums page, or just switch.",
};
static const struct ui_param g_kb_tiny[] = {   /* the Tiny Stomp: no buttons; its menu instead */
    HEAD("Knob"), LST("Direction", &s_knob_rev, 1, lab_dir), LST("Fast Turning", &s_accel, 2, lab_accel),
    LST("Hold to Move a Block", &s_hold, 4, lab_hold), LST("Turning on Home Loads", &s_turn_load, 1, lab_turn_load),
    SW("Double Press Resets", &s_dbl_def),                                          /* build 156 */
    HEAD("Lists"), LST("Preset List Loads", &s_list_load, 1, lab_list_load), LST("List Settings", &s_list_hold, 1, lab_list_rows),
    HEAD("Menu"), LST("Open the Menu", &s_ko_menu, 2, lab_ko_menu), SW("Double Press Opens It", &s_ko_dbl),
    LST("Footswitches in Menus", &s_ko_fs, 2, lab_ko_fs), SW("Settings + Save Icons", &s_ko_btns),
};
static const char *const h_kb_tiny[] = {
    0, "Which way turning goes.", "Fast turns while editing go further.", "Hold the knob on a block to move it.",
    "The preset you stop on, or each one you pass.", "Press a dial or slider twice: its default.",
    0, "Turning the preset list loads at once, or not.", "A press opens the list, or edits in place.",
    0, "The menu icon on Home, a hold on Home, or both.", "Press the knob twice fast on Home.",
    "What the footswitches do in menus.", "Top left on the Performance Home.",
};
static const char *const h_btn[] = {   /* (one line for every shortcut row: the headings get it too, unseen) */
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "Press, then press the button or pair for it.",
    "Press, then press the button or pair for it.", "The buttons that open each block's page.",
    "The buttons that switch each block.",
};
static const struct ui_param g_btn[] = {
    HEAD("Pages"), BROW("Settings", 1), BROW("Global EQ", 3), BROW("Mixer", 14), BROW("Home Page", 4), BROW("Looper", 5),
    BROW("Drums", 6),
    HEAD("Tools"), BROW("Tuner", 7), BROW("Tap Tempo", 8), BROW("Back", 0), BROW("Save", 2),
    HEAD("Presets and Scenes"), BROW("Previous Preset", 9), BROW("Next Preset", 10), BROW("Previous Scene", 11),
    BROW("Next Scene", 12), BROW("Footswitch Mode", 13),
    HEAD("Blocks"), GO("Block Pages", GR_BTNP, 0), GO("Block On/Off", GR_BTNO, 0),
};
static const struct ui_param g_btnp[] = {
    HEAD("Open the Page"), BROW("Gate", 15), BROW("OD/FX", 16), BROW("Amp", 17), BROW("Cab", 18), BROW("EQ", 19),
    BROW("Mod", 20), BROW("Delay", 21), BROW("Reverb", 22),
};
static const struct ui_param g_btno[] = {
    HEAD("Switch On / Off"), BROW("Gate", 23), BROW("OD/FX", 24), BROW("Amp", 25), BROW("Cab", 26), BROW("EQ", 27),
    BROW("Mod", 28), BROW("Delay", 29), BROW("Reverb", 30),
};
static const struct ui_param g_sound[] = {
    HEAD("Input and Output"), {"Input Trim", &s_in_trim, -12, 12, 1, UI_DB, 0, 0}, LST("Output", &s_out_stereo, 1, lab_out),
    SW("Pedal Sound to Outputs", &s_monitor), SW("Input De-emphasis", &s_in_flat),              /* build 157 (named 158) */
    HEAD("Global EQ"), GO("Global EQ", GR_GEQ, lab_geq),
    HEAD("Defaults"), LST("New Amp Engine", &s_def_amp, 1, amp_def_label), LST("New Cab Length", &s_def_cab, CAB_LENS - 1, cab_len_label),
    HEAD("Amp Models"), {"Normalize Level", &s_nz_level, -12, 12, 0.5f, UI_DBH, 0, 0},   /* #98 (levels.h) */
    HEAD("Presets and Chains"), LST("Tails Across Presets", &s_tails, 2, lab_tails), SW("Wah in Fixed Chains", &s_wah_fixed),
    LST("Delays at a Load", &s_dly_keep, 1, lab_dly_keep),
};
static const char *const h_sound[] = {
    0, "The input's level, before everything.", "Mono, or stereo out of both outputs.", "Off: only USB gets the sound.",
    "Removes the input's treble lift, as stock. Off: brighter.",
    0, "The output EQ for all presets.",
    0, "What a new Amp starts with.", "What a new Cab starts with.",
    0, "How loud Normalize sets models. Moves every normalized model.",
    0, "Delay and reverb tails on a preset change.", "Fixed chains get a Wah block.",
    "Delays take the tempo, or keep their saved time.",
};
static const struct ui_param g_dsp[] = {
    HEAD("Protection"), LST("Overload Protection", &s_ovl, 2, lab_ovl), DEP("Act After", &s_ovl_delay, 4, lab_ovl_delay),
    SW("Wait After Switch", &s_ovl_grace), DEP("Wait Length", &s_grace_t, 4, lab_grace_t),
    HEAD("Warning"), SW("DSP Limit Warning", &s_ovl_warn), DEP("Warn After", &s_warn_t, 4, lab_warn_t),
    HEAD("Guard"), SW("Overload Guard", &s_ovl_guard), DEP("Guard Limit", &s_ovl_lim, 5, lab_ovl_lim),
    HEAD("Display"), SW("DSP Load in Top Bar", &s_dsp),
};
static const char *const h_dsp[] = {
    0, "Action when DSP load is too high.", "How long it waits before acting.", "No action just after a preset change.",
    "How long that wait is.",
    0, "A message when the load nears the limit.", "How long it stays near it first.",
    0, "Keeps blocks off that would go over the limit.", "The load the guard keeps under.",
    0, "The DSP load at the top of every page.",
};
static const struct ui_param g_look[] = {
    HEAD("Look"), {"Theme", &set_theme, 0, UI_THEMES, 1, UI_LIST, 0, theme_label}, LST("Preset Name Size", &s_name_size, 2, lab_name_size),
    LST("Edited Mark", &s_edited_word, 1, lab_edited), LST("Chain Tiles Show", &s_tiles, 2, lab_tiles),
    LST("Scenes on Home", &s_show_scn, 1, lab_show_scn), SW("Level Meters", &s_meters),
    LST("Home Screen", &s_home, 1, lab_home), LST("Tile Labels", &s_tile_names, 1, lab_tile_lab),   /* #79 */
    LST("Block Controls", &s_dials, 1, lab_dials), LST("Dial Position", &s_dial_pos, 1, lab_dial_pos),   /* build 154 */
    HEAD("Top Bar"), SW("DSP Load", &s_dsp), LST("Battery", &s_battery, 3, lab_battery), SW("Footswitch Bar", &s_bar),
    HEAD("Messages"), LST("Message Time", &s_msg, 3, lab_msg),
};
static const char *const h_look[] = {
    0, "Colour theme. Previews as you turn.", "The preset name on Home.", "How an edited preset is marked.",
    "What the chain tiles show.", "The scene boxes by the preset name.", "Level meters on Home, pages, the Mixer.",
    "The preset big, or the chain.", "Blocks on the chain as icons or names.",
    "A block's sliding controls as dials, or sliders.", "The dials above the other rows, or at the bottom.",
    0, "The DSP load at the top.", "The battery at the top.", "Home's footswitch bar.",
    0, "How long messages stay.",
};
/* MIDI (build 104): what goes out, and which ports, as switches; stored packed (midi_send, midi_ports: midi_masks) */
static volatile float s_midi_tx = 0, s_pc_off = 0;
static volatile float s_mo[7] = {1, 1, 1, 1, 0, 0, 1};    /* preset, scene, block, tuner, tap, clock, mapped */
static volatile float s_mport[3] = {1, 1, 0};             /* USB MIDI, Bluetooth MIDI, MIDI thru */
static volatile float s_mo_mask = 79, s_mport_mask = 3;
enum { MO_PC, MO_SCENE, MO_BLOCK, MO_TUNER, MO_TAP, MO_CLOCK, MO_CC };
/* MIDI out (v41): what the pedal changed, as a controller would send it (the same numbers MIDI in understands) */
#define MIDI_CC_LOOP   60                                  /* v45: 60 rec / play / dub, 61 stop / play, 62 undo, 63 clear */
#define MIDI_CC_TAP    64
#define MIDI_CC_TUNER  68
#define MIDI_CC_SCENE  69                                  /* value 0..3: scene 1..4 (as Helix's snapshots) */
#define MIDI_CC_HOME   70                                  /* (>= 64) HOME: the Performance Home <-> the chain view (#79) */
#define MIDI_CC_PREV   71
#define MIDI_CC_NEXT   72
#define MIDI_CC_BLOCK  80                                  /* 80..87: the blocks in chain order */
static void midi_send_ch(int k, int ch, uint8_t st, uint8_t d1, uint8_t d2);   /* (below) */
#define midi_send(k, st, d1, d2) midi_send_ch(k, 0, st, d1, d2)

UI_COLD static const char *lab_midi_tx(int i) { return i <= 0 ? "Receive channel" : lab_midi_ch(i); }
LABELS(lab_pc_off, "PC 0 = Preset 1", "PC 1 = Preset 1")
LABELS(lab_mo_pc, "Off", "Program change")
LABELS(lab_mo_scene, "Off", "CC 69")
LABELS(lab_mo_block, "Off", "CC 80-87")
LABELS(lab_mo_tuner, "Off", "CC 68")
LABELS(lab_mo_tap, "Off", "CC 64")
LABELS(lab_mo_clock, "Off", "Clock")
LABELS(lab_mo_cc, "Off", "Their CC")
static const char *act_cc_add(int run);
UI_COLD static const char *lab_num(int i) { static char t[2][8]; static unsigned k; char *b = t[k++ & 1]; fmt_u(b, (uint32_t)(i < 0 ? 0 : i))[0] = 0; return b; }
static const char *lab_in_n(int k);
UI_COLD static const char *lab_out_n(int k)               /* "5 of 7 on" */
{
    static char t[16];
    int n = 0;
    (void)k;
    for (int i = 0; i < 7; i++) n += s_mo[i] > 0.5f;
    put(fmt_u(t, (uint32_t)n), " of 7 on");
    return t;
}
static const struct ui_param g_midi[] = {
    HEAD("Channels"), {"Receive On", &s_midi_ch, 0, 16, 1, UI_LIST, 0, lab_midi_ch}, {"Send On", &s_midi_tx, 0, 16, 1, UI_LIST, 0, lab_midi_tx},
    HEAD("Messages"), GO("Incoming", GR_IN, lab_in_n), GO("Outgoing", GR_OUT, lab_out_n), GO("MIDI Monitor", GR_MON, 0),
    HEAD("CC Mapping"), ACT("MIDI Learn", act_cc_learn), LST("Learn Into", &s_cc_into, 1, lab_cc_into), ACT("Add Mapping", act_cc_add),
    HEAD("Program Change"), LST("PC Offset", &s_pc_off, 1, lab_pc_off),
    HEAD("Clock"), SW("Clock Sets the Tempo", &s_midi_clock), SW("Send Clock", &s_mo[MO_CLOCK]),
    LST("Delays at a Load", &s_dly_keep, 1, lab_dly_keep),
    HEAD("Ports"), SW("USB MIDI", &s_mport[0]), SW("Bluetooth MIDI", &s_mport[1]), SW("MIDI Thru", &s_mport[2]),
};
static const char *const h_midi[] = {
    0, "The channel it listens on.", "The channel it sends on.",
    0, "All messages the pedal responds to: built-in and mapped.", "What the pedal sends when you change something.",
    "Messages in and out, as they come.",
    0, "Select a control, then move a MIDI knob.", "Where a learnt CC goes: global or this preset.",
    "Map a CC to a parameter without a controller.",
    0, "Which program change loads preset 1.",
    0, "MIDI clock in sets the tap tempo.", "Sends MIDI clock at the tap tempo.", "Delays take the tempo, or keep their saved time.",
    0, "MIDI over USB.", "MIDI over Bluetooth.", "Messages from one port go out of the other.",
};
static const struct ui_param g_out[] = {
    HEAD("Presets and Scenes"), {"Preset Change", &s_mo[MO_PC], 0, 1, 1, UI_ONOFF, 0, lab_mo_pc},
    {"Scene Change", &s_mo[MO_SCENE], 0, 1, 1, UI_ONOFF, 0, lab_mo_scene},
    HEAD("Blocks"), {"Block On/Off", &s_mo[MO_BLOCK], 0, 1, 1, UI_ONOFF, 0, lab_mo_block},
    HEAD("Tools"), {"Tuner On/Off", &s_mo[MO_TUNER], 0, 1, 1, UI_ONOFF, 0, lab_mo_tuner},
    {"Tap Tempo", &s_mo[MO_TAP], 0, 1, 1, UI_ONOFF, 0, lab_mo_tap}, {"MIDI Clock", &s_mo[MO_CLOCK], 0, 1, 1, UI_ONOFF, 0, lab_mo_clock},
    HEAD("Mapped"), {"Mapped Parameters", &s_mo[MO_CC], 0, 1, 1, UI_ONOFF, 0, lab_mo_cc},
};
static const char *const h_out[] = {
    0, "A program change when a preset loads.", "CC 69 (0-3) when a scene changes.",
    0, "CC 80-87 when a block goes on or off.",
    0, "CC 68 when the tuner opens or closes.", "CC 64 when you tap the tempo.", "MIDI clock at the tap tempo.",
    0, "Sends the CC when a mapped parameter changes on the pedal.",
};
/* the CC editor (ccmap.h): rows bound to the entry's copy (cced_*), applied by cced_poll; its own copy of the rows
 * (the Parameter list's length is the number of targets: cced_init) */
static volatile float cced_cc, cced_ch, cced_t, cced_lo, cced_hi, cced_pre;
static const char *lab_cc_t(int i);
static const char *act_cc_rm(int run);
static const struct ui_param g_cced0[] = {
    HEAD("Message"), LST("CC Number", &cced_cc, 127, lab_num), LST("Channel", &cced_ch, 16, lab_midi_tx),
    HEAD("Target"), LST("Parameter", &cced_t, 0, lab_cc_t), {"Min", &cced_lo, 0, 1, 0.01f, UI_PCT, 0, 0},
    {"Max", &cced_hi, 0, 1, 0.01f, UI_PCT, 0, 0},
    HEAD("Mapping"), LST("Map", &cced_pre, 1, lab_cc_into), ACT("Remove", act_cc_rm),
};
#define CCED_N (sizeof g_cced0 / sizeof g_cced0[0])
static struct ui_param g_cced[CCED_N] SDRAM_CC;
/* build 122 (#64): the same editor for a pedal's control (build 124: its state; cced_open sets the list's ends), and
 * for a button's (Toggle Controls: its value off / on) */
static const char *lab_exp_ab(int i);
static const struct ui_param g_cced_exp[] = {
    HEAD("Pedal"), {"State", &cced_cc, EXP_CC, EXP_CC, 1, UI_LIST, 0, lab_exp_ab},
    HEAD("Target"), LST("Parameter", &cced_t, 0, lab_cc_t), {"At Heel", &cced_lo, 0, 1, 0.01f, UI_PCT, 0, 0},
    {"At Toe", &cced_hi, 0, 1, 0.01f, UI_PCT, 0, 0},
    HEAD("Mapping"), LST("Map", &cced_pre, 1, lab_cc_into), ACT("Remove", act_cc_rm),
};
#define CCED_EXP_N (sizeof g_cced_exp / sizeof g_cced_exp[0])
_Static_assert(CCED_EXP_N <= CCED_N, "g_cced_exp");
static const struct ui_param g_cced_tg[] = {
    HEAD("Target"), LST("Parameter", &cced_t, 0, lab_cc_t), {"Off", &cced_lo, 0, 1, 0.01f, UI_PCT, 0, 0},
    {"On", &cced_hi, 0, 1, 0.01f, UI_PCT, 0, 0},
    HEAD("Mapping"), LST("Map", &cced_pre, 1, lab_cc_into), ACT("Remove", act_cc_rm),
};
#define CCED_TG_N (sizeof g_cced_tg / sizeof g_cced_tg[0])
static const char *const h_cced[] = {
    0, "The CC number it listens for.", "Receive channel: the one MIDI listens on.",
    0, "What it moves.", "Value at CC 0. Set Min above Max to reverse.", "Value at CC 127.",
    0, "Global, or this preset only.", "Takes the mapping away.",
};
static const char *const h_cced_exp[] = {
    0, "Which state of the pedal: a button set to Next State steps through them.",
    0, "What it moves.", "Value with the pedal back. Above At Toe reverses it.", "Value with the pedal forward.",
    0, "Global, or this preset only.", "Takes the mapping away.",
};
_Static_assert(sizeof h_cced_exp / sizeof *h_cced_exp == CCED_EXP_N, "h_cced_exp");
static const char *const h_cced_tg[] = {
    0, "What it moves.", "Value with the button off. Above On reverses it.", "Value with the button on.",
    0, "Global, or this preset only.", "Takes the mapping away.",
};
_Static_assert(sizeof h_cced_tg / sizeof *h_cced_tg == CCED_TG_N, "h_cced_tg");
static const struct ui_param g_usbbt[] = {
    HEAD("USB Audio"), LST("Record", &s_rec_src, 2, lab_rec), {"Record Level", &s_rec_db, -12, 12, 1, UI_DB, 0, 0},
    {"Playback Level", &s_play, 0, 1, 0.05f, UI_PCT, 0, 0}, SW("Playback Follows Knob", &s_play_knob),
    HEAD("USB"), SW("Screen Sharing", &s_screen_share),
    HEAD("Bluetooth"), SW("Bluetooth", &s_ble), {"Bluetooth Audio", &s_bt_audio, 0, 1, 1, UI_ONOFF, UI_DEP, 0},
};
static const char *const h_usbbt[] = {
    0, "What a computer records.", "The recording's level.", "The computer's sound at the outputs.",
    "The master knob sets the playback level too.",
    0, "The Manager can show this screen.",
    0, "Off: Bluetooth MIDI, audio and Manager connection are off.", "Bluetooth audio to the outputs.",
};
static const struct ui_param g_power[] = {
    HEAD("Charging"), SW("Charge from Computer", &set_charge_usb), LST("Low Battery Warning", &s_low_bat, 3, lab_low_bat),
    SW("Exact Battery Level", &s_bat_exact),
    HEAD("Startup"), LST("Preset at Power-On", &s_boot_preset, 2, lab_boot),
};
static const char *const h_power[] = {
    0, "Off: the pedal runs on its battery when on USB.", "A message when the battery gets low.",
    "Off: as the stock firmware, in steps of about 5 %.",
    0, "The preset loaded at start.",
};
static const struct ui_param g_info[] = {
    HEAD("About"), GO("Info", GR_INFOP, 0), HEAD("Reset"), ACT("Reset All Settings", act_reset),
};
static const char *const h_info[] = {
    0, "Firmware, hardware, battery and storage.", 0, "Resets all settings. Presets, IRs and models stay. Press twice.",
};
static const char *act_report(int run);
static const struct ui_param g_dev[] = {
    HEAD("Tools"), GO("Pin Monitor", GR_PINS, 0), GO("Find a Port", GR_FIND, 0), GO("Controls Test", GR_CTRL, 0),
    GO("Audio and DSP", GR_AUDIO, 0), GO("MIDI and USB Monitor", GR_MON, 0), GO("Battery and Power", GR_BATT, 0),
    GO("Crash Log", GR_CRASH, 0),
    HEAD("Settings"), GO("Advanced Settings", GR_ADV, 0),
    HEAD("Reports"), ACT("Save a Report", act_report),
};
static const char *const h_dev[] = {
    0, "Every pin's level, live. For unmapped ports.", "Finds the pins a jack uses: e.g. the Tiny Stomp's Exp / Ctrl.",
    "Every button, footswitch and knob as it is read.", "DSP load, overloads, levels.", "MIDI messages in and out.",
    "Battery, charging, USB power.", "The last crash or hang, if any.",
    0, "Settings normal use doesn't need.",
    0, "Pins, Find a Port, crash and settings, for a bug report.",
};
LABELS(lab_set_home, "Cards", "List (as before)")
static const struct ui_param g_adv[] = {
    HEAD("Screen"), LST("Screen Updates", &s_lcd_whole, 1, lab_lcd_whole), LST("Settings Home", &s_set_order, 1, lab_set_home),
    HEAD("Processor"), SW("CPU Data Cache", &s_dcache),
};
static const char *const h_adv[] = {
    0, "Whole frames: slower, no tearing.", "Settings' categories as cards or a list.",
    0, "Off only if USB misbehaves.",
};
/* the Developer pages of lines (settings.h) */
static int pins_line(int i, char *l, char *v);
static int find_line(int i, char *l, char *v);
static int ctrl_line(int i, char *l, char *v);
static int audio_line(int i, char *l, char *v);
static int batt_line(int i, char *l, char *v);
static int crash_line(int i, char *l, char *v);
static int mon_line(int i, char *l, char *v);
static const char *const h_pins[] = {"Press: changing pins only. SAVE: report."};
static const char *const h_find[] = {"Press: next step. SAVE: save a report."};
static const char *const h_mon[] = {"Press: pause. SAVE: clear."};
#define GRH(name, p, h) {name, p, sizeof p / sizeof p[0], 0, h, 0, 0, 0, 0}
#define CARD(name, p, h, ic, col, desc) {name, p, sizeof p / sizeof p[0], 0, h, 0, ic, col, desc}
#define LINES(name, f, h) {name, 0, 0, 0, h, f, 0, 0, 0}
_Static_assert(sizeof h_fs / sizeof *h_fs == sizeof g_fs / sizeof *g_fs, "h_fs");
_Static_assert(sizeof h_cycle / sizeof *h_cycle == sizeof g_cycle / sizeof *g_cycle, "h_cycle");
_Static_assert(sizeof h_fsl / sizeof *h_fsl == sizeof g_fsl / sizeof *g_fsl, "h_fsl");
_Static_assert(sizeof h_kb / sizeof *h_kb == sizeof g_kb / sizeof *g_kb, "h_kb");
_Static_assert(sizeof h_kb_tiny / sizeof *h_kb_tiny == sizeof g_kb_tiny / sizeof *g_kb_tiny, "h_kb_tiny");
_Static_assert(sizeof h_btn / sizeof *h_btn == sizeof g_btn / sizeof *g_btn, "h_btn");
_Static_assert(sizeof h_sound / sizeof *h_sound == sizeof g_sound / sizeof *g_sound, "h_sound");
_Static_assert(sizeof h_dsp / sizeof *h_dsp == sizeof g_dsp / sizeof *g_dsp, "h_dsp");
_Static_assert(sizeof h_look / sizeof *h_look == sizeof g_look / sizeof *g_look, "h_look");
_Static_assert(sizeof h_midi / sizeof *h_midi == sizeof g_midi / sizeof *g_midi, "h_midi");
_Static_assert(sizeof h_out / sizeof *h_out == sizeof g_out / sizeof *g_out, "h_out");
_Static_assert(sizeof h_cced / sizeof *h_cced == CCED_N, "h_cced");
_Static_assert(sizeof h_usbbt / sizeof *h_usbbt == sizeof g_usbbt / sizeof *g_usbbt, "h_usbbt");
_Static_assert(sizeof h_power / sizeof *h_power == sizeof g_power / sizeof *g_power, "h_power");
_Static_assert(sizeof h_info / sizeof *h_info == sizeof g_info / sizeof *g_info, "h_info");
_Static_assert(sizeof h_dev / sizeof *h_dev == sizeof g_dev / sizeof *g_dev, "h_dev");
_Static_assert(sizeof h_adv / sizeof *h_adv == sizeof g_adv / sizeof *g_adv, "h_adv");
static const struct ui_group groups_def[NGROUPS] = {
    [GR_FS] = CARD("Footswitches", g_fs, h_fs, ic_footswitches, RGB565(245, 184, 32), "Modes, Stomp mode, lights"),
    [GR_KB] = CARD("Knob and Buttons", g_kb, h_kb, ic_knob, RGB565(90, 169, 230), "Knob, lists, button shortcuts"),
    [GR_SOUND] = CARD("Sound", g_sound, h_sound, ic_sound, RGB565(224, 112, 58), "Input, output, global EQ"),
    [GR_MIXER] = {"Mixer", 0, 0, &mixer_page, 0, 0, ic_mixer, RGB565(160, 123, 232), "Preset, guitar, looper levels"},
    [GR_DSP] = CARD("DSP and Overloads", g_dsp, h_dsp, ic_dsp, RGB565(226, 85, 85), "Overload protection, guard"),
    [GR_LOOK] = CARD("Appearance", g_look, h_look, ic_appearance, RGB565(76, 192, 166), "Theme, Home, the top bar"),
    [GR_MIDI] = CARD("MIDI", g_midi, h_midi, ic_midi, RGB565(217, 138, 208), "Channels, mapping, ports"),
    [GR_USBBT] = CARD("USB and Bluetooth", g_usbbt, h_usbbt, ic_usb, RGB565(111, 195, 224), "USB audio, Bluetooth"),
    [GR_POWER] = CARD("Power", g_power, h_power, ic_power, RGB565(201, 165, 59), "Charging, battery, start-up"),
    [GR_EXP] = {"Expression Pedal", exp_rows, 2, 0, exp_help, 0, ic_expression, RGB565(127, 179, 106), "Pedals, footswitches, what they move"},
    [GR_INFO] = CARD("Info and Reset", g_info, h_info, ic_info, RGB565(154, 160, 171), "Firmware info, reset settings"),
    [GR_DEV] = CARD("Developer", g_dev, h_dev, ic_developer, RGB565(127, 168, 216), "Pins, monitors, crash log"),
    [GR_FSL] = GRH("Footswitch Lights", g_fsl, h_fsl),
    [GR_CYCLE] = GRH("Mode Cycle", g_cycle, h_cycle),
    [GR_BTN] = GRH("Button Shortcuts", g_btn, h_btn),
    [GR_BTNP] = GRH("Block Pages", g_btnp, h_btn),
    [GR_BTNO] = GRH("Block On/Off", g_btno, h_btn),
    [GR_GEQ] = {"Global EQ", 0, 0, &geq_block, 0, 0, 0, 0, 0},
    [GR_IN] = {"Incoming", cc_rows, 0, 0, 0, 0, 0, 0, 0},   /* (rows, help: cc_rows_build) */
    [GR_CCED] = {"CC", g_cced, CCED_N, 0, h_cced, 0, 0, 0, 0},   /* (its title: the CC, cced_open) */
    [GR_OUT] = GRH("Outgoing", g_out, h_out),
    [GR_MON] = LINES("MIDI Monitor", mon_line, h_mon),
    [GR_INFOP] = LINES("Info", 0, 0),
    [GR_PINS] = LINES("Pin Monitor", pins_line, h_pins),
    [GR_FIND] = LINES("Find a Port", find_line, h_find),
    [GR_CTRL] = LINES("Controls Test", ctrl_line, 0),
    [GR_AUDIO] = LINES("Audio and DSP", audio_line, 0),
    [GR_BATT] = LINES("Battery and Power", batt_line, 0),
    [GR_CRASH] = LINES("Crash Log", crash_line, 0),
    [GR_ADV] = GRH("Advanced Settings", g_adv, h_adv),
    [GR_PEDAL] = {"Pedal", pd_rows, 0, 0, pd_help, 0, 0, 0, 0},   /* build 124: a pedal's page (pedals.h; its name) */
    [GR_PSET] = GRH("Add a Pedal", g_pset, h_pset),
    [GR_PCAL] = GRH("Calibrate", g_pcal, h_pcal),        /* build 125 */
    [GR_PFS] = GRH("Footswitch", g_pfs, h_pfs),
};
static struct ui_group groups[NGROUPS] OCRAM_BUF;                    /* (as shown: groups_init) */
/* A new setting goes at the end: the first settings image holds the first ones (settings_save), so a firmware that
 * reads only that image (build 108 and older) keeps finding the settings it knows. */
static const struct { const char *key; volatile float *v; float lo, hi; } skeys[] = {
    {"charge_usb", &set_charge_usb, 0, 1}, {"theme", &set_theme, 0, UI_THEMES},
    {"name_size", &s_name_size, 0, 2}, {"tiles", &s_tiles, 0, 2}, {"fs_bar", &s_bar, 0, 1},
    {"show_dsp", &s_dsp, 0, 1}, {"battery", &s_battery, 0, 3}, {"edited_mark", &s_edited_word, 0, 1}, {"msg_time", &s_msg, 0, 3},
    {"knob_rev", &s_knob_rev, 0, 1}, {"accel", &s_accel, 0, 2}, {"hold_move", &s_hold, 0, 4},
    {"list_load", &s_list_load, 0, 1}, {"module_btn", &s_module, 0, 1},
    {"fs_left", &s_fs_l, 0, FS_LAST}, {"fs_right", &s_fs_r, 0, FS_LAST},   /* (v43: Stomp mode's jobs; names kept: Manager) */
    {"fs_mode", &s_fs_mode, 0, 3}, {"fs_both_tap", &s_both_tap, 0, 2}, {"fs_both_hold", &s_both_hold, 0, 2},
    {"fs_hold_time", &s_tun_hold, 0, 2}, {"knob_menu", &s_ko_menu, 0, 2}, {"knob_fs", &s_ko_fs, 0, 2},   /* (v62) */
    {"fs_cyc_presets", &s_cyc_pre, 0, 1}, {"fs_cyc_scenes", &s_cyc_scn, 0, 1}, {"fs_cyc_stomp", &s_cyc_stomp, 0, 1},
    {"loop_via", &s_loop_via, 0, 2}, {"loop_pos", &s_loop_pos, 0, 1}, {"loop_after", &s_loop_after, 0, 1},
    {"loop_level", &s_loop_level, -12, 6},
    {"dr_pat", &s_dr_pat, 0, DRUMS_PATTERNS - 1}, {"dr_bpm", &s_dr_bpm, 40, 240}, {"dr_level", &s_dr_level, -24, 6},
    {"dr_tap", &s_dr_tap, 0, 1}, {"dr_via", &s_dr_via, 0, 1},
    {"loop_page", &s_loop_page, 0, 1}, {"dr_page", &s_dr_page, 0, 1},   /* v52 */
    {"loop_keep", &s_loop_keep, 0, 1},                                  /* v52b */
    {"loop_start", &s_loop_start, 0, 1}, {"dr_start", &s_dr_start, 0, 1},   /* v54 */
    {"cc_into", &s_cc_into, 0, 1},                                      /* v55 */
    {"set_order", &s_set_order, 0, 1},                                  /* v56 */
    {"fs_col_pre", &s_fsc[0], 0, FS_COLOURS - 1}, {"fs_col_scn", &s_fsc[1], 0, FS_COLOURS - 1},   /* v57: lights.h */
    {"fs_col_stomp", &s_fsc[2], 0, FS_COLOURS - 1}, {"fs_col_loop", &s_fsc[3], 0, FS_COLOURS - 1},
    {"fs_col_mode", &s_fs_colmode, 0, 1}, {"fs_bright", &s_fs_bright, 0, 2}, {"fs_off_dim", &s_fs_dim, 0, 1},
    {"fs_loop_col", &s_fs_loopc, 0, 1}, {"fs_tun_col", &s_fs_tunc, 0, 1},
    {"ovl_guard", &s_ovl_guard, 0, 1}, {"ovl_grace", &s_ovl_grace, 0, 1},                           /* v58, v59g */
    {"ovl_limit", &s_ovl_lim, 0, 5}, {"ovl_grace_t", &s_grace_t, 0, 4},                             /* build 101 */
    {"ovl_delay", &s_ovl_delay, 0, 4}, {"ovl_warn_t", &s_warn_t, 0, 4},                             /* build 101 */
    {"def_amp_mode", &s_def_amp, 0, 1}, {"def_cab_len", &s_def_cab, 0, CAB_LENS - 1},               /* v73 */
    {"exp_en", &s_exp_en, 0, 3}, {"exp_lo", &s_exp_lo, 0, 4095},       /* v60: expr.h (build 124: no exp_slot) */
    {"exp_hi", &s_exp_hi, 0, 4095}, {"exp_btn", &s_exp_btn, 0, 9},
    {"wah_fixed", &s_wah_fixed, 0, 1}, {"tails", &s_tails, 0, 2},   /* (v60e; tails: build 88) */
    {"mix_gtr", &s_mix_gtr, -40, 6}, {"meters", &s_meters, 0, 1}, {"btn_mixer", &bmap[BA_MIXER], 0, BB_ALL},   /* build 92 */
    {"btn_back", &bmap[BA_BACK], 0, BB_ALL}, {"btn_settings", &bmap[BA_SET], 0, BB_ALL},   /* v56: Settings > Buttons */
    {"btn_save", &bmap[BA_SAVE], 0, BB_ALL}, {"btn_geq", &bmap[BA_GEQ], 0, BB_ALL}, {"btn_home", &bmap[BA_HOME], 0, BB_ALL},
    {"btn_looper", &bmap[BA_LOOPER], 0, BB_ALL}, {"btn_drums", &bmap[BA_DRUMS], 0, BB_ALL},
    {"btn_tuner", &bmap[BA_TUNER], 0, BB_ALL}, {"btn_tap", &bmap[BA_TAP], 0, BB_ALL},
    {"btn_prev_pre", &bmap[BA_PPREV], 0, BB_ALL}, {"btn_next_pre", &bmap[BA_PNEXT], 0, BB_ALL},
    {"btn_prev_scn", &bmap[BA_SPREV], 0, BB_ALL}, {"btn_next_scn", &bmap[BA_SNEXT], 0, BB_ALL},
    {"btn_fs_mode", &bmap[BA_FSMODE], 0, BB_ALL},
    {"btn_gate", &bmap[BA_BLK0], 0, BB_ALL}, {"btn_od", &bmap[BA_BLK0 + 1], 0, BB_ALL},
    {"btn_amp", &bmap[BA_BLK0 + 2], 0, BB_ALL}, {"btn_cab", &bmap[BA_BLK0 + 3], 0, BB_ALL},
    {"btn_eq", &bmap[BA_BLK0 + 4], 0, BB_ALL}, {"btn_mod", &bmap[BA_BLK0 + 5], 0, BB_ALL},
    {"btn_delay", &bmap[BA_BLK0 + 6], 0, BB_ALL}, {"btn_rev", &bmap[BA_BLK0 + 7], 0, BB_ALL},
    {"btn_on_gate", &bmap[BA_ON0], 0, BB_ALL}, {"btn_on_od", &bmap[BA_ON0 + 1], 0, BB_ALL},
    {"btn_on_amp", &bmap[BA_ON0 + 2], 0, BB_ALL}, {"btn_on_cab", &bmap[BA_ON0 + 3], 0, BB_ALL},
    {"btn_on_eq", &bmap[BA_ON0 + 4], 0, BB_ALL}, {"btn_on_mod", &bmap[BA_ON0 + 5], 0, BB_ALL},
    {"btn_on_delay", &bmap[BA_ON0 + 6], 0, BB_ALL}, {"btn_on_rev", &bmap[BA_ON0 + 7], 0, BB_ALL},
    {"fs_to_scenes", &s_jump_scn, 0, 1}, {"list_hold", &s_list_hold, 0, 1},
    {"show_scenes", &s_show_scn, 0, 1}, {"fs_wrap", &s_wrap, 0, 1},
    {"fs_lights", &s_fs_lights, 0, 1}, {"boot_preset", &s_boot_preset, 0, 2},
    {"in_trim", &s_in_trim, -12, 12}, {"ovl_auto", &s_ovl, 0, 2}, {"ovl_warn", &s_ovl_warn, 0, 1}, {"monitor", &s_monitor, 0, 1},
    {"out_stereo", &s_out_stereo, 0, 1},                   /* build 77 */
    {"rec_src", &s_rec_src, 0, 2}, {"rec_db", &s_rec_db, -12, 12}, {"play_level", &s_play, 0, 1},
    {"play_knob", &s_play_knob, 0, 1}, {"low_bat", &s_low_bat, 0, 3}, {"bat_exact", &s_bat_exact, 0, 1},
    {"tuner_out", &s_tun_out, 0, 1}, {"tuner_ref", &s_tun_ref, 430, 450},
    {"midi_ch", &s_midi_ch, 0, 16}, {"midi_clock", &s_midi_clock, 0, 1}, {"dly_keep", &s_dly_keep, 0, 1}, {"midi_out", &s_midi_out, 0, 1}, {"ble", &s_ble, 0, 1},
    {"midi_tx", &s_midi_tx, 0, 16}, {"pc_off", &s_pc_off, 0, 1}, {"midi_send", &s_mo_mask, 0, 127}, {"midi_ports", &s_mport_mask, 0, 7},   /* build 104 */
    {"bt_audio", &s_bt_audio, 0, 1}, {"screen_share", &s_screen_share, 0, 1},   /* (v64b) */
    {"geq", &geq_on, 0, 1}, {"geq_lcut", &geq[0], 20, 1000}, {"geq_bass", &geq[1], -15, 15}, {"geq_bass_hz", &geq[2], 40, 500},
    {"geq_lmid", &geq[3], -15, 15}, {"geq_lmid_hz", &geq[4], 50, 1000}, {"geq_lmid_q", &geq[5], 0.3f, 6},
    {"geq_mid", &geq[6], -15, 15}, {"geq_mid_hz", &geq[7], 150, 5000}, {"geq_mid_q", &geq[8], 0.3f, 6},
    {"geq_hmid", &geq[9], -15, 15}, {"geq_hmid_hz", &geq[10], 800, 12000}, {"geq_hmid_q", &geq[11], 0.3f, 6},
    {"geq_treble", &geq[12], -15, 15}, {"geq_treble_hz", &geq[13], 1000, 10000}, {"geq_hcut", &geq[14], 1000, 20000},
    {"geq_level", &geq[15], -12, 12},
    {"tc_bg", &tc[0], 0, 16777215}, {"tc_panel", &tc[1], 0, 16777215}, {"tc_sel", &tc[2], 0, 16777215},
    {"tc_accent", &tc[3], 0, 16777215}, {"tc_text", &tc[4], 0, 16777215}, {"tc_dim", &tc[5], 0, 16777215},
    {"tc_off", &tc[6], 0, 16777215}, {"tc_track", &tc[7], 0, 16777215}, {"tc_gate", &tc[8], 0, 16777215},
    {"tc_od", &tc[9], 0, 16777215}, {"tc_amp", &tc[10], 0, 16777215}, {"tc_cab", &tc[11], 0, 16777215},
    {"tc_eq", &tc[12], 0, 16777215}, {"tc_mod", &tc[13], 0, 16777215}, {"tc_delay", &tc[14], 0, 16777215},
    {"tc_rev", &tc[15], 0, 16777215},
    {"fb_mem", &s_fb_mem, 0, MEM_TYPES - 1}, {"dly_mem", &s_dly_mem, 0, MEM_TYPES - 1},
    {"lcd_dma", &s_lcd_dma, 0, 1}, {"lcd_diff", &s_lcd_diff, 0, 1}, {"lcd_whole", &s_lcd_whole, 0, 1}, {"dcache", &s_dcache, 0, 1},
    {"knob_dbl", &s_ko_dbl, 0, 1},                         /* (build 111) */
    {"exp_wire", &s_exp_wire, 0, 2}, {"exp_cal", &s_exp_cal, 0, 2},   /* build 122 (#63) */
#define PDK(i) {"pd" #i, &s_pd[i - 1], 0, 2178}, {"pn" #i, &s_pn[i - 1], 1, 4}, {"pb" #i, &s_pb[i - 1][0], 0, 10370}, \
               {"pc" #i, &s_pb[i - 1][1], 0, 10370}, {"pj" #i, &s_pa[i - 1][0], 0, PA_FSMODE}, \
               {"pk" #i, &s_pa[i - 1][1], 0, PA_FSMODE}, {"pe" #i, &s_pe[i - 1], 0, 16383},
    PDK(1) PDK(2) PDK(3) PDK(4) PDK(5) PDK(6) PDK(7) PDK(8)   /* build 124 (#66): the pedals (pedals.h) */
    {"loop_stop", &s_loop_stop, 0, 2}, {"loop_sync", &s_loop_sync, 0, 1}, {"loop_auto", &s_loop_auto, 0, 1},   /* build 140 */
    {"loop_decay", &s_loop_decay, 0, 4}, {"loop_undo", &s_loop_undo, 0, 1},
    {"home_view", &s_home, 0, 1}, {"tile_names", &s_tile_names, 0, 1},   /* #79 */
    {"turn_load", &s_turn_load, 0, 1},                                   /* #79 */
    {"knob_btns", &s_ko_btns, 0, 1},                                     /* build 152: the Tiny's Settings / Save icons */
    {"block_dials", &s_dials, 0, 1}, {"dial_pos", &s_dial_pos, 0, 1},    /* build 154 */
    {"dbl_default", &s_dbl_def, 0, 1},                                   /* build 156 */
    {"in_flat", &s_in_flat, 0, 1},                                       /* build 157 */
    {"nz_level", &s_nz_level, -12, 12},                    /* build 163 (#98): Normalize Level (levels.h) */
};

/* theme colours: RGB888 <-> the panel's RGB565 */
static uint16_t c565(float f) { uint32_t v = (uint32_t)f; return (uint16_t)RGB565((v >> 16) & 255u, (v >> 8) & 255u, v & 255u); }
static uint32_t c888(uint16_t c)
{
    uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    return (r * 255u / 31u) << 16 | (g * 255u / 63u) << 8 | (b * 255u / 31u);
}
static void theme_roles(const struct ui_theme *t, uint16_t out[TC_N])   /* struct -> the 16 roles */
{
    const uint16_t r[8] = {t->bg, t->panel, t->sel, t->accent, t->text, t->dim, t->off, t->track};
    for (int i = 0; i < 8; i++) { out[i] = r[i]; out[8 + i] = t->block[i]; }
}
static struct ui_theme theme_now;                          /* the theme in use */
/* the selected theme to the UI whenever it (or a custom colour) changes */
__attribute__((noipa)) static void theme_apply(void)       /* noipa: tests call it */
{
    static float last = -1, last_c[TC_N];
    int changed = set_theme != last;
    for (int i = 0; i < TC_N; i++) changed |= tc[i] != last_c[i];
    if (!changed) return;
    last = set_theme;
    for (int i = 0; i < TC_N; i++) last_c[i] = tc[i];
    int t = (int)(set_theme + 0.5f);
    if (t >= 0 && t < UI_THEMES) theme_now = ui_themes[t];
    else {
        struct ui_theme c = {"Custom", c565(tc[0]), c565(tc[1]), c565(tc[2]), c565(tc[3]), c565(tc[4]), c565(tc[5]),
                             c565(tc[6]), c565(tc[7]), {0}};
        for (int i = 0; i < 8; i++) c.block[i] = tc[8 + i] > 0 ? c565(tc[8 + i]) : 0;
        theme_now = c;
    }
    ui_set_theme(&theme_now);
}
/* the theme in use into the custom colours (a starting point for editing) */
static void theme_copy(void)
{
    uint16_t r[TC_N];
    theme_roles(&theme_now, r);
    for (int i = 0; i < TC_N; i++) tc[i] = i < 8 || r[i] ? (float)c888(r[i]) : 0.0f;
    set_theme = UI_THEMES;
}
#define NSKEYS (sizeof skeys / sizeof skeys[0])
static const char *skeys_name(volatile float *v)           /* a setting's key by its variable ("" if none) */
{
    for (unsigned k = 0; k < NSKEYS; k++) if (skeys[k].v == v) return skeys[k].key;
    return "";
}
/* build 109: two settings images (presets.c): the global CC map and the first settings in the first, the rest in a
 * second. The CC map and the older settings come first, so a firmware that reads only the first image finds all of
 * them (until build 108 everything had to fit one: 198 of 200 were taken). */
_Static_assert(CC_G <= PRESET_MAX && NSKEYS + CC_G <= 2 * PRESET_MAX, "the settings and the global CC map don't fit two settings images");
static float set_saved[NSKEYS] OCRAM_BUF, set_seen[NSKEYS] OCRAM_BUF, set_default[NSKEYS] OCRAM_BUF;   /* (build 109: cold) */
static uint32_t tap_last = 0x80000000u, tap_beat, tap_iv[3];   /* tap tempo (tap_tempo) */
static int tap_n;

static int sidx(volatile float *v) { return (int)(*v + 0.5f); }
static int scenes_in_preset(void)                          /* the preset has scenes (saved or being made), or one is in use */
{
    if (scene_vals || scene_cur) return 1;
    for (int c = 1; c < SCENES; c++)
        for (unsigned k = 0; k < NKEYS; k++) if (sc_live[c][k] != sc_live[0][k]) return 1;
    return 0;
}
static int fs_mode_ok(int m)                               /* mode m is in the cycle now */
{
    if (m == 0) return s_cyc_pre > 0.5f;
    if (m == 1) return s_cyc_scn > 0.5f;
    if (m == 3) return sidx(&s_loop_via) >= 1;            /* (v46b: Looper in the cycle) */
    return s_cyc_stomp > 0.5f;
}
__attribute__((noipa)) static void fs_mode_next(void)      /* both footswitches tapped (noipa: tests call it) */
{
    int m = sidx(&s_fs_mode);
    for (int i = 1; i <= 4; i++)
        if (fs_mode_ok((m + i) % 4)) {
            if ((m + i) % 4 != m) s_fs_mode = (float)((m + i) % 4);   /* (no message: the bar's tag changes) */
            else ui_message("Footswitches: no other mode in the cycle", "");
            return;
        }
    ui_message("Footswitches: no mode in the cycle (Settings)", "");
}
__attribute__((noipa)) static void settings_defaults(void)  /* at start, before settings_load (tests call it) */
{
    for (unsigned k = 0; k < NSKEYS; k++) set_default[k] = *skeys[k].v;
}
/* Reset all settings (a button in Settings): the first press arms it, a second within 3 s does it. */
static uint32_t reset_armed_ms;
static int reset_armed;
static const char *act_reset(int run)
{
    if (reset_armed && main_ms - reset_armed_ms > 3000u) reset_armed = 0;
    if (!run) return reset_armed ? "Press again" : "";
    if (!reset_armed) { reset_armed = 1; reset_armed_ms = main_ms; return "Press again to confirm"; }
    reset_armed = 0;
    for (unsigned k = 0; k < NSKEYS; k++) *skeys[k].v = set_default[k];
    cc_settings_reset();                                   /* v55: the global CC map too */
    return "Settings reset to defaults";
}

/* settings the audio interrupt uses, worked out in the main loop */
static volatile int rec_src = 0;
static volatile int out_st = 0;
static float db_gain(float db)                             /* whole dB (no libm) */
{
    int n = (int)(db < 0 ? -db + 0.5f : db + 0.5f);
    float g = 1, f = db < 0 ? 0.89125094f : 1.12201845f;
    while (n--) g *= f;
    return g;
}
static uint16_t fs_tag_rgb(void);                          /* v57: lights.h */
static void db_follow(const volatile float *db, float *seen, volatile float *gain)   /* a dB setting moved: its gain */
{
    if (*db != *seen) { *seen = *db; *gain = db_gain(*seen); }
}
__attribute__((noipa)) static void prefs_apply(void)       /* every main-loop pass: cheap, and the UI copies (tests call it) */
{
    struct ui_prefs p = {
        .name_size = (uint8_t)sidx(&s_name_size), .tiles = (uint8_t)sidx(&s_tiles), .show_bar = s_bar > 0.5f,
        .show_dsp = s_dsp > 0.5f, .battery = (uint8_t)sidx(&s_battery), .msg_ticks = msg_ticks_tab[sidx(&s_msg) & 3],
        .accel = (uint8_t)sidx(&s_accel), .hold_move = sidx(&s_hold) > 0, .list_load = (uint8_t)sidx(&s_list_load),
        .module_toggle = (uint8_t)sidx(&s_module), .wrap = s_wrap > 0.5f, .set_list = sidx(&s_set_order) == 1, .fs = {(uint8_t)fs_job(0), (uint8_t)fs_job(1)},
        .bpm = (uint16_t)(tap_beat ? 60000u / tap_beat : 0u),
        /* Home's scene boxes: always (Settings), or once the preset has scenes, one is in use, or a footswitch picks them */
        .fs_blk = {(uint8_t)(fs_target(fs_job(0)) + 1), (uint8_t)(fs_target(fs_job(1)) + 1)},   /* build 115 */
        .scene = (uint8_t)(s_show_scn < 0.5f || scene_job(fs_job(0)) || scene_job(fs_job(1))
                           || scenes_in_preset() ? scene_cur + 1 : 0),
        .fs_mode = (uint8_t)(sidx(&s_fs_mode) + 1), .list_hold = s_list_hold > 0.5f, .fs_tag_bg = fs_tag_rgb(),
        .edited_word = s_edited_word > 0.5f,
        .perf = s_home < 0.5f, .names = s_tile_names > 0.5f, .load_each = s_turn_load > 0.5f,   /* #79 */
        .dials = s_dials < 0.5f, .dial_pos = s_dial_pos > 0.5f, .dbl_def = s_dbl_def > 0.5f,                                 /* build 154 */
        .knob_only = (uint8_t)(tiny ? UI_KO_ON | (sidx(&s_ko_menu) != 2 ? UI_KO_ICON : 0) | (sidx(&s_ko_menu) != 1 ? UI_KO_HOLD : 0)
                                      | (s_ko_btns > 0.5f ? UI_KO_BTNS : 0) : 0),          /* v62: the Tiny Stomp */
    };
    for (int s = 0; s < 2; s++) p.fs_txt[s] = fsm_bar(s, fs_job(s) == FS_PP, &p.fs_st[s]);   /* build 117 (#57) */
    ui_set_prefs(&p);
    static float t_in = 0, t_rec = 0, t_loop = 0, t_dr = 1e9f;   /* (the dB settings as their gains last were) */
    db_follow(&s_in_trim, &t_in, &in_gain);
    db_follow(&s_rec_db, &t_rec, &rec_gain);
    db_follow(&s_loop_level, &t_loop, &loop_gain);
    LP.after_rec_dub = s_loop_after > 0.5f;
    LP.stop_mode = sidx(&s_loop_stop);                     /* build 140 */
    LP.fb = loop_decay_tab[sidx(&s_loop_decay) % 5];
    LP.max_slots = s_loop_undo > 0.5f ? 2 : (int)LOOP_SLOTS;
    LP.thresh = s_loop_auto > 0.5f ? LOOP_THRESH : 0.0f;
    LP.rev = s_loop_rev > 0.5f; LP.half = s_loop_half > 0.5f;
    db_follow(&s_dr_level, &t_dr, &dr_gain);               /* v51: the drums */
    DR.pat = sidx(&s_dr_pat);
    /* one tempo, when Tempo follows tap: a tap (or MIDI clock) moves the Tempo setting; the setting moved (Settings,
     * USB) moves the tap tempo (not the delay's time: that is the preset's until the next tap) */
    static uint32_t t_tap;
    static float t_bpm = -1.0f;
    int follow = s_dr_tap > 0.5f;
    if (t_bpm < 0.0f) { t_bpm = s_dr_bpm; t_tap = tap_beat; }   /* (the first pass: as loaded, no change) */
    if (tap_beat != t_tap) {
        t_tap = tap_beat;
        if (follow && tap_beat) {
            uint32_t b = (60000u + tap_beat / 2u) / tap_beat;
            s_dr_bpm = t_bpm = (float)(b < 40u ? 40u : b > 240u ? 240u : b);
            for (unsigned k = 0; k < NSKEYS; k++)          /* (not a change to save: taps, MIDI clock would write the
                                                              flash each time; it goes with the next save) */
                if (skeys[k].v == &s_dr_bpm) set_seen[k] = s_dr_bpm;
        }
    } else if (s_dr_bpm != t_bpm) {
        t_bpm = s_dr_bpm;
        if (follow) tap_beat = t_tap = (uint32_t)(60000.0f / s_dr_bpm + 0.5f);
    }
    float bpm = follow && tap_beat ? 60000.0f / (float)tap_beat : s_dr_bpm;
    DR.bpm = bpm < 40.0f ? 40.0f : bpm > 240.0f ? 240.0f : bpm;   /* (as the setting: what plays is what shows) */
    rec_src = sidx(&s_rec_src);
    out_st = s_out_stereo > 0.5f;
    monitor = s_monitor > 0.5f ? 1.0f : 0.0f;
    in_flat = s_in_flat > 0.5f ? 1.0f : 0.0f;
    play_gain = s_play;
    gtr_gain = s_mix_gtr <= -39.5f ? 0.0f : db_gain(s_mix_gtr);   /* build 92 (#19): the Mixer's Guitar (-40: Off) */
}
static uint32_t set_change_ms;
static int set_pending;

static int set_two;                                         /* build 109: the second settings image holds something */
static void settings_apply(const struct preset *p)
{
    for (uint32_t j = 0; j < p->n; j++)
        if (!cc_load_entry(0, p->e[j].key, p->e[j].v))     /* (v55: "@...": the global CC map) */
            for (unsigned k = 0; k < NSKEYS; k++)
                if (keyeq(p->e[j].key, skeys[k].key)) {
                    float v = p->e[j].v;
                    *skeys[k].v = !(v >= skeys[k].lo) ? skeys[k].lo : v > skeys[k].hi ? skeys[k].hi : v;
                }
}
__attribute__((noipa)) static void settings_load(void)     /* noipa: tests call it */
{
    if (flash_ok) {                                        /* (the second first: if both have a key, the first wins) */
        set_two = !settings2_read(&pbuf) && pbuf.n;
        if (set_two) settings_apply(&pbuf);
        if (!settings_read(&pbuf)) settings_apply(&pbuf);
    }
    for (unsigned k = 0; k < NSKEYS; k++) set_saved[k] = set_seen[k] = *skeys[k].v;
}

__attribute__((noipa)) static int settings_save(void)      /* only when something differs from flash */
{
    int diff = 0;
    for (unsigned k = 0; k < NSKEYS; k++) diff |= *skeys[k].v != set_saved[k];
    diff |= ccg_dirty;                                     /* v55: the global CC map */
    if (!diff) return 0;
    if (!flash_ok) return -1;
    pbuf.name[0] = 0;
    pbuf.n = 0;
    cc_settings_append(&pbuf, &pbuf.n);                    /* (build 109: the CC map first; room asserted above) */
    unsigned j = 0;
    int e = 0;
    for (int part = 0; part < 2 && !e; part++) {           /* build 109: the first image, then the rest in the second */
        if (part) pbuf.n = 0;
        for (; j < NSKEYS && pbuf.n < PRESET_MAX; j++) {
            const char *kn = skeys[j].key;                 /* build 124: a pedal's keys only when set (pd1.., pn1..: */
            if (kn[0] == 'p' && kn[1] >= 'a' && kn[1] <= 'z' && kn[2] >= '1' && kn[2] <= '8' && !kn[3]
                && *skeys[j].v == set_default[j]) continue;   /* the start-up defaults stand for the rest) */
            struct preset_entry *x = &pbuf.e[pbuf.n++];
            int c = 0;
            for (; c < PRESET_KEY - 1 && skeys[j].key[c]; c++) x->key[c] = skeys[j].key[c];
            for (; c < PRESET_KEY; c++) x->key[c] = 0;
            x->v = *skeys[j].v;
        }
        if (!part) e = settings_write(&pbuf);
        else if (pbuf.n || set_two) { e = settings2_write(&pbuf); if (!e) set_two = pbuf.n != 0; }   /* (none: erased) */
    }
    if (!e) { for (unsigned k = 0; k < NSKEYS; k++) set_saved[k] = *skeys[k].v; ccg_dirty = 0; settings_gen++; }
    return e;
}

static int rem_turn, rem_press, rem_back, rem_sys, rem_save, rem_fs, rem_hold, rem_geq;
static uint32_t tun_cyc_max;                               /* the slowest tuner analysis (cycles; status "tun_us") */
static volatile uint32_t main_beat;
static int fb_ok;                                          /* screen drawn through the SDRAM framebuffer */
static uint32_t dsp_period = 1;                            /* CPU cycles per audio block */
static int fx_sandbox = -1;                                /* v75: 0 once the effect modules' sandbox is set up */
static uint32_t fx_fails_seen;

/* ---- display speed (v35, analysis/ui-speed.md) ---- */
static int fb_mem_now = -1, dly_mem_now = -1, mem_err, dcache_now = -1, usb_mem = -2, tun_mem = -2, loop_mem_st = -2;
static void perf_apply(void)                               /* the settings above, when they change */
{
    /* the USB controller's DMA buffers (.usbram, the first 8 KB of OCRAM since v41's MIDI: app.ld) stay uncached, so
     * the D-cache can be on without cache maintenance in TinyUSB; no D-cache unless that worked. (The region's tail
     * past .usbram holds the first .ocram data, uncached too: correct, just not cached.) */
    if (usb_mem == -2) usb_mem = mpu_region(10, 0x20200000u, 13, MEM_UNCACHED);
    if (tun_mem == -2) tun_mem = sdram_mem(11, 0x80200000u, MEM_WB);   /* .tuner (app.ld): the tuner's rings, cached */
    if (loop_mem_st == -2)                                 /* .looper (v45): 0x80400000..0x82000000, cached (v75: it
                                                              starts at 0x80700000; 0x80300000..0x80700000 is the effect
                                                              modules' RAM, MPU region 15, which wins: fxmods.h) */
        loop_mem_st = mpu_region(12, 0x80400000u, 22, MEM_WB) | mpu_region(13, 0x80800000u, 23, MEM_WB)
                    | mpu_region(14, 0x81000000u, 24, MEM_WB);
    int dc = s_dcache > 0.5f && usb_mem == 0;
    if (dc != dcache_now) { dcache_set(dc); dcache_now = dc; }
    int f = sidx(&s_fb_mem), d = sidx(&s_dly_mem);
    if (fb_ok && f != fb_mem_now) { mem_err |= sdram_mem(8, 0x80000000u, f) != 0; fb_mem_now = f; }   /* framebuffer */
    if (d != dly_mem_now) { mem_err |= sdram_mem(9, 0x80100000u, d) != 0; dly_mem_now = d; }        /* .sdram */
    lcd_set_dma(s_lcd_dma > 0.5f);
    lcd_set_diff(s_lcd_diff > 0.5f);
    lcd_set_whole(s_lcd_whole > 0.5f);
}
static char *fmt_ms(char *o, uint32_t cyc) { return fmt_fix(o, (int32_t)(cyc / (CYCLES_PER_MS / 10u)), 1); }
static char *perf_state(char *o)
{
    o = put(o, "fb_mem="); o = fmt_u(o, (uint32_t)(fb_mem_now < 0 ? 0 : fb_mem_now));
    o = put(o, " dly_mem="); o = fmt_u(o, (uint32_t)(dly_mem_now < 0 ? 0 : dly_mem_now));
    o = put(o, mem_err ? " mem=ERR" : "");
    o = put(o, " lcd_dma="); o = put(o, s_lcd_dma > 0.5f ? "on" : "off");
    o = put(o, lcd_st.dma > 0 ? "(works)" : lcd_st.dma < 0 ? "(FAILED)" : "(absent)");
    o = put(o, " lcd_diff="); o = put(o, s_lcd_diff > 0.5f ? "on" : "off");
    o = put(o, " lcd_whole="); o = put(o, s_lcd_whole > 0.5f ? "on" : "off");
    o = put(o, " dcache="); o = put(o, dcache_enabled() ? "on" : "off");
    o = put(o, usb_mem ? "(no usb region)" : "");
    return o;
}
/* perf bench [n]: n steps of the edit knob on the screen shown (alternately cw / ccw, so it ends where it started),
 * each drawn and then sent; the times are wall clock, with the audio running as it is */
UI_COLD static char *perf_bench(char *o, int n)              /* (#98: in flash, as when it was inlined into command) */
{
    if (n < 2) n = 2;
    if (n > 200) n = 200;
    n += n & 1;
    uint32_t sd = 0, sf = 0, md = 0, mf = 0;
    struct audio_stats a;
    audio_take(&a);
    for (int i = 0; i < n; i++) {
        uint32_t t0 = DWT_CYCCNT;
        ui_input(i & 1 ? -1 : 1, 0, 0);
        uint32_t t1 = DWT_CYCCNT;
        for (uint32_t g = 0; !lcd_idle() && g < 50000000u; g++) { lcd_flush(); main_beat++; }
        uint32_t t2 = DWT_CYCCNT, d = t1 - t0, f = t2 - t1;
        sd += d; sf += f;
        if (d > md) md = d;
        if (f > mf) mf = f;
        main_beat++;
        usb_task();
    }
    audio_take(&a);
    o = put(o, "ok bench n="); o = fmt_u(o, (uint32_t)n);
    o = put(o, " draw_ms avg "); o = fmt_ms(o, sd / (uint32_t)n); o = put(o, " max "); o = fmt_ms(o, md);
    o = put(o, " send_ms avg "); o = fmt_ms(o, sf / (uint32_t)n); o = put(o, " max "); o = fmt_ms(o, mf);
    o = put(o, " total_ms avg "); o = fmt_ms(o, (sd + sf) / (uint32_t)n);
    o = put(o, " dsp_max="); o = fmt_fix(o, (int32_t)((uint64_t)a.dsp_cycles_max * 1000u / dsp_period), 1);
    o = put(o, " ovl="); o = fmt_u(o, a.overloads);
    *o++ = ' ';
    return perf_state(o);
}

/* ---- control (v40) ----------------------------------------------------------------------------------------------
 * Every change to the sound or the pedal's state made from outside the UI goes through ctl_*: the footswitches, USB
 * commands, MIDI (and later Bluetooth), each saying where it comes from. The UI edits its parameters in place.
 * ctl_feed(), once per main-loop pass, notices every change since the last pass, from any source, and passes it on
 * (USB events; MIDI out): a change isn't sent back to where it came from. */
enum { SRC_PEDAL, SRC_USB, SRC_MIDI };
static SDRAM_KEYS uint8_t ctl_src_k[NKEYS];                           /* where a pending change of keys[k] came from (0: the pedal) */
static int ctl_src_preset, ctl_src_tuner;
static int ctl_events;                                     /* USB "events on": changes as "ev ..." lines at once */
static __attribute__((noipa)) void tap_tempo(uint32_t now);
static void tempo_set(uint32_t beat, int show);
static void drums_set(int on, int show);
static __attribute__((noipa)) void tuner_set(int on);
static int tun_on;

static int ctl_key_of(volatile float *v)                   /* keys[] index of a parameter, -1: not a preset key */
{
    for (unsigned k = 0; k < NKEYS; k++) if (keys[k].v == v) return (int)k;
    return -1;
}
static void ctl_set(int k, float v, int src)               /* preset key k, clamped (NaN: its low end) */
{
    if (k < 0 || k >= (int)NKEYS) return;
    v = key_clamp((unsigned)k, v);
    if (*keys[k].v != v) { *keys[k].v = v; ctl_src_k[k] = (uint8_t)src; }
}
/* load preset i (0-based) and show it like a footswitch does; returns i, or -1 (empty, no flash, not read) */
static int ctl_preset(int i, int src)
{
    if (i < 0 || i >= PRESET_COUNT || !preset_used[i] || p_load(i)) return -1;
    ctl_src_preset = src;
    char num[6];
    put(fmt_u(num, (uint32_t)i + 1), " ");
    ui_note(num, preset_names[i], 0);
    return i;
}
static int ctl_preset_step(int dir, int src)               /* the next saved preset (Settings: wrap or stop) */
{
    int i = preset_step(dir);
    if (i >= 0) ctl_src_preset = src;
    return i;
}
static void ctl_inst(int b, int on, int src)               /* block instance b (a copy too: build 115) on (1), off
                                                              (0) or toggled (-1); the message names it as Home does */
{
    if (b < 0 || b >= NINST) return;
    volatile float *p = inst_on(b);
    float v = on < 0 ? (*p > 0.5f ? 0.0f : 1.0f) : on ? 1.0f : 0.0f;
    if (*p == v) return;
    *p = v;
    int k = ctl_key_of(p);
    if (k >= 0) ctl_src_k[k] = (uint8_t)src;
    ui_message(ublk[b].name, v > 0.5f ? " on" : " off");
}
static void ctl_block(int b, int on, int src)              /* block b on (1), off (0) or toggled (-1) */
{
    if (b < 0 || b >= (int)NBLOCKS || !blocks[b].on) return;
    ctl_inst(b, on, src);
}
static void ctl_tap(uint32_t ms, int src)                  /* a tap (tap tempo: the delay follows) */
{
    tap_tempo(ms);
    if (src != SRC_MIDI) midi_send(MO_TAP, 0xB0, MIDI_CC_TAP, 127);   /* (build 104: Outgoing > Tap Tempo) */
    int k = ctl_key_of(&delay_time);
    if (k >= 0) ctl_src_k[k] = (uint8_t)src;
}
static int ctl_src_scene;
/* scene c (0..3); dir: c is relative (-1 / +1, wrapping). Returns the scene, or -1. While a preset is still settling
 * it waits for it (a program change then a scene, at once, as MIDI controllers send them). */
__attribute__((noipa)) static int ctl_scene_go(int c, int dir, int src)   /* noipa: tests call it */
{
    if (dir) c = (scene_cur + dir + SCENES) % SCENES;
    if (c < 0 || c >= SCENES) return -1;
    if (preset_settle) { scene_pend = c; scene_pend_src = src; return c; }
    if (c != scene_cur) {
        scene_capture();
        for (unsigned k = 0; k < NKEYS; k++)
            if (key_scened(k) && *keys[k].v != sc_live[c][k]) *keys[k].v = sc_live[c][k];
        x_sync();                                          /* v58: (a copy's type from the scene: its values too) */
        dly_hold = s_dly_keep > 0.5f;                      /* build 86 */
        scene_cur = c;
        ctl_src_scene = src;
    }
    char m[12];
    fmt_u(put(m, "Scene "), (uint32_t)c + 1)[0] = 0;
    ui_note(m, "", 1);
    return c;
}
static int ctl_scene(int c, int src) { return ctl_scene_go(c, 0, src); }
static void ctl_tuner(int on, int src)                     /* 1 / 0, -1 toggles */
{
    int want = on < 0 ? !tun_on : on != 0;
    if (want == tun_on) return;
    ctl_src_tuner = src;
    tuner_set(want);
}

static uint32_t midi_rx, midi_tx;
/* build 104 (Settings > MIDI): the messages that go out (midi_mo: bit MO_*, Outgoing), the ports (midi_pm: bit 0 USB, 1
 * Bluetooth, 2 thru), from their switches (midi_masks); the MIDI monitor: the last MON_N messages in and out */
static int midi_mo = 79, midi_pm = 3, midi_src;            /* (midi_src: the port midi_in's packet came from, 0 / 1) */
#define MON_N 32
static struct { uint8_t f, st, d1, d2; } mon[MON_N] SDRAM_CC;   /* f: 1 out, 2 Bluetooth */
static uint32_t mon_w;
static int mon_paused;
static void mon_add(int f, const uint8_t *p)
{
    if (mon_paused || p[1] == 0xF8 || p[1] == 0xFE) return;   /* (not clock ticks nor active sensing: they'd fill it) */
    uint32_t i = mon_w++ % MON_N;
    mon[i].f = (uint8_t)f; mon[i].st = p[1]; mon[i].d1 = p[2]; mon[i].d2 = p[3];
}
static int midi_len(uint8_t st) { return st >= 0xF8 ? 1 : (st & 0xE0) == 0xC0 || st == 0xF1 || st == 0xF3 ? 2 : 3; }
static void midi_put(const uint8_t p[4], int ports)        /* a USB-MIDI packet out of these ports (bit 0 USB, 1 Bluetooth) */
{
    ports &= midi_pm;
    if ((ports & 1) && usb_midi_write(p)) midi_tx++;
    if (ports & 2) ble_send(p + 1, midi_len(p[1]));       /* v47: Bluetooth too, while a device is connected */
    if (ports & 3) mon_add(1, p);
}
/* a channel message of kind k (MO_*: off in Outgoing, not sent) on channel ch (0: Send On; its 0, the receive channel;
 * all: 1) */
static void midi_send_ch(int k, int ch, uint8_t st, uint8_t d1, uint8_t d2)
{
    if (!(midi_mo >> k & 1)) return;
    int c = ch ? ch : sidx(&s_midi_tx) ? sidx(&s_midi_tx) : sidx(&s_midi_ch);
    st = (uint8_t)(st | (c > 0 ? c - 1 : 0));
    uint8_t p[4] = {(uint8_t)(st >> 4), st, (uint8_t)(d1 & 127), (uint8_t)((st & 0xF0) == 0xC0 ? 0 : d2 & 127)};
    midi_put(p, 3);
}
/* USB / Bluetooth replies (command): a long one goes out in pieces, one line still (v71b): out_room flushes buf (the
 * reply so far) when o nears its end, and returns where to go on */
#define CMD_BUF 3072
static char *out_room(char *buf, char *o) { if (o > buf + CMD_BUF - 160) { out_write(buf); return buf; } return o; }
#include "ccmap.h"                                         /* v55: assignable MIDI CCs */
#include "fsmap.h"                                         /* build 117 (#57): Stomp mode's Per Preset footswitch */

static SDRAM_KEYS float ctl_last[NKEYS];
static int ctl_last_preset = -2, ctl_last_tuner = -1, ctl_last_scene, ctl_started;
static void ctl_event(const char *k, float v, int src)
{
    if (!ctl_events || src == SRC_USB) return;
    char b[48], *o = put(b, "ev ");
    o = put(o, k); *o++ = '=';
    o = fmt_val(o, v);
    put(o, src == SRC_MIDI ? " midi\r\n" : "\r\n");
    usb_write(b);
    ble_text(b);                                           /* v48: the Manager over Bluetooth too, when there */
}
__attribute__((noipa)) static void ctl_feed(void)          /* every main-loop pass (noipa: tests call it) */
{
    if (!ctl_started) {                                    /* (the state at start isn't a change) */
        for (unsigned k = 0; k < NKEYS; k++) { ctl_last[k] = *keys[k].v; ctl_src_k[k] = SRC_PEDAL; }
        ctl_last_preset = preset_cur; ctl_last_tuner = tun_on; ctl_last_scene = scene_cur; ctl_started = 1;
        return;
    }
    /* (a source is only good for this pass: one left over from a change that didn't happen, e.g. the preset that
     * was already loaded, must not hide the next change made on the pedal) */
    int preset = preset_cur != ctl_last_preset;
    if (preset) {                                          /* one event for the lot, not one per key */
        ctl_last_preset = preset_cur;
        ctl_event("preset", (float)(preset_cur + 1), ctl_src_preset);
        if (s_jump_scn > 0.5f && sidx(&s_fs_mode) == 0 && preset_cur >= 0 && fs_mode_ok(1)) {   /* v43 */
            s_fs_mode = 1;
        }
        if (ctl_src_preset != SRC_MIDI && preset_cur >= 0 && preset_cur + sidx(&s_pc_off) < 128)
            midi_send(MO_PC, 0xC0, (uint8_t)(preset_cur + sidx(&s_pc_off)), 0);
    }
    ctl_src_preset = SRC_PEDAL;
    int scene = scene_cur != ctl_last_scene;               /* a scene too: one event, not one per key */
    if (scene) {
        ctl_last_scene = scene_cur;
        if (!preset) {
            ctl_event("scene", (float)(scene_cur + 1), ctl_src_scene);
            if (ctl_src_scene != SRC_MIDI) midi_send(MO_SCENE, 0xB0, MIDI_CC_SCENE, (uint8_t)scene_cur);
        }
    }
    ctl_src_scene = SRC_PEDAL;
    preset |= scene;
    for (unsigned k = 0; k < NKEYS; k++) {
        float v = *keys[k].v;
        if (v != ctl_last[k]) {
            ctl_last[k] = v;
            if (!preset) {
                if (fsm_step == 1 && !fsm_skip) fsm_changed(k);   /* build 118: a block switched while mapping */
                ctl_event(keys[k].key, v, ctl_src_k[k]);
                if (ctl_src_k[k] != SRC_MIDI) cc_send_key((int)k, v);   /* v55: its CCs */
                if (ctl_src_k[k] != SRC_MIDI)
                    for (unsigned b = 0; b < NBLOCKS; b++)
                        if (keys[k].v == blocks[b].on) midi_send(MO_BLOCK, 0xB0, (uint8_t)(MIDI_CC_BLOCK + b), v > 0.5f ? 127 : 0);
            }
        }
        ctl_src_k[k] = SRC_PEDAL;
    }
    fsm_skip = 0;
    if (tun_on != ctl_last_tuner) {
        ctl_last_tuner = tun_on;
        ctl_event("tuner", (float)tun_on, ctl_src_tuner);
        if (ctl_src_tuner != SRC_MIDI) midi_send(MO_TUNER, 0xB0, MIDI_CC_TUNER, tun_on ? 127 : 0);
    }
    ctl_src_tuner = SRC_PEDAL;
}

/* ---- MIDI in (v41) ---------------------------------------------------------------------------------------------
 * Program change N: preset N + 1 (an empty one: nothing). CC 80..87: the blocks (value >= 64 on, < 64 off). CC 64
 * (>= 64): tap. CC 68: tuner on / off. CC 69 (v42): scene value + 1 (0..3). CC 71 / 72 (>= 64): previous / next preset.
 * CC 70 (>= 64, #79): HOME. On the chosen channel (Settings > MIDI; all by default). MIDI clock (Settings: off by default) sets the tempo like tap does: the beat from the last
 * 4 beats' ticks (24 a beat), applied when it moves by 2 % or, once 4 beats are in, by 2 ms (the ticks are read in
 * the main loop: a few ms of jitter each, averaged out). Start / stop / a gap of 250 ms start the count over. */
static uint32_t mclk_t[5], mclk_last;
static int mclk_n, mclk_tick;
static void midi_clock_tick(uint32_t us)
{
    if (mclk_n && us - mclk_last > 250000u) mclk_n = 0;
    mclk_last = us;
    if (!mclk_n) { mclk_t[0] = us; mclk_n = 1; mclk_tick = 0; return; }
    if (++mclk_tick < 24) return;
    mclk_tick = 0;
    if (mclk_n == 5) { for (int i = 0; i < 4; i++) mclk_t[i] = mclk_t[i + 1]; mclk_n = 4; }
    mclk_t[mclk_n++] = us;
    int beats = mclk_n - 1;
    uint32_t beat = ((mclk_t[mclk_n - 1] - mclk_t[0]) / (uint32_t)beats + 500u) / 1000u;
    if (beat < 100u || beat > 2000u) return;
    uint32_t d = beat > tap_beat ? beat - tap_beat : tap_beat - beat;
    if (tap_beat && d * 50u < tap_beat && !(beats == 4 && d >= 2u)) return;
    tempo_set(beat, 0);
    int k = ctl_key_of(&delay_time);
    if (k >= 0) ctl_src_k[k] = SRC_MIDI;
}
static int pd_midi(uint8_t st, uint8_t d1, uint8_t d2);   /* build 124 (pedals.h): MIDI pedals / buttons, learning */
__attribute__((noipa)) static void midi_in(const uint8_t *p, uint32_t us)   /* one USB-MIDI packet (noipa: tests) */
{
    uint8_t st = p[1], d1 = p[2] & 127, d2 = p[3] & 127;
    if (!(midi_pm >> midi_src & 1)) return;                /* (build 104: the port is off) */
    midi_rx++;
    mon_add(midi_src ? 2 : 0, p);
    if ((midi_pm & 4) && st >= 0x80 && st != 0xF0 && st != 0xF7) {   /* MIDI Thru: on to the other port */
        if (midi_src) { if ((midi_pm & 1) && usb_midi_write(p)) midi_tx++; }
        else if (midi_pm & 2) ble_send(p + 1, midi_len(st));
    }
    if (st == 0xF8) { if (s_midi_clock > 0.5f) midi_clock_tick(us); return; }
    if (st == 0xFA || st == 0xFC) { mclk_n = 0; return; }
    int ch = sidx(&s_midi_ch), mine = !ch || (st & 15) == ch - 1;
    if (st < 0x80 || st >= 0xF0) return;
    if (pd_midi(st, d1, d2)) return;                       /* build 124: a MIDI pedal's, a button's, or learning one */
    if ((st & 0xF0) == 0xB0 && mine && cc_learn_on) { cc_learn(d1); return; }   /* v55: MIDI learn: to the selected control */
    if ((st & 0xF0) == 0xB0 && cc_applyf(d1, (float)d2 * (1.0f / 127.0f), (st & 15) + 1)) return;   /* v55: an assigned CC
                                                              (its fixed job skipped); build 104: a map's own channel */
    if (!mine) return;
    if ((st & 0xF0) == 0xC0) { if (d1 >= sidx(&s_pc_off)) ctl_preset(d1 - sidx(&s_pc_off), SRC_MIDI); return; }
    if ((st & 0xF0) != 0xB0) return;
    if (d1 >= MIDI_CC_BLOCK && d1 < MIDI_CC_BLOCK + NBLOCKS) ctl_block(d1 - MIDI_CC_BLOCK, d2 >= 64, SRC_MIDI);
    else if (d1 == MIDI_CC_TAP) { if (d2 >= 64) ctl_tap(main_ms, SRC_MIDI); }
    else if (d1 >= MIDI_CC_LOOP && d1 < MIDI_CC_LOOP + 4) { if (d2 >= 64) loop_do(LOOP_A + (d1 - MIDI_CC_LOOP)); }
    else if (d1 == MIDI_CC_TUNER) ctl_tuner(d2 >= 64, SRC_MIDI);
    else if (d1 == MIDI_CC_SCENE) { if (d2 < SCENES) ctl_scene(d2, SRC_MIDI); }
    else if ((d1 == MIDI_CC_PREV || d1 == MIDI_CC_NEXT) && d2 >= 64) ctl_preset_step(d1 == MIDI_CC_NEXT ? 1 : -1, SRC_MIDI);
    else if (d1 == MIDI_CC_HOME && d2 >= 64) ui_home_button();
}
static uint32_t clock_us(void)                             /* microseconds, from the cycle counter (wraps: 71 min) */
{
    static uint32_t us, cyc;
    uint32_t d = (DWT_CYCCNT - cyc) / (CYCLES_PER_MS / 1000u);
    cyc += d * (CYCLES_PER_MS / 1000u);
    us += d;
    return us;
}

static void scene_dial(int c) { ctl_scene(c, SRC_PEDAL); }   /* Home: the knob on the scene boxes (v43) */
__attribute__((noipa)) static void preset_settled(void)  /* a loaded preset's model / IR picked (noipa: tests) */
{
    for (unsigned k = 0; k < NKEYS; k++) {                 /* (the model / IR may have moved: all scenes share them) */
        float v = *keys[k].v;
        if (!key_scened(k)) for (int c = 0; c < SCENES; c++) sc_saved[c][k] = sc_live[c][k] = v;
        else sc_saved[scene_cur][k] = sc_live[scene_cur][k] = v;
    }
    preset_settle = 0;
    if (scene_pend >= 0) { int c = scene_pend; scene_pend = -1; ctl_scene(c, scene_pend_src); }   /* (MIDI: PC, CC 69) */
}

/* ---- build 92 (#19): level meters -------------------------------------------------------------------------------
 * Every ~66 ms (15 Hz) while Settings > Display > Level meters is on: the interrupt's peaks since the last read (mtr_pk)
 * -> a value per meter in dBFS: up at once, down 20 dB/s, with a peak-hold that stays 1 s; -99 is silence. The screen
 * draws them (ui_set_meters: Home's tiles and the preset's, a block's page, the Mixer) and the status line reports
 * them (lv=, lvb=). Off: the interrupt measures nothing, the screen is as before. */
#define MTR_SILENT -99.0f
#define SDRAM_MTR __attribute__((section(".tuner.mtr"), aligned(4)))   /* (DTCM is full; not zeroed: meters_poll) */
static struct { float db[MTR_PK], hold[MTR_PK]; uint32_t hold_ms[MTR_PK], at; struct ui_meters ui; } mtr SDRAM_MTR;
static uint8_t mtr_ready;
static int16_t mtr_t10(float db) { return (int16_t)(db * 10.0f + (db < 0 ? -0.5f : 0.5f)); }
__attribute__((noipa)) static void meters_poll(uint32_t ms) /* every main-loop pass (tests call it) */
{
    int on = s_meters > 0.5f;
    if (!mtr_ready || on != mtr_on) {                      /* (first, or switched on / off: from silence) */
        mtr_on = 0;                                        /* (the interrupt leaves mtr_pk alone from its next block) */
        for (int k = 0; k < MTR_PK; k++) { mtr_pk[k] = 0.0f; mtr.db[k] = mtr.hold[k] = MTR_SILENT; mtr.hold_ms[k] = ms; }
        for (int i = 0; i < UI_MTR_N; i++) mtr.ui.lv[i] = mtr.ui.hold[i] = mtr_t10(MTR_SILENT);
        mtr.ui.rows = p_mixer; mtr.ui.row_mtr = mixer_mtr;
        mtr.at = ms;
        mtr_ready = 1;
        mtr_on = on;
    }
    if (!on) { ui_set_meters(0); return; }
    ui_set_meters(&mtr.ui);
    uint32_t dt = ms - mtr.at;
    if (dt < 66u) return;
    mtr.at = ms;
    float pk[MTR_PK], fall = 0.02f * (float)(dt > 1000u ? 1000u : dt);   /* (20 dB/s) */
    irq_off();
    for (int k = 0; k < MTR_PK; k++) { pk[k] = mtr_pk[k]; mtr_pk[k] = 0.0f; }
    irq_on();
    for (int k = 0; k < MTR_PK; k++) {
        float p = pk[k], d = p > 3.2e-5f && p < 1e6f ? 6.0206f * osm_log2(p) : MTR_SILENT;   /* (below -90 dB: silence; NaN) */
        float v = mtr.db[k] - fall;
        v = d > v ? d : v;
        mtr.db[k] = v < -90.0f ? MTR_SILENT : v;
        if (d >= mtr.hold[k]) { mtr.hold[k] = d; mtr.hold_ms[k] = ms; }
        else if (ms - mtr.hold_ms[k] >= 1000u) mtr.hold[k] = mtr.db[k];
    }
    static const uint8_t fixed[UI_MTR_B0] = {MTR_IN, DSP_MTR_CHAIN, MTR_PLAY, MTR_LOOP, MTR_DRUMS};
    for (int i = 0; i < UI_MTR_N; i++) {
        int k = i < UI_MTR_B0 ? fixed[i] : i - UI_MTR_B0;   /* (UI_MTR_B(b) .. + 1 = DSP_MTR_IN(b), DSP_MTR_OUT(b)) */
        mtr.ui.lv[i] = mtr_t10(mtr.db[k]);
        mtr.ui.hold[i] = mtr_t10(mtr.hold[k]);
    }
}
_Static_assert(UI_MAXB == DSP_INST && UI_MTR_B(0) + DSP_MTR_OUT(DSP_INST - 1) < UI_MTR_N, "a meter per instance's input and output");
static char *mtr_db(char *o, float db) { return fmt_fix(o, (int32_t)(db + (db < 0 ? -0.5f : 0.5f)), 0); }
/* the status line's " lv=in,out,play,loop,drums lvb=<inst>:<in>:<out>,..." (the chain in order; dBFS, -99: silence),
 * while the meters are on (nothing otherwise) */
__attribute__((noipa)) static char *meters_status(char *o)
{
    if (!mtr_on) { *o = 0; return o; }
    static const uint8_t lvk[5] = {MTR_IN, DSP_MTR_CHAIN, MTR_PLAY, MTR_LOOP, MTR_DRUMS};
    o = put(o, " lv=");
    for (int i = 0; i < 5; i++) { if (i) *o++ = ','; o = mtr_db(o, mtr.db[lvk[i]]); }
    o = put(o, " lvb=");
    for (int k = 0, cn = chain_len; k < cn; k++) {
        int b = chain_list[k];
        if (k) *o++ = ',';
        o = put(o, chain_name[b]); *o++ = ':';
        o = mtr_db(o, mtr.db[DSP_MTR_IN(b)]); *o++ = ':'; o = mtr_db(o, mtr.db[DSP_MTR_OUT(b)]);
    }
    *o = 0;
    return o;
}

static char *report_usb(char *buf, char *o);              /* build 104: settings.h */
static char *restest_usb(char *o, const char *a);         /* build 105: settings.h */
#include "commands.h"                                      /* the USB / Bluetooth commands */


/* v67: write a received datawrite block (see the command). Returns 0 or an error reply. */
__attribute__((noinline)) static const char *accept_datawrite(void)
{
    uint32_t a = up.dw - 1;
    if (crc32_image(rx_buf, up.len, CRC_NO_SKIP) != up.crc) return "err datawrite crc";
    audio_dsp_pause(0);
    if (a <= 0xF59000u && a + up.len > 0xF59000u) data_restored = 1;   /* the settings sector (presets.h): restart first */
    for (uint32_t s = 0; s < up.len; s += 4096u) {
        if (flash_same(a + s, rx_buf + s, 4096u)) continue;
        if (flash_erase_4k(a + s) || flash_program(a + s, rx_buf + s, 4096u)) return "err datawrite flash";
        if (!flash_same(a + s, rx_buf + s, 4096u)) return "err datawrite verify";
    }
    pk_nam.slot_gen++;                                    /* v73: (Light data, tools/oslink.py light: reload the model) */
    return 0;
}

/* build 140: loopwrite's bytes into the loop being loaded (loopload) */
__attribute__((noinline)) static const char *accept_loopwrite(void)
{
    if (crc32_image(rx_buf, up.len, CRC_NO_SKIP) != up.crc) return "err loopwrite crc";
    if (LP.state != LOOP_EMPTY || !loop_load_len) return "err loopwrite: no loopload";
    uint8_t *d = (uint8_t *)LP.mem + 2u * (up.lw - 1u);
    for (uint32_t i = 0; i < up.len; i++) d[i] = rx_buf[i];
    return "ok loopwrite";
}

/* v77: install a received module (fxput); the reply into b, returns its end */
__attribute__((noinline)) static char *accept_fxput(char *b)
{
    if (crc32_image(rx_buf, up.len, CRC_NO_SKIP) != up.crc) return put(b, "err fxput crc");
    const struct fxreg *g = 0;
    const char *e = fxstore_put(rx_buf, up.len, &g);
    if (e || !g) { char *o = put(b, "err fxput "); return put(o, e ? e : "flash"); }
    fxmods_reload();                                       /* (one that plays it: the new one) */
    ui_message("Effect installed", g->name);
    char *o = put(b, "ok fxput num="); o = fmt_u(o, g->num);
    o = put(o, " val="); o = fmt_u(o, (uint32_t)g->val);
    o = put(o, " id="); return put_pct(o, g->id);
}

/* Check a received slot image; on success copy it to its picker's USB entry. Returns 0 or an error reply. */
__attribute__((noinline)) static const char *accept_upload(void)
{
    const uint8_t *h = rx_buf;
    if (crc32_image(rx_buf, up.len, CRC_NO_SKIP) != up.crc) return "err upload crc";
    if (h[0] != 'O' || h[1] != 'S' || h[2] != 'S' || h[3] != 'B' || rd32le(h + 4) != 1) return "err upload header";
    uint32_t kind = rd32le(h + 8);
    struct picker *pk = kind == SLOT_KIND_NAM ? &pk_nam : kind == SLOT_KIND_IR ? &pk_ir : 0;
    if (!pk) return "err upload kind";
    uint32_t plen = rd32le(h + 12);
    if (plen + SLOT_HDR != up.len || up.len > pk->usb_cap) return "err upload length";
    if (crc32_image(rx_buf + SLOT_HDR, plen, CRC_NO_SKIP) != rd32le(h + 16)) return "err upload payload crc";
    if (kind == SLOT_KIND_NAM ? nam_validate(rx_buf + SLOT_HDR, plen) : ir_validate(rx_buf + SLOT_HDR, plen))
        return kind == SLOT_KIND_NAM ? "err upload model not loadable" : "err upload IR not loadable";
    uint32_t lb = rd32le(h + 20);
    __builtin_memcpy(&pk->usb_loud, &lb, 4);
    for (uint32_t i = 0; i < up.len; i++) pk->usb_image[i] = rx_buf[i];
    pk->usb_len = plen;
    pk->usb_gen++;
    char *o = put(pk->usb_label, "USB: ");
    for (int i = 0; i < 47 && h[24 + i]; i++) *o++ = (char)h[24 + i];
    *o = 0;
    last_upload = pk;
    if (!up.keep) *pk->sel = (float)M_USB;                /* select it; the main loop loads it (build 139: not for 'keep') */
    return 0;
}

/* Follow the list's parameter: skip empty entries in the turn direction, (re)load when the entry or
 * its content changed, unload when nothing is left. Loads pause the DSP (silence while switching). */
__attribute__((noipa)) static void pk_update(struct picker *pk)   /* (noipa: tests call it) */
{
    if (up.active) return;                                /* rx_buf is busy */
    int en = pk->eng;
    if (pk->main && !(chain_pos[pk->inst] >= -0.5f)) return;   /* build 139: the second Amp / Cab out of the chain:
                                                              it loads when it comes in */
    int want = (int)(*pk->sel + 0.5f);
    if (want < 0) want = 0;
    if (want >= M_COUNT) want = M_COUNT - 1;
    if (!pk_available(pk, want)) {
        int dir = want >= pk->loaded ? 1 : -1, w = pk_find(pk, want, dir);
        if (w < 0) w = pk_find(pk, want, -dir);           /* past the end: nearest the other way */
        want = w;                                         /* -1: nothing saved or uploaded */
        *pk->sel = (float)(want < 0 ? 0 : want);
    }
    int nam = pk->kind == SLOT_KIND_NAM;
    if (want < 0) {
        if (pk->loaded >= 0) {                            /* last one deleted: pass through */
            audio_dsp_pause(1);
            if (nam) nam_unload_at(en); else ir_unload_at(en);
            if (nam) { nz_flush(en); amp_crc[en] = 0; }   /* (#98: a turned Normalize saved; nothing to learn) */
            pk->loaded = -1; pk->err = 0; pk->name[0] = 0;
            if (!preset_hold) audio_dsp_pause(0);
        }
        return;
    }
    if (want == pk->loaded && !(want == M_USB && pk->usb_gen != pk->usb_gen_loaded) &&
        !(want < M_USB && pk->slot_gen != pk->slot_gen_loaded))
        return;
    audio_dsp_pause(1);
    const uint8_t *blob;
    int n;
    const char *name;
    float loud;
    if (want < M_USB) {
        n = slot_load(pk->kind, want, rx_buf, sizeof rx_buf);
        blob = rx_buf; name = pk->slot[want].name; loud = pk->slot[want].loudness;
        pk->slot_gen_loaded = pk->slot_gen;
    } else {
        n = (int)pk->usb_len;
        blob = pk->usb_image + SLOT_HDR; name = pk->usb_label + 5; loud = pk->usb_loud;
        pk->usb_gen_loaded = pk->usb_gen;
    }
    if (nam) light_unload_at(en);                         /* (v73: its memory is after the model's) */
    pk->err = n <= 0 ? -100 : nam ? nam_load_at(en, blob, (uint32_t)n) : ir_load_at(en, blob, (uint32_t)n);
    if (pk->err) { if (nam) nam_unload_at(en); else ir_unload_at(en); }
    if (nam) amp_level_loaded(en, pk->err ? 0u : want < M_USB ? pk->slot[want].payload_crc : rd32le(pk->usb_image + 16), loud);   /* (#98: its
                                                              checksum, the slot header's: a learned level) */
    if (nam && !pk->err && want < M_USB) light_try(en, want);   /* (rx_buf is free again: the model is in place) */
    if (nam) amp_sync();
    int k = 0;
    for (; k < 47 && name[k]; k++) pk->name[k] = name[k];
    pk->name[k] = 0;
    pk->loaded = want;
    if (!preset_hold) audio_dsp_pause(0);                 /* (v76: a preset load's rest goes on: the main loop ends it) */
}

#include "crash.h"                                         /* crash and hang records */

#include "info.h"                                          /* Settings > Info */

/* ---- the tuner, main loop side (v39). Both footswitches together open it: a footswitch press waits FS_CHORD_MS
 * (or until it is released) for the other before it does its own job. In the tuner the knob sets the reference,
 * its press mutes / unmutes, HOME or a footswitch leaves; the other buttons do nothing. */
#define FS_CHORD_MS 80u
static int fs_chord;                                       /* v43: both are down, not yet decided (tap or hold) */
static uint32_t fs_chord_at;
static int fs_pend = -1;                                   /* a press waiting for the other footswitch: its side */
static uint32_t fs_pend_at;
static int fs_swallow;                                     /* footswitch presses ignored until both are up */
static struct tuner_reading tun_rd;
/* (tun_on: with the control section; the tuner screen is up) */
__attribute__((noipa)) static void tuner_set(int on)     /* noipa: tests call it */
{
    if (on == tun_on) return;
    tun_on = on;
    if (on) {
        tuner_reset();                                     /* (the interrupt starts the filters again on its next feed) */
        tun_rd.valid = tun_rd.live = 0;
        tun_req = 1;
        ui_suspend(1);
        ui_tuner_open();
        return;
    }
    /* back to the chain: if it rested (the usual case: the fade takes 12 ms), clear its tails and history first,
     * so it starts from silence rather than from where it stopped (delay / reverb echoes of before the tuner) */
    if (tun_idle) dsp_reset();                             /* (tun_req is still 1: the interrupt doesn't touch it) */
    tun_req = 0;
    ui_suspend(0);
}
static void fs_fire(int side, uint32_t at)
{
    fs_at = at;
    fs_action(side);
    fs_at = 0;
}
/* v46: the EQ and Mod module buttons pressed together switch the footswitches to Looper mode (and back to the mode
 * they were in). As with the footswitches, either one waits FS_CHORD_MS for the other (or until it is let go) before it
 * does its own job. Settings > Footswitches > Looper: "Footswitch cycle" = as v45 (no wait). */
static int loop_ret;
__attribute__((noipa)) static void loop_mode_toggle(void)  /* (noipa: tests call it) */
{
    int m = sidx(&s_fs_mode);
    if (m != 3) { loop_ret = m; s_fs_mode = 3; }
    else s_fs_mode = (float)(loop_ret != 3 ? loop_ret : 0);
}
/* v51: the drums started / stopped (Delay + Reverb together, Settings > Drums, USB "drums") */
__attribute__((noipa)) static void drums_set(int on, int show)   /* (noipa: tests call it) */
{
    dr_on = on;
    prefs_apply();                                         /* (its pattern, tempo, level: now, before it starts) */
    drums_cmd(&DR, on);
    if (!show) return;
    if (!on) { ui_message("Drums off", ""); return; }
    char msg[48], *o = put(msg, "Drums: ");
    o = put(o, drums_name(DR.pat)); o = put(o, ", ");
    o = fmt_u(o, (uint32_t)(DR.bpm + 0.5f)); put(o, " BPM");
    ui_message(msg, "");
}
/* v52: the pages' On / Off follow Looper mode and the drums (USB, MIDI, Settings may switch them); switched on a page
 * (its card, its button pair), they switch them */
static float loop_on_seen, dr_run_seen;                    /* (as the floats start: nothing switched yet) */
static int on_loop_page;
__attribute__((noipa)) static void pages_sync(void)        /* (noipa: tests call it) */
{
    int here = ui_on_page(&looper_page);                   /* v52b: left the Looper page: the footswitches go back */
    if (on_loop_page && !here && s_loop_keep < 0.5f && sidx(&s_fs_mode) == 3) loop_mode_toggle();
    on_loop_page = here;
    int m3 = sidx(&s_fs_mode) == 3;
    if (s_loop_on != loop_on_seen && (s_loop_on > 0.5f) != m3) { loop_mode_toggle(); m3 = !m3; }
    s_loop_on = loop_on_seen = m3 ? 1.0f : 0.0f;
    if (s_dr_run != dr_run_seen && (s_dr_run > 0.5f) != dr_on) drums_set(s_dr_run > 0.5f, 0);
    s_dr_run = dr_run_seen = dr_on ? 1.0f : 0.0f;
}
static void chord_fire(int looper)                         /* a button pair: its page (v52), or just switch (v46 / v51) */
{
    if (looper ? s_loop_page > 0.5f : s_dr_page > 0.5f) {
        pages_sync();
        ui_page_chord(looper ? &looper_page : &drums_page, (looper ? s_loop_start : s_dr_start) > 0.5f);
        pages_sync();
    } else if (looper) loop_mode_toggle();
    else drums_set(!dr_on, 1);
}
#include "buttons.h"                                       /* v56: Settings > Buttons (was mod_input: v46 / v51 pairs) */
__attribute__((noipa)) static void menu_do(int a)         /* v62: the menu's row a (noipa: tests) */
{
    if (a == 0) ui_sys_button();
    else if (a == 1) ui_save_button();
    else if (a == 2) ui_page_button(&geq_block);
    else if (a == 3) tuner_set(1);
    else if (a == 4 || a == 5) chord_fire(a == 4);
    else if (a == 6) ui_page_button(&mixer_page);          /* build 92 (#19) */
}
__attribute__((noipa)) static int fs_menus(int side)       /* v62: Settings > Menu > Footswitches in menus (away from Home) */
{
    int m = sidx(&s_ko_fs);
    if (!tiny || !m || ui_at_home()) return 0;
    if (fsm_step && side == fsm_side) return 0;            /* (build 117: mapping a Per Preset footswitch: its taps) */
    if (!side) ui_input(0, 0, 1);
    else if (m == 1) ui_home_button();
    else ui_input(0, 1, 0);
    return 1;
}
static void fs_both_do(volatile float *what)              /* v43c: both tapped / held: the mode, the tuner, nothing */
{
    int a = sidx(what);
    if (a == 0) fs_mode_next();
    else if (a == 1) tuner_set(1);
}
/* The footswitches, every 10 ms: fl / fr presses since the last call (at at_l / at_r), held = which are down now
 * (bit 0 left, bit 1 right), and rem_fs (USB). */
__attribute__((noipa)) static void fs_input(int fl, int fr, uint32_t at_l, uint32_t at_r, uint32_t held, uint32_t ms)
{
    if (fs_chord) {                                        /* v43: both down: held long enough -> Hold both (at once,
                                                              while held); one let go before -> Tap both */
        if ((held & 3u) == 3u) {
            if (ms - fs_chord_at >= tun_hold_tab[sidx(&s_tun_hold) % 3]) { fs_chord = 0; fs_both_do(&s_both_hold); }
        } else {
            fs_chord = 0;
            fs_both_do(&s_both_tap);
        }
    }
    if (fs_lhold >= 0) {                                   /* v45: a looper footswitch held: undo / redo, clear */
        if (!(held >> fs_lhold & 1u)) fs_lhold = -1;
        else if (ms - fs_lhold_at >= tun_hold_tab[sidx(&s_tun_hold) % 3]) {
            int a = fs_job(fs_lhold), sd = fs_lhold;
            fs_lhold = -1;
            if (a == FS_PP) fsm_hold(sd);                  /* build 117: map it (or cancel mapping) */
            else loop_hold(a);
        }
    }
    if (fs_swallow) {                                      /* (the chord's presses, until both are up) */
        if (!held) fs_swallow = 0;
        fl = fr = 0;
    }
    int rem = rem_fs;
    rem_fs = 0;
    if (tun_on) {                                          /* any footswitch leaves the tuner */
        if (fl || fr || rem) { tuner_set(0); fs_swallow = held != 0; }
        return;
    }
    if (rem >= 2) { fs_pend = -1; fs_both_do(rem == 3 ? &s_both_hold : &s_both_tap); return; }   /* (USB "ui fshold" / "fsboth") */
    if (rem) { fs_at = ms; if (!ui_footswitch(rem)) fs_action(rem > 0); fs_at = 0; }
    for (int k = 0; k < fl + fr; k++) {                    /* the left presses first, then the right */
        int side = k >= fl;
        if (ui_footswitch(side ? 1 : -1)) continue;        /* Name page: the cursor, at once */
        if (fs_menus(side)) { fs_pend = -1; continue; }    /* v62: Back / Home / press, at once */
        if (fs_pend >= 0 && fs_pend != side) {             /* both: tap or hold (v43) */
            fs_pend = -1;
            fs_swallow = held != 0;
            if (sidx(&s_both_hold) == 2 || (held & 3u) != 3u) fs_both_do(&s_both_tap);   /* (no hold job: at once; or
                                                                                            both already let go) */
            else { fs_chord = 1; fs_chord_at = ms; }
            return;
        }
        if (fs_pend == side) fs_fire(side, fs_pend_at);    /* (pressed twice within the window) */
        fs_pend = side; fs_pend_at = side ? at_r : at_l;
    }
    if (fs_pend >= 0 && (ms - fs_pend_at >= FS_CHORD_MS || !(held >> fs_pend & 1u))) {
        int side = fs_pend;                                /* no chord: the footswitch's own job */
        fs_pend = -1;
        fs_fire(side, fs_pend_at);
    }
}
__attribute__((noipa)) static int fs_lit(int side, int blinking)   /* the footswitch's light (noipa: tests) */
{
    if (s_fs_lights < 0.5f) return 0;
    int a = fs_job(side);
    int t = fs_target(a);                                  /* the block's state (v59: unlit out of a free chain; */
    if (t >= 0) return inst_in(t) && *inst_on(t) > 0.5f;   /* build 115: a copy's too) */
    if (a == FS_PP) return fsm_lit(side);                  /* build 117: lit on the 2nd value */
    if (a == 2 + (int)NBLOCKS && tap_beat) return (main_ms - tap_last) % tap_beat < 90u;   /* tap: flashes the beat */
    if (a >= FS_SCENE_1 && a < FS_SCENE_1 + SCENES) return a - FS_SCENE_1 == scene_cur;    /* a scene: lit when in it */
    if (a == FS_LOOP_A) return LP.state == LOOP_REC || LP.state == LOOP_ARM ? (int)(main_ms / 125u & 1u) : LP.state == LOOP_DUB;   /* rec: flashing */
    if (a == FS_LOOP_B) return LP.state == LOOP_PLAY || LP.state == LOOP_DUB;                /* the loop plays */
    return !blinking;                                      /* on; off briefly on a press */
}
#include "lights.h"                                        /* v57: the footswitch lights' colours */
#include "expr.h"                                          /* v60: the full Dual Stomp's expression pedal */
#include "settings.h"                                      /* build 104: Settings' cards, MIDI's switches, Developer */
#include "pedals.h"                                        /* build 123 (#66): MIDI pedals and buttons, Add Control */

/* v61: the Tiny Stomp (model 3; docs/OTHER-PEDALS.md "Pin map, measured"). Two footswitches (left GPIO1_14, right
 * GPIO1_19), the edit knob (press GPIO1_20; turn A = GPIO1_21, B = GPIO1_17, as its stock app samples them), master
 * volume on ADC1 IN12, the battery on IN7 (v61b); no other buttons (their pins float: read as released), no lights (the Lite's light pins are
 * not outputs there: nothing drives them). Its own outputs GPIO1_10, GPIO1_15, GPIO1_16 and GPIO2_25 are high, as
 * the stock app leaves them (what each does is not known yet). Every pin's mux / pad as the stock app leaves it
 * (logs/regs-tinystomp-pins.txt): the knob's pull-ups included. */
__attribute__((noipa)) static void tiny_setup(void)   /* (noipa: tests) */
{
    tiny = hw_model == 3;
    if (!tiny) return;
    static const uint32_t pad[][3] = {                     /* SW_MUX_CTL, SW_PAD_CTL, pad value (mux: ALT5, GPIO) */
        {0x401F80E0u, 0x401F82D0u, 0x050A0u},              /* AD_B0_09 GPIO1_09 the Exp / Ctrl jack's plug switch (build 122) */
        {0x401F80ECu, 0x401F82DCu, 0x000B0u},              /* AD_B0_12 GPIO1_12 the jack's ring (ADC1 IN1), keeper off */
        {0x401F80F0u, 0x401F82E0u, 0x000B0u},              /* AD_B0_13 GPIO1_13 the jack's tip (ADC1 IN2), keeper off */
        {0x401F80E4u, 0x401F82D4u, 0x090B1u},              /* AD_B0_10 GPIO1_10 (out) */
        {0x401F80F4u, 0x401F82E4u, 0x018B0u},              /* AD_B0_14 GPIO1_14 left footswitch */
        {0x401F80F8u, 0x401F82E8u, 0x010B0u},              /* AD_B0_15 GPIO1_15 (out: Bluetooth power?) */
        {0x401F80FCu, 0x401F82ECu, 0x010B0u},              /* AD_B1_00 GPIO1_16 (out) */
        {0x401F8100u, 0x401F82F0u, 0x0F0B0u},              /* AD_B1_01 GPIO1_17 knob B, 22 k pull-up */
        {0x401F8104u, 0x401F82F4u, 0x000B0u},              /* AD_B1_02 GPIO1_18 the battery (ADC1 IN7), keeper off */
        {0x401F8108u, 0x401F82F8u, 0x018B0u},              /* AD_B1_03 GPIO1_19 right footswitch */
        {0x401F810Cu, 0x401F82FCu, 0x010B0u},              /* AD_B1_04 GPIO1_20 knob press */
        {0x401F8110u, 0x401F8300u, 0x0F0B0u},              /* AD_B1_05 GPIO1_21 knob A, 22 k pull-up */
        {0x401F8118u, 0x401F8308u, 0x000B0u},              /* AD_B1_07 GPIO1_23 master volume (ADC1 IN12), keeper off */
        {0x401F81A0u, 0x401F8390u, 0x010B0u},              /* B1_09 GPIO2_25 (out) */
    };
    for (unsigned i = 0; i < sizeof pad / sizeof pad[0]; i++) { REG32(pad[i][1]) = pad[i][2]; REG32(pad[i][0]) = 5u; }
    GPIO_DR_SET(GPIO1_BASE) = (1u << 10) | (1u << 15) | (1u << 16);   /* (level first, then output: no glitch) */
    GPIO_DR_SET(GPIO2_BASE) = 1u << 25;
    REG32(GPIO1_BASE + 4u) = (REG32(GPIO1_BASE + 4u) | (1u << 10) | (1u << 15) | (1u << 16))
                           & ~((1u << 9) | (1u << 12) | (1u << 13) | (1u << 14) | (1u << 17) | (1u << 19) | (1u << 20) | (1u << 21) | (1u << 23));
    REG32(GPIO2_BASE + 4u) |= 1u << 25;
    bt_pin[BT_FL].port = GPIO1_BASE;   bt_pin[BT_FL].bit = 14u;
    bt_pin[BT_FR].port = GPIO1_BASE;   bt_pin[BT_FR].bit = 19u;
    bt_pin[BT_EDIT].port = GPIO1_BASE; bt_pin[BT_EDIT].bit = 20u;
    bt_used = (1u << BT_FL) | (1u << BT_FR) | (1u << BT_EDIT);
    enc_a = 21u; enc_b = 17u;
    vol_ch = 12u;
    power_set_bat_ch(7u);                                  /* v61b */
    ble_set_power_pin(GPIO1_BASE, 15u);
}


__attribute__((noipa)) static void pp_delete(void)       /* v60e: the preset in use, deleted (Preset page) */
{
    int i = preset_cur;
    char m[24], *o;
    if (i < 0) { ui_message("No preset loaded", ""); return; }
    if (!flash_ok || preset_delete(i)) { ui_message("Could not delete the preset", ""); return; }
    presets_scan();
    preset_cur = -1;
    cc_preset_clear();                                     /* (its CC map went with it) */
    cc_preset_saved();
    fsm_clear(); fsm_saved();                              /* (build 117: its footswitch mappings) */
    const char *st = ui_state();
    if (st[0] == 'p' && st[1] == 'r' && st[2] == 'e' && st[3] == 's' && st[4] == 'e' && st[5] == 't' && st[6] == ':')
        ui_input(0, 0, 1);                                 /* (the Preset page: back to Home) */
    o = put(m, "Preset "); o = fmt_u(o, (uint32_t)i + 1); put(o, " deleted");
    ui_message(m, "");
}

/* ---- the main loop's steps ----------------------------------------------------------------------------------------- */
static struct {                                             /* the inputs' state, from pass to pass */
    uint32_t blink_l, blink_r;                              /* a footswitch's last press (its light blinks) */
    uint32_t edit_t0;                                       /* the edit knob went down then */
    uint32_t bt_ticks_seen;                                 /* the audio interrupt's button samples, as last seen */
    int edit_pending;                                       /* edit knob down on Home: press or hold? */
    uint32_t dbl_t0;                                        /* build 111: a press on Home waiting for a second */
    int dbl_pending;
    int vol_kv;                                             /* the volume knob's reading (0..255; status "knob=") */
} IN = {-1000u, -1000u, 0, 0, 0, 0, 0, -100};                     /* (lights on from the start) */
static void fx_fail_note(void)                              /* v75: an effect module failed: say which */
{
    if (fxmods_fails == fx_fails_seen) return;
    fx_fails_seen = fxmods_fails;
    struct fxmods_info fi;
    fxmods_slot(fxmods_fail_slot, &fi);
    static const char *const ITCM_RO bk[FXH_SLOTS] = {"OD/FX", "OD/FX", "OD/FX", "Mod", "Mod", "Mod", "Delay",
                                                      "Delay", "Delay", "Reverb", "Reverb"};
    char m[48], *q = put(m, fi.name[0] ? fi.name : fxmods_fail_slot >= 0 && fxmods_fail_slot < FXH_SLOTS ?
                                                  bk[fxmods_fail_slot] : "Effect");
    if (fi.why == FXH_WHY_MISSING) { put(q, ": effect not installed"); ui_message(m, "Install it, or pick another type"); }
    else {
        put(q, fi.state == FXH_FAILED && fi.why <= FXH_WHY_REFUSED ? " stopped" : " can't load");
        ui_message(m, fxmods_why(fi.why));
    }
}
static void link_poll(uint32_t ms)                          /* USB / Bluetooth: an upload's bytes, else a command line; MIDI in */
{
    if (up.active) {
        int n = up.ble ? ble_read_raw(rx_buf + up.got, (int)(up.len - up.got))
                       : usb_read_raw(rx_buf + up.got, (int)(up.len - up.got));
        if (n > 0) { up.got += (uint32_t)n; up.last_ms = ms; }
        else if (!up.last_ms) up.last_ms = ms;
        if (up.got == up.len) {
            char b[128], *o;
            if (up.fx) o = accept_fxput(b);
            else if (up.lw) o = put(b, accept_loopwrite());   /* build 140 */
            else {
                const char *err = up.dw ? accept_datawrite() : accept_upload();
                o = put(b, err ? err : up.dw ? "ok datawrite" : "ok upload ");
                if (!err && !up.dw) o = put(o, last_upload->usb_label + 5);
            }
            put(o, "\r\n");
            out_ble = up.ble; out_write(b); out_ble = 0;
            up.active = 0;
        } else if (ms - up.last_ms > 3000) {
            out_ble = up.ble; out_write("err upload timeout\r\n"); out_ble = 0;
            up.active = 0;
        }
    } else {
        char cmd[96];
        if (usb_read_line(cmd, sizeof cmd)) command(cmd);
        else if (ble_read_line(cmd, sizeof cmd)) { out_ble = 1; command(cmd); out_ble = 0; }   /* v48 */
    }
    {
        uint8_t pk[4];                                     /* MIDI in (v41): what has come, 32 packets a pass at most */
        midi_src = 0;
        for (int n = 0; n < 32 && usb_midi_read(pk); n++) midi_in(pk, clock_us());
        ble_power(s_ble > 0.5f, ms);                       /* v47: Bluetooth MIDI the same way */
        bt_audio = s_bt_audio > 0.5f && ble_state() >= BLE_READY;   /* v48c: not while it starts (its power-on thump) */
        midi_src = 1;
        for (int n = 0; n < 32 && ble_midi(pk, ms); n++) midi_in(pk, clock_us());
        midi_src = 0;
        midi_clock_out(clock_us());                        /* build 104: Send Clock */
    }
}
static void volume_poll(void)
{
    int k = adc_read(vol_ch) >> 4;
    if (k >= 0 && (k - IN.vol_kv > 2 || IN.vol_kv - k > 2 || k == 0 || k == 255)) {
        IN.vol_kv = k;
        int set = (IN.vol_kv + 1) * 100 / 255;
        level = volume_curve[set > 100 ? 100 : set];
    }
}
static void footswitch_poll(uint32_t ms)                    /* the footswitches, and their lights */
{
    int fl = bt_take(BT_FL), fr = bt_take(BT_FR);          /* (every press, at its time: tap tempo) */
    uint32_t at_l = fl ? bt_ms(BT_FL, ms) : ms, at_r = fr ? bt_ms(BT_FR, ms) : ms;
    if (fl) IN.blink_l = ms;
    if (fr) IN.blink_r = ms;
    fs_input(fl, fr, at_l, at_r, bt_down & 3u, ms);
    lights_update(ms, IN.blink_l, IN.blink_r);                   /* v57: the footswitch lights (lights.h; the tuner's too) */
}
static void module_lights(void)                             /* module lights: lit = block on (tuner: off) */
{
    for (unsigned i = 0; i < NMOD; i++) {
        int kb = mod_btn[i].block, lit = 0;
        if (!blocks[kb].on) lit = 1;
        else for (int b = 0; b < NINST; b++)               /* v59: one of its kind in the chain and on (a */
            if (DSP_KIND(b) == kb && inst_in(b) && *inst_on(b) > 0.5f) lit = 1;   /* block out of it: unlit) */
        lit &= !tun_on;
        if (!tiny) led(mod_btn[i].lport, mod_btn[i].lbit, mod_btn[i].lhigh ? lit : !lit);
    }
}
__attribute__((noipa)) static void knob_input(uint32_t ms)  /* the edit knob (and USB "ui" turns / presses; noipa: tests) */
{
    irq_off();
    int turn = enc_steps; enc_steps = 0;
    irq_on();
    if (s_knob_rev > 0.5f) turn = -turn;                   /* Settings > Controls > Knob direction */
    /* edit knob press: on Home a hold picks up a block, so there the press counts on release */
    int press = 0;
    if (bt_take(BT_EDIT)) {
        if (tun_on ? tiny : ui_wants_hold()) { IN.edit_pending = 1; IN.edit_t0 = bt_ms(BT_EDIT, ms); }   /* (v62: the
                                                      tuner: a hold leaves it on the Tiny) */
        else press = 1;
    }
    if (IN.edit_pending) {
        if (!(bt_down >> BT_EDIT & 1u)) { IN.edit_pending = 0; press = 1; }   /* released early: a press */
        else if (ms - IN.edit_t0 >= (hold_ms_tab[sidx(&s_hold) % 5] ? hold_ms_tab[sidx(&s_hold) % 5] : 500u)) {
            IN.edit_pending = 0;                              /* (moving a block, or a list as a list; v62: Back) */
            IN.dbl_pending = 0;                               /* (build 111: a press, then a hold: the hold) */
            if (!tun_on) ui_hold();
            else if (tiny) tuner_set(0);
        }
    }
    if (rem_hold) { rem_hold = 0; ui_hold(); }
    turn += rem_turn; press |= rem_press;
    rem_turn = rem_press = 0;
    if (bind_listen >= 0 && (turn || press)) {             /* v56: Settings > Buttons listening: turn cancels, a press
                                                       leaves the action without buttons */
        bind_done(press ? 0u : 0xFFFFu);
        turn = press = 0; IN.edit_pending = 0;
    }
    /* build 111: a double press on Home opens the menu (Tiny Stomp; Settings > Knob and Buttons). The first press acts
     * at once (build 111 made it wait, and opening a block felt slow); a second within DBL_MS goes back Home from what
     * the first opened, and opens the menu. A turn or a hold in between: no double press. */
    enum { DBL_MS = 400 };
    if (turn) IN.dbl_pending = 0;
    if (press && !tun_on && IN.dbl_pending && ms - IN.dbl_t0 < DBL_MS) {
        IN.dbl_pending = 0; press = 0;
        ui_home_button(); ui_menu();
    } else if (press && !tun_on) {
        IN.dbl_pending = s_ko_dbl > 0.5f && ui_menu_home();
        IN.dbl_t0 = ms;
    }
    if (tun_on) {                                          /* knob: A4; press: mute (Back: leave, buttons.h) */
        if (!tiny) IN.edit_pending = 0;
        if (turn) {
            float f = s_tun_ref + (float)turn;
            s_tun_ref = f < 430.0f ? 430.0f : f > 450.0f ? 450.0f : f;
        }
        if (press) s_tun_out = s_tun_out > 0.5f ? 0.0f : 1.0f;
    } else if (turn || press) ui_input(turn, press, 0);
}
static void buttons_poll(uint32_t ms)                       /* v56: HOME, SYS, SAVE, G-EQ and the module buttons, by
                                                               Settings > Buttons (USB "ui back|sys|savebtn|geqbtn": theirs) */
{
    uint32_t pr = 0;
    for (int b = 0; b < BB_N; b++) if (bt_take(BT_HOME + b)) pr |= 1u << b;
    pr |= (rem_back ? BB_HOME : 0u) | (rem_sys ? BB_SYS : 0u) | (rem_save ? BB_SAVE : 0u) | (rem_geq ? BB_GEQ : 0u);
    rem_back = rem_sys = rem_save = rem_geq = 0;
    btn_input(pr, (bt_down >> BT_HOME) & BB_ALL, ms);
}
static void power_poll(uint32_t ms)                         /* the battery: the status bar, the low battery warning */
{
    power_set_exact(s_bat_exact > 0.5f);
    power_update(ms, usb_host_present(), set_charge_usb > 0.5f);
    const struct power_status *ps = power_get();
    struct ui_power pw = {ps->pct, ps->mv, ps->vbus, ps->host, ps->charging, ps->paused, ble_state() == BLE_LINKED,
                          (uint8_t)exp_mode()};            /* v60c: the pedal's slot in the status bar */
    ui_power(&pw);
    static uint32_t low_ms;                                /* Settings > Power > Low battery warning */
    static int low_warned;
    int thr = low_bat_tab[sidx(&s_low_bat) & 3];
    if (!thr || ps->charging || ps->pct < 0 || ps->pct > thr + 2) low_warned = 0;
    else if (ps->pct <= thr && (!low_warned || ms - low_ms >= 300000u)) {   /* again every 5 minutes */
        char t[8], *q = fmt_u(t, (uint32_t)ps->pct);
        put(q, "%");
        ui_message("Battery low: ", t);
        low_warned = 1; low_ms = ms;
    }
}
static void inputs_poll(uint32_t ms)                        /* 100 times a second */
{
    if (bt_ticks == IN.bt_ticks_seen) {                       /* the audio interrupt isn't sampling: here */
        irq_off();
        bt_sample();
        irq_on();
    }
    IN.bt_ticks_seen = bt_ticks;
    volume_poll();
    exp_poll();                                            /* v60: the expression pedal and its button (expr.h) */
    footswitch_poll(ms);
    module_lights();
    knob_input(ms);
    buttons_poll(ms);
    pages_sync();                                          /* v52: a page's On / Off switched (or switched elsewhere) */
    groups_order();                                        /* build 104: the cards this pedal shows */
    cc_poll(ms);                                           /* v55: MIDI learn's time-out */
    fsm_poll(ms);                                          /* build 117: a mapping's prompt, kept up */
    cced_poll();                                           /* build 104: MIDI > Incoming > a mapping, edited */
    pp_map_poll();                                         /* build 122: the Preset page's Follow Global and mappings */
    pd_poll();                                             /* build 124: the pedals: their controls, learning, rows */
    midi_masks();                                          /* build 104: MIDI's switches */
    pins_poll(ms);                                         /* build 104: Developer > Pin Monitor, Find a Port */
    power_poll(ms);
}

int main(void)
{
    icache_on();                                            /* build 105: the code run in place from flash (mem.h) */
    model_read();                                           /* v60: which pedal (expr.h; v61: first, for its pins) */
    tiny_setup();
    lcd_init();
    fb_ok = lcd_framebuffer_on();                           /* draw off-screen, send only changes (lcd.h) */
    perf_apply();                                           /* SDRAM cached (defaults; the settings follow) */
    {                                                       /* the start-up screen, until the audio has settled */
        char v[40], *o = put(v, "Open Stomp " FW_VERSION ", build ");
        fmt_u(o, FW_BUILD);
        int fonts = res_ok();                              /* finds the fonts (either layout) before any text */
        ui_splash(v);
        if (!fonts) {                                   /* v48: the fonts' flash area doesn't match: say so in the
                                                              8x16 font and stop (update mode still works) */
            static const char ITCM_RO m0[] = "Update incomplete.", ITCM_RO m1[] = "Power on holding",   /* (v74: not
                                                              in the resource area: shown when it's wrong) */
                ITCM_RO m2[] = "both footswitches,", ITCM_RO m3[] = "then flash again.";
            static const char *const ITCM_RO m[4] = {m0, m1, m2, m3};
            for (int l = 0; l < 4; l++)
                for (int i = 0; m[l][i]; i++) lcd_char(4 + 16 * i, 8 + 40 * l, m[l][i], 0xFFFF, 0xF800, 2);
            lcd_flush_sync();
            for (;;) { }
        }
        lcd_flush_sync();
    }
    int adc_err = adc_init(!tiny);                          /* (the Tiny Stomp: its pins are set, tiny_setup) */
    dsp_init(48000.0f);
    flash_ok = flash_init() == 0;
    flash_xip_base = RES_XIP; flash_xip_len = RES_XIP_LEN;   /* build 105: the resource area (flash.c drops its cached lines) */
    fxreg_build();                                          /* v77: the modules the pedal knows (factory, installed) */
    scan_slots(&pk_nam);                                    /* the main loop loads the first saved ones */
    scan_slots(&pk_ir);
    lvl_init();                                             /* #98: the learned levels */
    amp_model = cab_ir = 0;
    x_init();                                               /* v58: the copies (their types' defaults) */
    for (unsigned k = 0; k < NKEYS; k++) key_default[k] = *keys[k].v;
    keys_ready = 1;
    scenes_reset();                                         /* (no preset: four copies of the defaults) */
    bind_init();                                            /* v56: the buttons' defaults (SDRAM: not zeroed) */
    if (!tiny) lights_init();                               /* v57: the footswitch lights (lights.h; the Tiny has none) */
    settings_defaults();
    presets_scan();
    settings_load();
    midi_masks();
    groups_order();                                         /* build 104: Settings' cards */
    cc_rows_build();                                        /* v55: Settings > MIDI CCs */
    pd_rebuild();                                           /* build 124: Settings > Expression Pedal */
    crash_show_saved();
    if (flash_ok) {                                         /* Settings > Footswitches > At power-on */
        int b = sidx(&s_boot_preset), last = preset_last();
        if (b == 0 && last >= 0 && preset_used[last]) p_load_(last, 0);
        if (b == 1) for (int k = 0; k < PRESET_COUNT; k++) if (preset_used[k]) { p_load_(k, 0); break; }
    }
    ublk_build();                                           /* v58: the eight, then the copies */
    ui_init(ublk, NINST);
    ui_set_presets(&ui_p);
    ui_set_scene_go(scene_dial);                            /* v43: Home's scene boxes, with the knob */
    ui_set_chain(chain_pos);
    ui_set_settings(groups, NGROUPS);
    ui_set_defaults(set_isdef);                             /* build 104: the dot by a changed setting */
    pp_init();                                             /* build 122: the Preset page's groups */
    ui_set_preset_page(preset_page, 5);                     /* v59 (build 124: + Add a Pedal; 125: Calibrate, ..) */
    ui_set_press_hook(xk_press);                            /* build 123 (#66): Add Control: the control pressed */
    ui_set_default_hook(ctl_default);                       /* build 156: a double press: the control's default */
    if (tiny) ui_set_menu(menu_page);                       /* v62: knob only (prefs_apply: the icon, a hold) */
    ui_set_info(info_line);
    prefs_apply();
    theme_apply();
    perf_apply();                                           /* (as saved) */
    fx_sandbox = fxmods_init();                             /* v75: the effect modules' sandbox (the MPU is set up) */
    if (audio_init()) { lcd_text(4, 100, "Audio clock did not lock", RGB565(255, 80, 60), 0, 2); lcd_flush_sync(); for (;;) { } }
    looper_init(&LP, &loop_mem[0][0], 2u * LOOP_CAP, loop_bk, LOOP_BK, loop_pre);   /* (build 140: one block) */
    drums_init(&DR);
    audio_set_processor2(proc);
    audio_set_watch(hang_watch);
    audio_set_tick(input_tick);
    audio_start_block(BLOCK);
    usb_init();
    ble_init();
    irq_start();
    uint32_t t0 = DWT_CYCCNT;
    while ((uint32_t)(DWT_CYCCNT - t0) < 1000u * CYCLES_PER_MS) { main_beat++; usb_task(); }   /* codecs settle, outputs off */
    if (!tiny) GPIO_DR_SET(OUT_EN_PORT) = OUT_EN_BITS;     /* (the Tiny Stomp's outputs: tiny_setup) */
    ui_input(0, 0, 0);                                      /* the first screen, after the start-up screen */
    ui_footer(0);
    lcd_flush();

    uint32_t hz = core_hz(), period = (uint32_t)((uint64_t)BLOCK * hz / 48000u);
    dsp_period = period;
    struct audio_stats s = {0}, prev_rate = {0};
    uint32_t ui_cyc_max = 0, pass_cyc_max = 0, t_pass = DWT_CYCCNT;
    IN.bt_ticks_seen = bt_ticks - 1u;
    uint32_t ms = 0, t_prev = DWT_CYCCNT, t_rate = DWT_CYCCNT, rate = 0;
    uint32_t last_in = 0, last_ui = 0, last_foot = 0, last_status = 0, last_rate = 0, pk_in = 0, dmax = 0;
    uint32_t pk4[AUDIO_CH] = {0};                           /* v48: every input's peak (status in4=: where Bluetooth audio comes in) */
    for (;;) {
        main_beat++;
        {
            uint32_t t = DWT_CYCCNT, d = t - t_pass;
            if (d > pass_cyc_max) pass_cyc_max = d;
            t_pass = t;
        }
        usb_task();
        if (!fx_sandbox) fxmods_poll();                     /* v75: load the effect modules the blocks ask for */
        fx_fail_note();                                    /* v75: one failed: say which */
        uint32_t now = DWT_CYCCNT, d = (now - t_prev) / CYCLES_PER_MS;
        ms += d; t_prev += d * CYCLES_PER_MS;
        main_ms = ms;
        link_poll(ms);                                     /* an upload's bytes, else a command line; MIDI in */

        uint32_t t_ui = DWT_CYCCNT, ui_cyc = 0;
        if (ms - last_in >= 10) { last_in = ms; inputs_poll(ms); }   /* inputs, 100 Hz */
        for (unsigned k = 0; k < NSKEYS; k++)               /* settings: saved 1 s after the last change */
            if (*skeys[k].v != set_seen[k]) { set_seen[k] = *skeys[k].v; set_change_ms = ms; set_pending = 1; }
        if (ccg_dirty == 1) { ccg_dirty = 2; set_change_ms = ms; set_pending = 1; }   /* v55: the global CC map */
        if (set_pending && ms - set_change_ms >= 1000 && !up.active && !data_restored) {
            set_pending = 0;
            if (settings_save()) ui_message("Could not save the settings", "");
        }
        chain_normalize();                                 /* USB, presets and the UI move blocks by position */
        chain_poll();                                      /* v58: the free chain (chain.h) */
        if (pp_save) { pp_save = 0; ui_save_button(); }   /* v59: the Preset page's Save / rename */
        if (pp_del) { pp_del = 0; pp_delete(); }           /* v60e: the Preset page's Delete preset */
        if (menu_go) { int a = menu_go - 1; menu_go = 0; ui_home_button(); menu_do(a); }   /* v62: the menu's row */
        pk_groups(&pk_nam); pk_groups(&pk_ir);             /* Model / Variant rows -> the slot, the slot -> them */
        pk_rows_in(&pk_nam); pk_rows_in(&pk_ir);
        pk_update(&pk_nam);
        pk_update(&pk_ir);
        pk_groups(&pk_nam2); pk_groups(&pk_ir2);           /* build 139: the second Amp's and Cab's (after the first's:
                                                              they copy its list in) */
        pk_rows_in(&pk_nam2); pk_rows_in(&pk_ir2);
        pk_update(&pk_nam2);
        pk_update(&pk_ir2);
        amp_sync();                                        /* v73: the Engine and Length (presets, scenes, USB, UI) */
        lv_poll();                                         /* #98: Normalize */
        if (preset_hold) { preset_hold = 0; audio_dsp_pause(0); }   /* v76: a preset load: the model / IR are in */
        cab_len_rows();
        tv_poll();                                         /* v77: the effect blocks' Type rows (fxtypes.h) */
        dly_sync_poll();                                   /* build 86: the delays on Tempo */
        pk_rows_out(&pk_nam); pk_rows_out(&pk_ir);
        pk_rows_out(&pk_nam2); pk_rows_out(&pk_ir2);
        if (preset_settle && !up.active) {                 /* the pickers have followed the preset */
            preset_settled();
        }
        ctl_feed();                                        /* changes from anywhere -> USB events, MIDI out */
        looper_poll(&LP, 65536);                           /* (stopped mid-overdub: finish the layer, a piece a pass) */
        {                                                  /* build 140: the loop's events: the drums (Sync), the waveform */
            uint32_t pm = irq_save(), e = LP.ev;
            LP.ev = 0;
            irq_restore(pm);
            if (s_loop_sync > 0.5f) {                      /* (the interrupt started / stopped them on the sample) */
                if ((e & LOOP_EV_STOP) && dr_on) { dr_on = 0; loop_dr_follow = 1; }
                else if ((e & LOOP_EV_START) && loop_dr_follow) { dr_on = 1; loop_dr_follow = 0; }
            } else loop_dr_follow = 0;
            if (e) loop_peak_at = 0;
            if (looper_peaks(&LP, loop_peak, (int)sizeof loop_peak, &loop_peak_at, 16384u)) loop_peak_gen++;
        }
        {
            uint32_t lsm = LP.state == LOOP_REC ? LP.pos : LP.len;
            struct ui_looper ul = {(uint8_t)LP.state, (uint8_t)LP.after_rec_dub,
                                   (uint8_t)(LP.len ? (uint64_t)LP.pos * 255u / LP.len : 0u),
                                   (uint16_t)(lsm / 48000u), (uint16_t)(LOOP_CAP / 48000u), (uint16_t)(lsm / 4800u),
                                   loop_peak, (uint16_t)sizeof loop_peak, loop_peak_gen,   /* build 140 */
                                   (uint8_t)(LP.rev | LP.half << 1 | (LP.stopping ? 4 : 0))};
            ui_set_looper(&ul);
            uint32_t st = DR.now, pb = (uint32_t)drums_per_beat(DR.pat);   /* v51: the drums, for the status bar */
            int dp = sidx(&s_dr_pat);                       /* v52: the Drums page's grid (the setting's pattern) */
            struct ui_drums ud = {(uint8_t)(dr_on && DR.run), (uint8_t)(st % pb ? 0 : st == 0 ? 1 : 2),
                                  (uint16_t)(DR.bpm + 0.5f), (uint8_t)dp, (uint8_t)drums_steps(dp),
                                  (uint8_t)drums_per_beat(dp), (uint8_t)st, drums_mark};
            ui_set_drums(&ud);
        }
        theme_apply();                                     /* (Settings or USB may have changed it) */
        prefs_apply();
        meters_poll(ms);                                   /* build 92 (#19): Level meters */
        perf_apply();
        eq_presets_poll();                                 /* an EQ Preset row moved: apply it; else name the values */
        ui_cyc += DWT_CYCCNT - t_ui;
        if (tun_on) {                                      /* the tuner: analyse (every 10 ms of audio), draw ~50 fps */
            uint32_t t = DWT_CYCCNT;
            if (tuner_poll(s_tun_ref, &tun_rd)) {
                uint32_t c = DWT_CYCCNT - t;
                if (c > tun_cyc_max) tun_cyc_max = c;
            }
            if (ms - last_ui >= 20 && lcd_idle()) {
                last_ui = ms;
                struct ui_tuner u = {tun_rd.valid, tun_rd.live, tun_rd.note, tun_rd.cents, tun_rd.hz, s_tun_ref,
                                     (uint8_t)(s_tun_out > 0.5f)};
                ui_tuner_draw(&u, ms);
            }
            ui_cyc += DWT_CYCCNT - t;
        } else if (ms - last_ui >= 50) { uint32_t t = DWT_CYCCNT; last_ui = ms; ui_refresh(); ui_cyc += DWT_CYCCNT - t; }
        if (ui_cyc > ui_cyc_max) ui_cyc_max = ui_cyc;
        lcd_flush();                                       /* what this pass drew (with DMA: the next piece of it) */
        if (ms - last_foot >= 100) {
            last_foot = ms;
            audio_take(&s);
            if (s.overloads != ovl_seen && ms - ovl_ms >= 250) {   /* the DSP fell behind: shed the heaviest block */
                uint32_t nw = s.overloads - ovl_seen;
                if (ms - ovl_ms > 1000u) ovl_run_ms = ms;   /* build 101: overloads since (a gap of 1 s: a new run) */
                ovl_seen = s.overloads; ovl_ms = ms;
                ovl_after_ms = ms - preset_ms;
                /* v59g: within 1.5 s of a preset change an overload is the switch itself (the 50 ms of silence covers
                 * it): no block switched off. Past that, a chain that can't keep up loses its heaviest block, as before.
                 * Issue #49: only the first one is the switch; a second means the preset itself is too heavy, so it
                 * acts at once (waiting out the 1.5 s, then 1 s between switch-offs, stuttered for seconds). Every
                 * overload counted after a switch-off is a chain still too heavy, so the next check is 250 ms later. */
                int excuse = s_ovl_grace > 0.5f && ovl_after_ms < grace_tab[sidx(&s_grace_t) % 5u] && nw == 1
                             && ovl_excused != preset_ms;  /* (build 101: the wait's length, Settings > Chain) */
                if (excuse) { ovl_excused = preset_ms; ui_message("DSP overload (preset change)", ""); }
                else if (s_ovl > 0.5f && ms - ovl_run_ms >= ovl_delay_tab[sidx(&s_ovl_delay) % 5u])
                    overload_relief();          /* (Settings > Audio > Overload protection; build 101: after overloads
                                                   went on this long, its "Act after") */
                else ui_message("DSP overload", "");   /* (Off, or waiting: only says so) */
            }
            if (s.peak[0] > pk_in) pk_in = s.peak[0];
            for (int c = 0; c < AUDIO_CH; c++) if (s.peak[c] > pk4[c]) pk4[c] = s.peak[c];
            if (s.dsp_cycles_max > dmax) dmax = s.dsp_cycles_max;
            ovl_load10 = (uint32_t)((uint64_t)s.dsp_cycles_max * 1000u / period);   /* v58: the overload guard's */
            irq_off();          /* (v59h: the guard adds to ovl_pend[1] in the interrupt) */
            ovl_pend[0] = ovl_pend[1]; ovl_pend[1] = 0.0f;
            irq_on();
            near_limit(ms);                                /* issue #49 */
            info_dsp = (int)((uint64_t)s.dsp_cycles * 1000u / period);
            ui_footer(info_dsp);
            if (info_dsp > info_dsp_max) info_dsp_max = info_dsp;
            info_in_db10 = db10(s.peak[0]);
            info_ovl = s.overloads; info_err = s.errors[0] + s.errors[1];
        }
        if (ms - last_rate >= 1000) {                              /* frames and time sampled together */
            struct audio_stats r;
            audio_take_counters(&r);
            uint32_t c = DWT_CYCCNT - t_rate;
            rate = (uint32_t)((uint64_t)(r.frames[0] - prev_rate.frames[0]) * hz / (c ? c : 1));
            prev_rate = r; t_rate += c; last_rate = ms;
        }
        if (!ble_host()) ble_fresh = 1;
        if (ms - last_status >= 200 && (usb_connected() || ble_host())) {   /* (build 131: Bluetooth, each tick too) */
            last_status = ms;
            char *b = st_line, *o = b;                     /* ~3.2 KB (build 131: was 3584 on the stack) */
            o = put(o, "t="); o = fmt_fix(o, (int32_t)(ms / 100), 1);
            o = put(o, " dsp="); o = fmt_fix(o, (int32_t)((uint64_t)s.dsp_cycles * 1000u / period), 1);
            o = put(o, " max="); o = fmt_fix(o, (int32_t)((uint64_t)dmax * 1000u / period), 1);
            o = put(o, " late="); o = fmt_u(o, s.late);
            o = put(o, " ovl="); o = fmt_u(o, s.overloads);
            o = put(o, " ovl_gap="); o = fmt_fix(o, (int32_t)((uint64_t)s.ovl_gap * 1000u / period), 1);   /* v59g: % of */
            o = put(o, " ovl_cyc="); o = fmt_fix(o, (int32_t)((uint64_t)s.ovl_cyc * 1000u / period), 1);   /* a block */
            o = put(o, " ovl_after="); o = fmt_u(o, ovl_after_ms);
            o = put(o, " ovl_starved="); o = fmt_u(o, s.ovl_starved);   /* issue #49: of ovl, the main loop starved */
            o = put(o, " starve=");  o = fmt_u(o, s.starved[0] + s.starved[1]);
            o = put(o, " err="); o = fmt_u(o, s.errors[0] + s.errors[1]);
            o = put(o, " rate="); o = fmt_u(o, rate);
            o = put(o, " ui="); for (const char *u = ui_state(); *u; u++) *o++ = *u == ' ' ? '_' : *u;   /* (v51: one
                                                              field: "Global EQ:2" split the Bluetooth deltas) */
            o = put(o, tun_on ? " tuner=1" : " tuner=0");       /* v39: the reading (note: e.g. E1, A#2; "-" none) */
            if (tun_on) {
                o = put(o, " tun_note=");
                if (tun_rd.valid) { o = put(o, tuner_note_name(tun_rd.note)); o = fmt_u(o, (uint32_t)tuner_note_octave(tun_rd.note)); }
                else o = put(o, "-");
                o = put(o, " tun_cents="); o = fmt_fix(o, (int32_t)(tun_rd.cents * 10.0f + (tun_rd.cents < 0 ? -0.5f : 0.5f)), 1);
                o = put(o, " tun_hz="); o = fmt_fix(o, (int32_t)(tun_rd.hz * 100.0f + 0.5f), 2);
                o = put(o, tun_rd.live ? " tun_live=1" : " tun_live=0");
                o = put(o, tun_idle ? " tun_idle=1" : " tun_idle=0");
            }
            o = put(o, " tun_us="); o = fmt_u(o, tun_cyc_max / (CYCLES_PER_MS / 1000u));
            o = put(o, usb_midi_mounted() ? " midi=1" : " midi=0");   /* v41 */
            o = put(o, " midi_rx="); o = fmt_u(o, midi_rx); o = put(o, " midi_tx="); o = fmt_u(o, midi_tx);
            {                                              /* v47 */
                static const char *const bs[4] = {"off", "start", "ready", "linked"};
                o = put(o, " ble="); o = put(o, bs[ble_state() & 3]);
                o = put(o, " ble_rx="); o = fmt_u(o, ble_st.rx); o = put(o, " ble_tx="); o = fmt_u(o, ble_st.tx);
                o = put(o, " ble_msgs="); o = fmt_u(o, ble_st.msgs);
                o = put(o, " ble_err="); o = fmt_u(o, ble_st.errors + ble_st.overruns + ble_st.dropped);
                o = put(o, " ble_txdrop="); o = fmt_u(o, ble_st.tx_drop);   /* v50d: apart (text the module had no room for) */
                o = put(o, " ble_resent="); o = fmt_u(o, ble_st.resent);   /* v50 */
                o = put(o, " ble_lost="); o = fmt_u(o, ble_st.lost);
                o = put(o, " ble_bad_in="); o = fmt_u(o, ble_st.bad_in);   /* build 135 */
                o = put(o, " ble_dup_in="); o = fmt_u(o, ble_st.dup_in);
                o = put(o, " ble_ack_late="); o = fmt_u(o, ble_st.ack_late);
                o = put(o, " ble_ovr="); o = fmt_u(o, ble_st.overruns);
                o = put(o, ble_host() ? " ble_host=1" : " ble_host=0");   /* v48: the Manager over Bluetooth */
            }
            o = put(o, " bpm="); o = fmt_u(o, tap_beat ? (60000u + tap_beat / 2u) / tap_beat : 0u);
            o = put(o, " scene="); o = fmt_u(o, (uint32_t)scene_cur + 1);   /* v42 */
            {                                              /* v45 */
                static const char *const ls[6] = {"empty", "rec", "play", "dub", "stop", "arm"};   /* (build 140: arm) */
                o = put(o, " loop="); o = put(o, ls[LP.state % 6]);
                o = put(o, " loop_len_ms="); o = fmt_u(o, LP.len / 48u);
                o = put(o, " loop_pos_ms="); o = fmt_u(o, LP.pos / 48u);
                o = put(o, " loop_undo="); o = fmt_u(o, (uint32_t)((LP.can_undo > 0) | (LP.can_redo > 0) << 1 | LP.layer << 2));
                /* build 140: the levels of undo / redo; reverse | half speed << 1 | stopping << 2; the waveform's count */
                o = put(o, " loop_levels="); o = fmt_u(o, (uint32_t)LP.can_undo); *o++ = '/'; o = fmt_u(o, (uint32_t)LP.can_redo);
                o = put(o, " loop_play="); o = fmt_u(o, (uint32_t)(LP.rev | LP.half << 1 | (LP.stopping ? 4 : 0)));
                o = put(o, " loop_wave="); o = fmt_u(o, loop_peak_gen);
            }
            o = put(o, " drums="); o = fmt_u(o, (uint32_t)dr_on);   /* v51 */
            o = put(o, " cc="); o = fmt_u(o, (uint32_t)nccg); *o++ = '/'; o = fmt_u(o, (uint32_t)nccp);   /* v55 */
            o = put(o, " fsm="); o = fmt_u(o, fsm_sum());          /* build 120: the Per Preset footswitches (fsmap.h) */
            o = put(o, " cc_learn="); o = fmt_u(o, (uint32_t)cc_learn_on);
            o = put(o, " exp_learn="); o = fmt_u(o, (uint32_t)exp_learn_slot());   /* build 89: 0, 1 A, 2 B */
            o = exp_status(o);                             /* v60: model=, exp= (expr.h) */
            o = put(o, " btn_learn="); o = bind_listen < 0 ? put(o, "-") : put(o, skeys_name(&bmap[bind_listen]) + 4);
            o = put(o, " fs_mode="); o = fmt_u(o, (uint32_t)sidx(&s_fs_mode));   /* v43: 0 presets 1 scenes 2 stomp */
            o = put(o, " scene_vals="); o = fmt_u(o, (uint32_t)scene_vals);
            o = put(o, " preset="); o = fmt_u(o, (uint32_t)(preset_cur + 1));
            o = put(o, " pgen="); o = fmt_u(o, preset_list_gen);   /* build 131: the preset list / settings changed (#70) */
            o = put(o, " sgen="); o = fmt_u(o, settings_gen);
            o = put(o, p_edited() ? " edited=1" : " edited=0");
            o = put(o, " enc="); o = fmt_u(o, enc_raw[0]); o = put(o, "/"); o = fmt_u(o, enc_raw[1]);
            o = put(o, " knob="); o = fmt_u(o, IN.vol_kv < 0 ? 0 : (uint32_t)IN.vol_kv);
            int odt = (int)(od_type + 0.5f), tsel[5] = {odt, eq_t(), (int)(mod_type + 0.5f), (int)(delay_type + 0.5f), (int)(rev_type + 0.5f)};
            static const uint8_t tbase[5] = {0, 20, 30, 50, 70};
            for (unsigned i = 0; i < NKEYS; i++) {
                int g = keys[i].od, grp = g >= 70 ? 4 : g >= 50 ? 3 : g >= 30 ? 2 : g >= 20 ? 1 : 0;
                if (g >= 200) { if (!inst_in(g - 200) || !inst_in(SPLIT_I)) continue; }   /* a row */
                else if (g >= 180) { if (!inst_in(g - 180)) continue; }   /* build 83: Stereo / Mono */
                else if (g >= 100) { if (!inst_in(DSP_BLOCKS + g - 100)) continue; }   /* v58: a copy out of the chain */
                else if (g >= 90) { if (*tv_type[g - 90] < (float)OSFX_NUM_BASE) continue; }   /* v77 */
                else if (g && g - tbase[grp] != tsel[grp]) continue;     /* other types' knobs */
                if (o > b + sizeof st_line - 1536) break;  /* build 131: room for the rest (~1.2 KB) kept */
                *o++ = ' '; o = put(o, keys[i].key); *o++ = '=';
                o = fmt_val(o, *keys[i].v);                /* (v77: a module's number, whole) */
            }
            o = put(o, " level="); o = fmt_fix(o, (int32_t)(level * 1000.0f), 3);
            o = meters_status(o);                          /* build 92 (#19) */
            o = put(o, " in="); { int dd = db10(pk_in); o = dd <= -999 ? put(o, "-inf") : fmt_fix(o, dd, 1); }
            o = put(o, " in4=");                           /* v48: SAI1 L, R, SAI3 L, R (dB) */
            for (int c = 0; c < AUDIO_CH; c++) {
                int dd = db10(pk4[c]);
                if (c) *o++ = ',';
                o = dd <= -999 ? put(o, "-inf") : fmt_fix(o, dd, 1);
            }
            o = put(o, adc_err ? " adc=CALFAIL" : "");
            o = put(o, fb_ok ? " fb=1 " : " fb=0 ");
            o = perf_state(o);
            o = put(o, " ui_ms_max="); o = fmt_ms(o, ui_cyc_max);
            o = put(o, " pass_ms_max="); o = fmt_ms(o, pass_cyc_max);
            o = put(o, " dma_ms_max="); o = fmt_ms(o, lcd_st.dma_cyc_max);
            o = put(o, " cpu_send_ms_max="); o = fmt_ms(o, lcd_st.cpu_cyc_max);
            o = put(o, " px_dma="); o = fmt_u(o, lcd_st.dma_px);
            o = put(o, " px_cpu="); o = fmt_u(o, lcd_st.cpu_px);
            o = put(o, " draw_waits="); o = fmt_u(o, lcd_st.draw_waits);                 /* v44 */
            o = put(o, " draw_wait_ms_max="); o = fmt_ms(o, lcd_st.draw_wait_cyc_max);
            ui_cyc_max = pass_cyc_max = lcd_st.dma_cyc_max = lcd_st.cpu_cyc_max = lcd_st.draw_wait_cyc_max = 0;
            o = put(o, " theme="); o = fmt_u(o, (uint32_t)(set_theme + 0.5f));
            {
                struct usb_audio_stats ua;
                usb_audio_get_stats(&ua);
                o = put(o, " ua_rec="); o = fmt_u(o, ua.rec);
                o = put(o, " ua_play="); o = fmt_u(o, ua.play);
                o = put(o, " ua_fifo="); o = fmt_u(o, ua.play_fifo);
                o = put(o, " ua_under="); o = fmt_u(o, ua.underruns);
                o = put(o, " ua_blocks="); o = fmt_u(o, ua.rec_blocks); *o++ = '/'; o = fmt_u(o, ua.play_blocks);
                o = put(o, " ua_db="); o = put(o, ua.rec_mute ? "mute" : ""); if (!ua.rec_mute) o = fmt_fix(o, ua.rec_db, 0);
                *o++ = '/'; o = put(o, ua.play_mute ? "mute" : ""); if (!ua.play_mute) o = fmt_fix(o, ua.play_db, 0);
            }
            {
                const struct power_status *ps = power_get();
                o = put(o, " bat="); o = ps->pct < 0 ? put(o, "?") : fmt_u(o, (uint32_t)ps->pct);
                o = put(o, " bat_now="); o = fmt_u(o, (uint32_t)ps->pct_now);
                o = put(o, " bat_mv="); o = fmt_u(o, (uint32_t)ps->mv);
                o = put(o, " bat_adc="); o = fmt_fix(o, ps->adc10, 1);
                o = put(o, " bat_raw="); o = fmt_fix(o, ps->raw10, 1);   /* build 129: 12 bits, x10 */
                o = put(o, " bat_mvf="); o = fmt_u(o, (uint32_t)ps->mv_fine);
                o = put(o, " vbus="); o = fmt_u(o, ps->vbus);
                o = put(o, " host="); o = fmt_u(o, ps->host);
                o = put(o, " charging="); o = fmt_u(o, ps->charging);
                o = put(o, " paused="); o = fmt_u(o, ps->paused);
                o = put(o, " gpio2_20="); o = fmt_u(o, ps->gpio2_20);
                o = put(o, " charge_usb="); o = fmt_u(o, set_charge_usb > 0.5f);
            }
            for (int k = 0; k < 4; k++) {                  /* (build 139: nam2= / ir2=, the second Amp's / Cab's, while
                                                              it is in the chain) */
                const struct picker *pk = k == 1 ? &pk_ir : k == 2 ? &pk_nam2 : k == 3 ? &pk_ir2 : &pk_nam;
                if (k >= 2 && !inst_in(pk->inst)) continue;
                o = put(o, k == 1 ? " ir=" : k == 2 ? " nam2=" : k == 3 ? " ir2=" : " nam=");
                if (pk->err) o = put(o, "LOADFAIL");
                else if (pk->loaded < 0) o = put(o, "none");
                else for (const char *q = pk->name; *q; q++) *o++ = *q == ' ' ? '_' : *q;   /* <= 47 */
                *o = 0;
            }
            o = put(o, " ir_skip="); o = fmt_u(o, ir_skipped());   /* the IR's leading silence dropped (samples) */
            o = nz_status(o);                              /* #98: nz= nz_learn= (levels.h) */
            o = put(o, "\r\n");
            if (usb_connected()) usb_write(b);
            if (ble_host()) ble_status(b, ms);              /* (build 131: it decides what goes, and when) */
            pk_in = dmax = 0;
            for (int c = 0; c < AUDIO_CH; c++) pk4[c] = 0;
        }
    }
}
