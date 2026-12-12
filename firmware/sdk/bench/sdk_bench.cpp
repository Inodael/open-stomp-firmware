/* The SDK effects next to the firmware's own, compiled for the pedal (the firmware's flags) and timed by
 * tests/sdk_cost.py in the emulator: one block of each, the same input and knobs. */
#include "fx_types.h"
#include "od_fx.h"
#include "os4_fir.h"
#include "../effects/chorus.h"
#include "../effects/analog_delay.h"
#include "../effects/red_drive.h"
#include "../effects/red_comp.h"
#include "../effects/phaser.h"
#include "../effects/detune.h"
#include "../effects/reverse_delay.h"
#include "../effects/hall.h"
#include "../os/slot.h"

extern "C" void __cxa_pure_virtual() { for (;;) {} }

static const float FS = 48000.0f;
constexpr int N = 32;
static fxt::Mod old_mod;
static fxt::Delay old_dly;
static odfx::OdFx old_od;
static float mod_mem[fxt::Mod::LEN], dly_mem[fxt::Delay::LEN];
static float up_coef[160], up_state[160 / 4 + 64 - 1], down_state[160 + 4 * 64 - 1], ubuf[4 * 64];
static arm_fir_interpolate_instance_f32 up;
static arm_fir_decimate_instance_f32 down;

static float arena[(1u << 18) + 4096], ch_mem[4096];
alignas(16) static unsigned char s_ch[sizeof(Chorus)], s_dl[sizeof(AnalogDelay)], s_dr[sizeof(RedDrive)];
static os::Slot ch, dl;                            /* (chorus and delay: with the host's side, as the firmware's) */
static os::Instance *dr;

/* phase 2: one more per block */
static odfx::OdFx old_cmp;
static fxt::Mod old_ph, old_dt;
static fxt::Delay old_rv;
static fxt::Rev old_hall;
static float ph_mem[fxt::Mod::LEN], dt_mem[fxt::Mod::LEN], rv_mem[fxt::Delay::LEN], hall_mem[fxt::ARENA];
static float sdk_rv_mem[(1u << 18) + 1024], sdk_hall_mem[32768], small_mem[2][4096];
alignas(16) static unsigned char s_cm[sizeof(RedComp)], s_ph[sizeof(Phaser)], s_dt[sizeof(Detune)], s_rv[sizeof(ReverseDelay)], s_hl[sizeof(Hall)];
static os::Slot ph, dt, rv, hl;
static os::Instance *cm;

