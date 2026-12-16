/* Settings > Info: the pedal's state as rows of text. Included by main.c. */

/* ---- Settings > Info ------------------------------------------------------------------------------- */
static int info_dsp, info_dsp_max, info_in_db10 = -999;   /* tenths of a percent / dB, from the main loop */
static uint32_t info_ovl, info_err;
static void put_cut(char *o, const char *s)               /* build 106: a name, cut to 31 characters (ui.h: an Info
                                                              value is < 32; an IR or model name can be 47: the Cab IR
                                                              line ran over the page's buffer and crashed the pedal) */
{
    int i = 0;
    for (; s[i] && i < 31; i++) o[i] = s[i];
    o[i] = 0;
}
static int info_line(int i, char *l, char *v)
{
    const struct power_status *ps = power_get();
    char *o = v;
    *v = 0;
    switch (i) {
    case 0: put(l, "Firmware"); o = put(o, FW_VERSION " build "); fmt_u(o, FW_BUILD); return UI_INFO_TEXT;
    case 1: {
        uint32_t t = main_ms / 1000u;
        put(l, "Uptime");
        o = fmt_u(o, t / 3600u); *o++ = ':';
        *o++ = (char)('0' + t / 600u % 6u); *o++ = (char)('0' + t / 60u % 10u); *o++ = ':';
        *o++ = (char)('0' + t % 60u / 10u); *o++ = (char)('0' + t % 10u); *o = 0;
        return UI_INFO_TEXT;
    }
    case 2:
        put(l, "Battery");
        if (ps->pct < 0) { put(o, "measuring..."); return UI_INFO_DIM; }
        o = fmt_u(o, (uint32_t)ps->pct); o = put(o, "%   ");
        o = fmt_fix(o, (s_bat_exact > 0.5f ? ps->mv_fine : ps->mv) / 10, 2); put(o, " V");   /* (build 130) */
        return ps->pct <= 10 && !ps->charging ? UI_INFO_WARN : UI_INFO_TEXT;
    case 3: put(l, "Charging"); put(o, ps->charging ? "Yes" : ps->paused ? "Paused (computer)" : "No");
        return ps->charging ? UI_INFO_GOOD : ps->paused ? UI_INFO_WARN : UI_INFO_DIM;
    case 4: put(l, "USB power"); put(o, ps->vbus ? "Yes" : "No"); return ps->vbus ? UI_INFO_TEXT : UI_INFO_DIM;
    case 5: put(l, "Computer"); put(o, ps->host ? "Connected" : "Not connected"); return ps->host ? UI_INFO_USB : UI_INFO_DIM;
    case 6: {
        struct usb_audio_stats ua;
        usb_audio_get_stats(&ua);
        put(l, "USB audio");
        put(o, ua.rec && ua.play ? "Recording + playing" : ua.rec ? "Recording" : ua.play ? "Playing" : "Idle");
        return ua.rec || ua.play ? UI_INFO_USB : UI_INFO_DIM;
    }
    case 7: put(l, "DSP load"); o = fmt_u(o, (uint32_t)(info_dsp + 5) / 10u); o = put(o, "%   max ");
        o = fmt_u(o, (uint32_t)(info_dsp_max + 5) / 10u); put(o, "%");
        return info_dsp_max >= 900 ? UI_INFO_WARN : UI_INFO_TEXT;
    case 8: put(l, "Overloads"); fmt_u(o, info_ovl); return info_ovl ? UI_INFO_WARN : UI_INFO_DIM;
    case 9: put(l, "Input peak");
        if (info_in_db10 <= -999) put(o, "silent"); else { o = fmt_fix(o, info_in_db10, 1); put(o, " dB"); }
        return info_in_db10 > -10 ? UI_INFO_WARN : UI_INFO_TEXT;
    case 10: {
        int n = 0;
        for (int k = 0; k < PRESET_COUNT; k++) n += preset_used[k] != 0;
        put(l, "Presets saved"); o = fmt_u(o, (uint32_t)n); o = put(o, " of "); fmt_u(o, PRESET_COUNT);
        return UI_INFO_TEXT;
    }
    case 11: put(l, "Amp model"); put_cut(o, pk_nam.loaded < 0 ? "None" : pk_nam.name); return UI_INFO_TEXT;
    case 12: put(l, "Cab IR"); put_cut(o, pk_ir.loaded < 0 ? "None" : pk_ir.name); return UI_INFO_TEXT;
    case 13: put(l, "Theme"); put_cut(o, theme_now.name); return UI_INFO_TEXT;
    case 14: put(l, "Flash"); put(o, flash_ok ? "OK" : "Not available"); return flash_ok ? UI_INFO_GOOD : UI_INFO_WARN;
    case 16:                                               /* build 129: to the mV (a load's sag shows) */
        put(l, "Voltage");
        if (ps->pct < 0) { put(o, "measuring..."); return UI_INFO_DIM; }
        put(fmt_fix(o, ps->mv_fine, 3), " V");
        return UI_INFO_TEXT;
    case 15: put(l, "Audio errors"); fmt_u(o, info_err); return info_err ? UI_INFO_WARN : UI_INFO_DIM;
    default: *l = 0; return UI_INFO_END;
    }
}