extern "C" {
float bench_in[N], bench_out[N];
float bench_k[4];                                  /* the knobs, 0..1: mapped to each effect's range below */

int bench_setup(void)
{
    old_mod.init(mod_mem, FS);
    old_dly.init(dly_mem, FS);
    old_dly.amt = 1.0f; old_dly.send = 1.0f;
    old_od.init(FS);
    for (int i = 0; i < 160; i++) up_coef[i] = os4_fir[i] * 4;
    arm_fir_interpolate_init_f32(&up, 4, 160, up_coef, up_state, N);
    arm_fir_decimate_init_f32(&down, 160, 4, os4_fir, down_state, 4 * N);
    static float dr_mem[64];
    os::Host h;
    h.fs = FS; h.mem = dr_mem; h.size = 64;
    dr = RedDrive::make(s_dr, h);
    old_cmp.init(FS);
    old_ph.init(ph_mem, FS);
    old_dt.init(dt_mem, FS);
    old_rv.init(rv_mem, FS);
    old_rv.amt = 1.0f; old_rv.send = 1.0f;
    old_hall.init(hall_mem, FS);
    static float cm_mem[64];
    os::Host h2;
    h2.fs = FS; h2.mem = cm_mem; h2.size = 64;
    cm = RedComp::make(s_cm, h2);
    if (!cm || !ph.start(os_effect_Phaser, s_ph, small_mem[0], 4096, FS, N) || !dt.start(os_effect_Detune, s_dt, small_mem[1], 4096, FS, N)
        || !rv.start(os_effect_ReverseDelay, s_rv, sdk_rv_mem, sizeof sdk_rv_mem / 4, FS, N)
        || !hl.start(os_effect_Hall, s_hl, sdk_hall_mem, sizeof sdk_hall_mem / 4, FS, N)) return 0;
    return ch.start(os_effect_Chorus, s_ch, ch_mem, 4096, FS, N) && dl.start(os_effect_AnalogDelay, s_dl, arena, sizeof arena / 4, FS, N) && dr;
}
static const float KC = 32.0f / (32.0f + 480.0f);
void old_chorus(void)
{
    float kn[5] = {0.1f + 4.9f * bench_k[0], bench_k[1], bench_k[2], 0, 0};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    old_mod.process(bench_out, N, true, fxt::MOD_CHORUS, kn, KC);
}
void sdk_chorus(void)
{
    float kn[3] = {0.1f + 4.9f * bench_k[0], bench_k[1], bench_k[2]};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    ch.process(bench_out, N, true, kn, KC);
}
void old_delay(void)
{
    float kn[4] = {1.05f * bench_k[1], bench_k[2], bench_k[3], 0};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    old_dly.process(bench_out, N, true, fxt::DLY_ANALOG, 20.0f + 980.0f * bench_k[0], kn, KC);
}
void sdk_delay(void)
{
    float kn[4] = {20.0f + 980.0f * bench_k[0], 1.05f * bench_k[1], bench_k[2], bench_k[3]};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    dl.process(bench_out, N, true, kn, KC);
}
void old_drive(void)
{
    float kn[4] = {bench_k[0], bench_k[1], bench_k[2], 0};
    old_od.process(odfx::T_RED_DRIVE, kn, bench_in, bench_out, N, KC, &up, &down, ubuf);
}
void sdk_drive(void)
{
    float kn[3] = {bench_k[0], bench_k[1], bench_k[2]};
    dr->render(bench_in, bench_out, N, kn, KC);
}

void old_comp(void)
{
    float kn[4] = {bench_k[0], bench_k[1], 0, 0};
    old_cmp.process(odfx::T_RED_COMP, kn, bench_in, bench_out, N, KC, &up, &down, ubuf);
}
void sdk_comp(void) { float kn[2] = {bench_k[0], bench_k[1]}; cm->render(bench_in, bench_out, N, kn, KC); }
void old_phaser(void)
{
    float kn[5] = {0.05f + 4.95f * bench_k[0], bench_k[1], 0.9f * bench_k[2], bench_k[3], 0};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    old_ph.process(bench_out, N, true, fxt::MOD_PHASER, kn, KC);
}
void sdk_phaser(void)
{
    float kn[4] = {0.05f + 4.95f * bench_k[0], bench_k[1], 0.9f * bench_k[2], bench_k[3]};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    ph.process(bench_out, N, true, kn, KC);
}
void old_detune(void)
{
    float kn[5] = {30.0f * bench_k[0], bench_k[1], 0, 0, 0};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    old_dt.process(bench_out, N, true, fxt::MOD_DETUNE, kn, KC);
}
void sdk_detune(void)
{
    float kn[2] = {30.0f * bench_k[0], bench_k[1]};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    dt.process(bench_out, N, true, kn, KC);
}
void old_reverse(void)
{
    float kn[4] = {0.95f * bench_k[1], bench_k[2], 0, 0};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    old_rv.process(bench_out, N, true, fxt::DLY_REVERSE, 20.0f + 980.0f * bench_k[0], kn, KC);
}
void sdk_reverse(void)
{
    float kn[3] = {20.0f + 980.0f * bench_k[0], 0.95f * bench_k[1], bench_k[2]};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    rv.process(bench_out, N, true, kn, KC);
}
void old_hall_(void)
{
    float kn[4] = {bench_k[0], 99.0f * bench_k[1], bench_k[2], bench_k[3]};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    old_hall.process(bench_out, N, true, fxt::REV_HALL, kn, KC);
}
void sdk_hall_(void)
{
    float kn[4] = {bench_k[0], 99.0f * bench_k[1], bench_k[2], bench_k[3]};
    for (int i = 0; i < N; i++) bench_out[i] = bench_in[i];
    hl.process(bench_out, N, true, kn, KC);
}
}