/* A footswitch (side 0 left, 1 right), as Settings > Footswitches says: previous / next preset, or a block on / off */
/* Tap tempo (a footswitch set to it): the beat is the average of the last three intervals between taps (0.1..2 s
 * apart; a longer gap starts over); the delay time = the beat x Delay > Tap note. */
/* Build 86: each factory Delay's Sync. Tempo (0): once there is a tempo (tapped, MIDI clock, the drums' Tempo while
 * it follows tap: tap_beat), its time is the tempo x its Tap note, always: a load, a scene, a new Tap note. Own (1):
 * its Time; taps and clock leave it. x: -1 the main Delay, 6 / 7 the copies (an installed module: its own knobs). */
static int dly_follows(int x)
{
    if (!tap_beat || dly_hold) return 0;
    if ((x < 0 ? delay_type : x_type[x]) >= (float)OSFX_NUM_BASE) return 0;
    return (x < 0 ? delay_sync : xk[x][6]) < 0.5f;
}
static float dly_ms(float note)
{
    static const float nt[5] = {1.0f, 0.75f, 0.5f, 1.0f / 3.0f, 0.25f};
    int n = (int)(note + 0.5f);
    float t = (float)tap_beat * nt[n < 0 || n > 4 ? 1 : n];
    return t < 20.0f ? 20.0f : t > 2000.0f ? 2000.0f : (float)(int)(t + 0.5f);
}
__attribute__((noipa)) static void dly_sync_poll(void)    /* every main-loop pass (noipa: tests call it) */
{
    if (dly_follows(-1)) { float t = dly_ms(delay_note); if (delay_time != t) delay_time = t; }
    for (int i = 6; i < 8; i++)
        if (dly_follows(i)) { float t = dly_ms(xk[i][5]); if (xk[i][4] != t) xk[i][4] = t; }
}
static void tempo_set(uint32_t beat, int show)             /* a beat in ms (100..2000): the delays on Tempo follow */
{
    tap_beat = beat;
    dly_hold = 0;
    fxmods_bpm = 60000.0f / (float)tap_beat;               /* v77: the modules' tempo */
    dly_sync_poll();
    if (!show) return;
    char msg[40], *o = put(msg, "Tempo ");
    o = fmt_u(o, 60000u / tap_beat); o = put(o, " BPM");
    if (dly_follows(-1)) { o = put(o, ", delay "); o = fmt_u(o, (uint32_t)delay_time); put(o, " ms"); }
    ui_message(msg, "");
}
__attribute__((noipa)) static void tap_tempo(uint32_t now)       /* noipa: tests call it */
{
    uint32_t d = now - tap_last;
    tap_last = now;
    if (d < 100u || d > 2000u) { tap_n = 0; return; }
    tap_iv[tap_n % 3] = d;
    tap_n++;
    int m = tap_n < 3 ? tap_n : 3;
    uint32_t sum = 0;
    for (int i = 0; i < m; i++) sum += tap_iv[i];
    tempo_set(sum / (uint32_t)m, 1);
}
static uint32_t fs_at;                                     /* the footswitch press's time (0: now) */
static int fs_lhold = -1, loop_prev;                       /* a looper footswitch held: its side (fs_input) */
static uint32_t fs_lhold_at;
__attribute__((noipa)) static int loop_do(int cmd)         /* a looper command (noipa: tests call it) */
{
    while (looper_poll(&LP, 0)) { }                      /* (a dropped overdub to put back; stopped, a layer to finish) */
    int count_in = cmd == LOOP_A && LP.state == LOOP_EMPTY && s_loop_sync > 0.5f && !dr_on;
    if (count_in) drums_set(1, 0);                         /* build 140: Sync, the drums stopped: a bar's count-in */
    uint32_t pm = irq_save();
    if (cmd == LOOP_A && LP.state == LOOP_EMPTY) {         /* build 140: Sync: the recording begins on the next bar */
        LP.bar = s_loop_sync > 0.5f && dr_on ? drums_bar_len(&DR) : 0u;
        LP.start_in = !LP.bar ? 0u : count_in ? LP.bar + 1u : drums_to_bar(&DR) + 1u;
    }
    int r = looper_cmd(&LP, cmd);
    irq_restore(pm);
    return r;
}
static void loop_hold(int a)                               /* a looper footswitch held */
{
    if (a == FS_LOOP_B) { if (loop_do(LOOP_CLEAR) >= 0) ui_message("Looper: cleared", ""); return; }
    if (loop_prev == LOOP_PLAY && LP.state == LOOP_DUB) loop_do(LOOP_UNDO);   /* (the press began an overdub: not that) */
    int r = loop_do(LOOP_UNDO);
    ui_message(r == 1 ? "Looper: undone" : r == 2 ? "Looper: redone" : r == 3 ? "Looper: dropped" : "Looper: nothing to undo", "");
}
/* job a (lab_fs's numbers) for footswitch side (-1: a MIDI button, build 123: no hold after it, no Per Preset) */
static void fs_do(int a, int side)
{
    if (a < 2) { ctl_preset_step(a ? 1 : -1, SRC_PEDAL); return; }
    if (a == 2 + (int)NBLOCKS) { ctl_tap(fs_at ? fs_at : main_ms, SRC_PEDAL); return; }
    if (a == FS_SCENE_PREV || a == FS_SCENE_NEXT) { ctl_scene_go(0, a == FS_SCENE_NEXT ? 1 : -1, SRC_PEDAL); return; }
    if (a >= FS_SCENE_1 && a < FS_SCENE_1 + SCENES) { ctl_scene(a - FS_SCENE_1, SRC_PEDAL); return; }
    if (a == FS_PP) {                                      /* build 117 (#57): a hold then maps it (fs_input) */
        if (side < 0) return;
        fsm_press(side);
        fs_lhold = side; fs_lhold_at = fs_at ? fs_at : main_ms;
        return;
    }
    if (a == FS_LOOP_A || a == FS_LOOP_B) {                /* v45: a hold then: undo / redo, clear (fs_input) */
        loop_prev = LP.state;
        loop_do(a == FS_LOOP_A ? LOOP_A : LOOP_B);
        if (side < 0) return;
        fs_lhold = side; fs_lhold_at = fs_at ? fs_at : main_ms;
        return;
    }
    int t = fs_target(a);                                  /* (build 115: a block job: its block, a copy's too) */
    if (t >= 0 && !inst_in(t)) { ui_message(ublk[t].name, ": not in this chain"); return; }   /* (build 116: nothing
                                                              to switch: no "on", no edited preset) */
    ctl_inst(t, -1, SRC_PEDAL);
}
__attribute__((noipa)) static void fs_action(int side) { fs_do(fs_job(side), side); }   /* noipa: tests call it */
