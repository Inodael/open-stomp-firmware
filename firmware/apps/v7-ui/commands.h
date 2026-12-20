/* The USB / Bluetooth command line: command() answers one line (USB "help" lists them). Included by main.c after
 * everything a command reads or sets; a feature's own commands are in its header (cc_usb: ccmap.h, chain_usb:
 * chain.h, btn_usb: buttons.h, fsl_usb: lights.h). */


/* build 131 (#70): a checksum (FNV-1a) of what fxinfo tells about every module, for fxlist's sum= */
static uint32_t fx_h(uint32_t h, uint32_t v) { for (int i = 0; i < 4; i++) { h ^= v >> (8 * i) & 255u; h *= 16777619u; } return h; }
static uint32_t fx_hs(uint32_t h, const char *t) { for (; t && *t; t++) { h ^= (uint8_t)*t; h *= 16777619u; } return fx_h(h, 0); }
static uint32_t fx_sum(void)
{
    uint32_t h = 2166136261u;
    int n = fxreg_count();
    h = fx_h(h, (uint32_t)n);
    for (int i = 0; i < n; i++) {
        const struct fxreg *g = fxreg_at(i);
        if (!g) continue;
        h = fx_h(h, g->num); h = fx_h(h, (uint32_t)g->val); h = fx_h(h, g->kind); h = fx_h(h, g->where);
        h = fx_h(h, g->flags); h = fx_h(h, g->version); h = fx_h(h, g->size); h = fx_h(h, g->cost);
        h = fx_hs(h, g->id); h = fx_hs(h, g->name); h = fx_hs(h, g->author); h = fx_h(h, g->nknobs);
        for (int k = 0; k < g->nknobs; k++) {
            const struct osfx_knob *kn = &g->knob[k];
            union { float f; uint32_t u; } lo = {kn->lo}, hi = {kn->hi}, df = {kn->def};
            char nm[17];
            int c = 0;
            for (; c < 16 && kn->name[c]; c++) nm[c] = kn->name[c];
            nm[c] = 0;
            h = fx_hs(h, nm); h = fx_h(h, lo.u); h = fx_h(h, hi.u); h = fx_h(h, df.u);
            h = fx_h(h, kn->unit); h = fx_h(h, kn->taper); h = fx_h(h, kn->nlabels);
            for (int j = 0; j < kn->nlabels; j++) h = fx_hs(h, fxreg_knob_label(g, k, j));
        }
    }
    return h;
}

UI_COLD static void command(const char *c)
{
    char buf[CMD_BUF], *o = buf;                          /* (long replies go out in pieces: ROOM) */
    /* v71b: a long line is sent in pieces, one line still: "help" (3074 bytes) ran past buf, and "settings" (2.4 KB,
     * and 16 more for each "(not saved yet)") did after a restore: over the stack. USB and Bluetooth join the pieces. */
#define ROOM() (o = out_room(buf, o))
    const char *r;
    float v;
    for (unsigned i = 0; i < NKEYS; i++)
        if ((r = word(c, keys[i].key)) && parse_float(r, &v)) {
            ctl_set((int)i, v, SRC_USB);
            o = put(o, "ok "); o = put(o, keys[i].key);
            goto done;
        }
    for (unsigned i = 0; i < NSKEYS; i++)
        if ((r = word(c, skeys[i].key)) && parse_float(r, &v)) {
            *skeys[i].v = v < skeys[i].lo ? skeys[i].lo : v > skeys[i].hi ? skeys[i].hi : v;
            o = put(o, "ok "); o = put(o, skeys[i].key); o = put(o, " (saved in 1 s)");
            goto done;
        }
    if ((r = word(c, "theme_color"))) {                   /* theme_color <role> <RRGGBB>: edits the custom theme */
        const char *q = r;
        while (*q == ' ') q++;
        int role = -1;
        for (int i = 0; i < TC_N && role < 0; i++) { const char *t; if ((t = word(q, tc_role[i]))) { role = i; q = t; } }
        while (*q == ' ') q++;
        if (*q == '#') q++;
        uint32_t v = 0; int nd = 0;
        for (; nd < 6 && ((*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'f') || (*q >= 'A' && *q <= 'F')); q++, nd++)
            v = v << 4 | (uint32_t)(*q <= '9' ? *q - '0' : (*q | 32) - 'a' + 10);
        if (role < 0 || nd != 6) { o = put(o, "err theme_color <bg|panel|sel|accent|text|dim|off|track|gate|od|amp|cab|eq|mod|delay|rev> <RRGGBB>"); goto done; }
        if ((int)(set_theme + 0.5f) != UI_THEMES) theme_copy();   /* start from the theme in use */
        tc[role] = (float)v;
        o = put(o, "ok theme_color "); o = put(o, tc_role[role]); o = put(o, " (Custom theme, saved in 1 s)");
        goto done;
    }
    if (word(c, "theme_copy")) { theme_copy(); o = put(o, "ok theme_copy: the theme in use is now Custom"); goto done; }
    if (word(c, "theme_colors")) {                        /* the theme in use, as theme_color takes them */
        uint16_t rr[TC_N];
        theme_roles(&theme_now, rr);
        o = put(o, "theme "); o = put(o, theme_now.name);
        for (int i = 0; i < TC_N; i++) {
            *o++ = ' '; o = put(o, tc_role[i]); *o++ = '=';
            if (i >= 8 && !rr[i]) { o = put(o, "default"); continue; }
            uint32_t v = c888(rr[i]);
            for (int k = 5; k >= 0; k--) *o++ = "0123456789ABCDEF"[(v >> (4 * k)) & 15u];
        }
        *o = 0;
        goto done;
    }
    if (word(c, "themes")) {                              /* the list: theme <n> selects */
        for (int i = 0; i <= UI_THEMES; i++) { *o++ = i ? ',' : ' '; o = fmt_u(o, (uint32_t)i); *o++ = '='; o = put(o, theme_label(i)); }
        *o = 0;
        goto done;
    }
    if (word(c, "settings")) {
        for (unsigned i = 0; i < NSKEYS; i++) {
            ROOM();
            o = put(o, i ? " " : "settings "); o = put(o, skeys[i].key); *o++ = '=';
            o = fmt_val(o, *skeys[i].v);                   /* (v57b: colours, up to 16777215: whole) */
            o = put(o, *skeys[i].v == set_saved[i] ? "" : " (not saved yet)");
        }
        goto done;
    }
    if ((r = word(c, "ui"))) {
        const char *a;
        int dir = (a = word(r + 1, "cw")) ? 1 : (a = word(r + 1, "ccw")) ? -1 : 0;
        float n;
        if (dir) rem_turn += dir * (parse_float(a, &n) ? (int)n : 1);   /* (no count: one step. Before, none: the
                                                              Manager's Screen page didn't turn, Manager issue #56) */
        else if (word(r + 1, "press")) rem_press = 1;
        else if (word(r + 1, "back")) rem_back = 1;
        else if (word(r + 1, "sys")) rem_sys = 1;
        else if (word(r + 1, "savebtn")) rem_save = 1;
        else if (word(r + 1, "geqbtn")) rem_geq = 1;
        else if (word(r + 1, "hold")) rem_hold = 1;
        else if (word(r + 1, "fsl")) rem_fs = -1;
        else if (word(r + 1, "fsr")) rem_fs = 1;
        else if (word(r + 1, "fsboth")) rem_fs = 2;                  /* both tapped (v43: the next mode) */
        else if (word(r + 1, "fshold")) rem_fs = 3;                  /* both held: the tuner */
        else { o = put(o, "? ui cw|ccw|press|back|hold|sys|savebtn|geqbtn|fsl|fsr|fsboth|fshold [n]"); goto done; }
        o = put(o, "ok ui");
        goto done;
    }
    if ((r = word(c, "tuner"))) {                        /* tuner on|off|toggle (v39) */
        const char *a = *r ? r + 1 : r;
        if (word(a, "on")) ctl_tuner(1, SRC_USB);
        else if (word(a, "off")) ctl_tuner(0, SRC_USB);
        else if (word(a, "toggle")) ctl_tuner(-1, SRC_USB);
        else { o = put(o, "? tuner on|off|toggle"); goto done; }
        o = put(o, "ok tuner");
        goto done;
    }
    if ((r = word(c, "block"))) {                        /* block <name or 1..8> on|off|toggle (v40) */
        const char *a = *r ? r + 1 : r, *q;
        int b = -1;
        for (unsigned i = 0; i < NBLOCKS && b < 0; i++) {
            char lo[12];
            int n = 0;
            for (const char *t = blocks[i].name; *t && n < 11; t++)    /* "OD/FX" -> "od/fx" */
                lo[n++] = *t >= 'A' && *t <= 'Z' ? (char)(*t + 32) : *t;
            lo[n] = 0;
            if (word(a, lo)) b = (int)i;
        }
        if (b < 0 && *a >= '1' && *a <= '8' && (a[1] == ' ' || !a[1])) b = *a - '1';
        q = a;
        while (*q && *q != ' ') q++;
        if (*q) q++;
        int on = word(q, "on") ? 1 : word(q, "off") ? 0 : word(q, "toggle") ? -1 : -2;
        if (b < 0 || on == -2) { o = put(o, "? block gate|od/fx|amp|cab|eq|mod|delay|reverb|1..8 on|off|toggle"); goto done; }
        ctl_block(b, on, SRC_USB);
        o = put(o, "ok block "); o = put(o, blocks[b].name); o = put(o, *blocks[b].on > 0.5f ? " on" : " off");
        goto done;
    }
    if (word(c, "tap")) { ctl_tap(main_ms, SRC_USB); o = put(o, "ok tap"); goto done; }   /* (v40) */
    if ((r = word(c, "ble"))) {                          /* ble at <AT command> | ble log (v47: bring-up) */
        const char *a = *r ? r + 1 : r, *t;
        if ((t = word(a, "at")) && *t) { ble_at(t + 1); o = put(o, ble_state() ? "ok ble at (then: ble log)" : "err ble: off"); }
        else if (word(a, "log")) { o = put(o, "ble log: "); o += ble_log(o, 400); }
        else if (word(a, "raw")) { o = put(o, "ble raw: "); o += ble_raw(o); }
        else if ((t = word(a, "rate"))) {                  /* v49c: the module's pace (until power-off) */
            float v = 0;
            if (*t && !parse_float(t + 1, &v)) { o = put(o, "err ble rate <300-11000>"); goto done; }
            o = put(o, "ok ble rate "); o = fmt_u(o, ble_rate(v > 0 ? (uint32_t)v : 0));
        } else if ((t = word(a, "burst"))) {               /* v49d: the burst after a pause (until power-off) */
            float v = 0;
            if (*t && !parse_float(t + 1, &v)) { o = put(o, "err ble burst <1-256>"); goto done; }
            o = put(o, "ok ble burst "); o = fmt_u(o, (uint32_t)ble_burst(v > 0 ? (int)v : 0));
        } else if ((t = word(a, "blast"))) {               /* v49c: n numbered 50-character lines (a loss test) */
            float v = 0;
            if (!*t || !parse_float(t + 1, &v) || v < 1 || v > 150) { o = put(o, "err ble blast <1-150>"); goto done; }
            for (int i = 0; i < (int)v; i++) {
                char l[64], *q = l;
                q = put(q, "blast "); if (i < 100) *q++ = '0'; if (i < 10) *q++ = '0'; q = fmt_u(q, (uint32_t)i);
                while (q < l + 48) { *q = (char)('a' + (q - l) % 26); q++; }
                q = put(q, "\r\n");
                out_write(l);
            }
            o = put(o, "ok ble blast");
        }
        else o = put(o, "? ble at <AT command> | ble log | ble raw | ble rate [bps] | ble burst [n] | ble blast <n>");
        goto done;
    }
    if ((r = word(c, "loop"))) {                         /* loop a|b|undo|clear (v45): the footswitches' jobs */
        const char *a = *r ? r + 1 : r, *w;
        if ((w = word(a, "half")) || (w = word(a, "rev"))) {   /* build 140: loop half|rev [on|off] (none: switch) */
            volatile float *v = word(a, "half") ? &s_loop_half : &s_loop_rev;
            const char *x = *w ? w + 1 : w;
            *v = word(x, "on") ? 1.0f : word(x, "off") ? 0.0f : *v > 0.5f ? 0.0f : 1.0f;
            prefs_apply();
            o = put(o, *v > 0.5f ? "ok loop on" : "ok loop off");
            goto done;
        }
        if (word(a, "wave")) {                             /* build 140: the waveform: 240 peaks, two hex digits each */
            o = put(o, "loopwave ");
            for (unsigned i = 0; i < sizeof loop_peak; i++) { *o++ = "0123456789abcdef"[loop_peak[i] >> 4]; *o++ = "0123456789abcdef"[loop_peak[i] & 15]; }
            *o = 0;
            goto done;
        }
        int cmd = word(a, "a") ? LOOP_A : word(a, "b") ? LOOP_B : word(a, "undo") ? LOOP_UNDO : word(a, "clear") ? LOOP_CLEAR
                : word(a, "redo") ? LOOP_REDO : 0;
        if (!cmd) { o = put(o, "? loop a|b|undo|redo|clear|half|rev|wave"); goto done; }
        int rr = loop_do(cmd);
        o = put(o, rr < 0 ? "ok loop (nothing to do)" : "ok loop");
        goto done;
    }
    if ((r = word(c, "drums"))) {                        /* drums on|off|toggle (v51); the rest: set dr_* */
        const char *a = *r ? r + 1 : r;
        int on = word(a, "on") ? 1 : word(a, "off") ? 0 : word(a, "toggle") ? !dr_on : -1;
        if (on < 0) { o = put(o, "? drums on|off|toggle"); goto done; }
        drums_set(on, 1);
        o = put(o, on ? "ok drums on" : "ok drums off");
        goto done;
    }
    if ((r = word(c, "fslight"))) {                      /* v56b: the footswitch lights' channels (lights.h) */
        o = fsl_usb(o, *r ? r + 1 : r);
        goto done;
    }
    if ((r = word(c, "btn"))) {                          /* v56: Settings > Buttons (buttons.h) */
        o = btn_usb(o, *r ? r + 1 : r);
        goto done;
    }
    if ((r = word(c, "cc"))) { o = cc_usb(buf, o, *r ? r + 1 : r); goto done; }   /* v55: the CC maps (ccmap.h) */
    if ((r = word(c, "fsmap"))) { o = fsm_usb(o, *r ? r + 1 : r); goto done; }   /* build 120: Per Preset (fsmap.h) */
    if ((r = word(c, "scene"))) {                        /* scene 1..4 | scene next|prev (v42) */
        const char *a = *r ? r + 1 : r;
        int sc = word(a, "next") ? ctl_scene_go(0, 1, SRC_USB) : word(a, "prev") ? ctl_scene_go(0, -1, SRC_USB)
               : *a >= '1' && *a <= '0' + SCENES && !a[1] ? ctl_scene(*a - '1', SRC_USB) : -2;
        if (sc == -2) { o = put(o, "? scene 1..4|next|prev"); goto done; }
        o = put(o, "ok scene "); o = fmt_u(o, (uint32_t)sc + 1);
        goto done;
    }
    if ((r = word(c, "events"))) {                       /* events on|off (v40): changes as "ev k=v" lines */
        const char *a = *r ? r + 1 : r;
        if (word(a, "on")) ctl_events = 1;
        else if (word(a, "off")) ctl_events = 0;
        else { o = put(o, "? events on|off"); goto done; }
        o = put(o, ctl_events ? "ok events on" : "ok events off");
        goto done;
    }
    /* upload <len> <crc32>, then <len> raw bytes (a slot image).
     * v67: datawrite <offset> <len> <crc32>, then <len> raw bytes: puts back the pedal's data (the Manager's data
     * backup), USB only. offset and len multiples of 4 KB, len <= 16 KB, wholly inside the data areas the flash driver
     * lets anything write (flash_writable: the tail and 0x00200000..0x00690000; never the boot program, the update
     * loader or the app). Each 4 KB sector that differs is erased, programmed and read back. After a write over the
     * settings sector they are no longer saved until the pedal restarts, so the old ones in RAM can't overwrite what
     * was put back (a preset or a slot written this way doesn't need a restart). */
    int dw = 0;
    if ((r = word(c, "loopread"))) {                      /* build 140: loopread <sample> <count 1-32768>: the loop as it
                                                             plays, int16 little-endian, base64 (USB) */
        float f0 = -1, fn = 0;
        while (*r == ' ') r++;
        if (!*r) {                                         /* loopread: "looplen <samples> <most samples> <state>" */
            static const char *const st[6] = {"empty", "rec", "play", "dub", "stop", "arm"};
            o = put(o, "looplen "); o = fmt_u(o, LP.len); *o++ = ' '; o = fmt_u(o, LP.cap); *o++ = ' ';
            o = put(o, st[LP.state % 6]);
            goto done;
        }
        if (parse_float(r, &f0)) { while (*r && *r != ' ') r++; parse_float(r, &fn); }
        uint32_t a = (uint32_t)f0, n = (uint32_t)fn, len = LP.len;
        if (out_ble || !len || LP.state == LOOP_REC || LP.state == LOOP_EMPTY || f0 < 0 || fn < 1 || n > 32768u
            || a >= len || n > len - a) { o = put(o, "err loopread <sample> <count 1-32768> (a loop, not recording)"); goto done; }
        o = put(o, "loopread "); o = fmt_u(o, a); *o++ = ' '; o = fmt_u(o, n); *o++ = ' '; *o = 0;
        out_write(buf);
        const uint8_t *src = (const uint8_t *)(looper_slot(&LP, LP.cur) + a);
        for (uint32_t at = 0; at < 2u * n; at += 1536u) b64_out(buf, src + at, 2u * n - at < 1536u ? 2u * n - at : 1536u);
        o = buf; *o = 0;
        goto done;
    }
    if ((r = word(c, "loopload"))) {                      /* build 140: loopload <samples>: empties the looper for a loop
                                                             that loopwrite sends; loopload done: it is the loop, stopped */
        const char *a = *r ? r + 1 : r;
        if (word(a, "done")) {
            uint32_t pm = irq_save();
            int e = loop_load_len ? looper_load(&LP, loop_load_len) : -1;
            irq_restore(pm);
            loop_load_len = 0; loop_peak_at = 0;
            o = put(o, e ? "err loopload done" : "ok loopload done");
            goto done;
        }
        float fl = 0;
        if (out_ble || !parse_float(a, &fl) || fl < (float)LOOP_MIN || fl > (float)LP.cap) {
            o = put(o, "err loopload <samples 4800-"); o = fmt_u(o, LP.cap); o = put(o, "> | loopload done (USB)");
            goto done;
        }
        while (looper_poll(&LP, 0)) { }
        uint32_t pm = irq_save();
        looper_empty(&LP);                                 /* (at once: what played stops) */
        irq_restore(pm);
        loop_load_len = (uint32_t)fl;
        o = put(o, "ok loopload "); o = fmt_u(o, loop_load_len);
        goto done;
    }
    if ((r = word(c, "loopwrite"))) {                     /* build 140: loopwrite <sample> <bytes> <crc32>, then the bytes */
        float fo = -1, fl = 0;
        uint32_t crc = 0;
        const char *q = r;
        while (*q == ' ') q++;
        if (parse_float(q, &fo)) { while (*q && *q != ' ') q++; while (*q == ' ') q++; parse_float(q, &fl); }
        while (*q && *q != ' ') q++;
        while (*q == ' ') q++;
        for (; *q >= '0' && *q <= '9'; q++) crc = crc * 10u + (uint32_t)(*q - '0');
        uint32_t at = (uint32_t)fo, len = (uint32_t)fl;
        if (out_ble || !loop_load_len || fo < 0 || !len || len & 1u || len > UPLOAD_MAX || at > loop_load_len
            || len / 2u > loop_load_len - at) { o = put(o, "err loopwrite <sample> <bytes> <crc32> (after loopload)"); goto done; }
        up.active = 1; up.ble = 0; up.len = len; up.got = 0; up.crc = crc; up.last_ms = 0; up.dw = 0; up.fx = 0;
        up.lw = at + 1u;
        o = put(o, "ready");
        goto done;
    }
    if ((r = word(c, "upload")) || (dw = 1, r = word(c, "datawrite"))) {
        float fl = 0, fo = 0;
        uint32_t crc = 0;
        const char *q = r;
        while (*q == ' ') q++;
        if (dw) { if (!parse_float(q, &fo)) fo = -1; while (*q && *q != ' ') q++; while (*q == ' ') q++; }
        if (!parse_float(q, &fl) || fo < 0) { o = put(o, dw ? "err datawrite <offset> <len> <crc32>" : "err upload <len> <crc32>"); goto done; }
        while (*q && *q != ' ') q++;
        while (*q == ' ') q++;
        for (; *q >= '0' && *q <= '9'; q++) crc = crc * 10u + (uint32_t)(*q - '0');
        while (*q == ' ') q++;
        int keep = !dw && word(q, "keep") != 0;            /* build 139: upload .. keep: the Amp / Cab keep their pick */
        uint32_t len = (uint32_t)fl, a = (uint32_t)fo;
        if (dw ? (out_ble || !flash_ok || (a | len) & 0xFFFu || !len || len > 0x4000u || !flash_writable(a, len))
               : (len < SLOT_HDR || len > UPLOAD_MAX)) { o = put(o, dw ? "err datawrite range" : "err upload size"); goto done; }
        up.active = 1; up.ble = out_ble; up.len = len; up.got = 0; up.crc = crc; up.last_ms = 0; up.dw = dw ? a + 1 : 0; up.fx = 0; up.lw = 0;
        up.keep = keep;
        o = put(o, "ready");
        goto done;
    }
    if ((r = word(c, "flash"))) {                        /* read-only: id, guard count, hex dump */
        uint32_t id = 0;
        int e = flash_ok ? flash_jedec_id(&id) : -1;
        o = put(o, "flash id "); o = fmt_hex(o, id); o = put(o, e ? " ERR" : "");
        o = put(o, " refused "); o = fmt_u(o, flash_refused());
        uint8_t sr[2];
        if (flash_ok && !flash_status(sr)) {
            o = put(o, " sr1 "); *o++ = "0123456789abcdef"[sr[0] >> 4]; *o++ = "0123456789abcdef"[sr[0] & 15];
            o = put(o, " sr2 "); *o++ = "0123456789abcdef"[sr[1] >> 4]; *o++ = "0123456789abcdef"[sr[1] & 15];
            *o = 0;
        }
        float fo = 0;
        if (flash_ok && parse_float(r, &fo)) {          /* flash <offset, decimal>: 16 bytes */
            uint8_t b[16];
            uint32_t off = (uint32_t)fo;
            if (!flash_read(off, b, 16)) {
                o = put(o, " @"); o = fmt_hex(o, off); *o++ = ':';
                for (int i = 0; i < 16; i++) { *o++ = ' '; *o++ = "0123456789abcdef"[b[i] >> 4]; *o++ = "0123456789abcdef"[b[i] & 15]; }
                *o = 0;
            }
        }
        goto done;
    }
    if (word(c, "mods")) {                                 /* v75: the effect modules: each slot's, the code pool */
        static const char *const ITCM_RO sn[FXH_SLOTS] = {"od", "od2", "od3", "mod", "mod2", "mod3", "delay", "delay2",
                                                          "delay3", "reverb", "reverb2"};
        static const char *const ITCM_RO st[4] = {"empty", "loading", "ready", "failed"};
        o = put(o, "mods sandbox="); o = put(o, fx_sandbox ? "off" : "on");
        o = put(o, " code="); o = fmt_u(o, fxmods_code_size() - fxmods_code_free()); *o++ = '/'; o = fmt_u(o, fxmods_code_size());
        o = put(o, " fails="); o = fmt_u(o, fxmods_fails);
        for (int i = 0; i < FXH_SLOTS; i++) {
            struct fxmods_info fi;
            fxmods_slot(i, &fi);
            if (fi.state == FXH_EMPTY && !fi.loads) continue;
            ROOM();
            *o++ = ' '; o = put(o, sn[i]); *o++ = '='; o = put(o, st[fi.state & 3]);
            if (fi.name[0]) { *o++ = ':'; for (const char *q = fi.name; *q; q++) *o++ = *q == ' ' ? '_' : *q; }
            *o++ = ','; o = fmt_u(o, fi.code); *o++ = ','; o = fmt_u(o, fi.ram); o = put(o, ",loads="); o = fmt_u(o, fi.loads);
            if (fi.state == FXH_FAILED) {
                o = put(o, ",why="); o = fmt_u(o, (uint32_t)fi.why);
                o = put(o, ",pc="); o = fmt_hex(o, fi.pc); o = put(o, ",cfsr="); o = fmt_hex(o, fi.cfsr);
                o = put(o, ",addr="); o = fmt_hex(o, fi.addr);
            }
        }
        goto done;
    }
    if (word(c, "fxlist")) {                               /* v77: the modules the pedal knows (fxinfo: each one) */
        o = put(o, "fxlist n="); o = fmt_u(o, (uint32_t)fxreg_count());
        o = put(o, " store="); o = fmt_u(o, (uint32_t)fxstore_used()); *o++ = '/'; o = fmt_u(o, FXSTORE_PLACES);
        o = put(o, " max="); o = fmt_u(o, FXSTORE_FILE_MAX);
        o = put(o, " format="); o = fmt_u(o, OSFX_FORMAT); o = put(o, " abi="); o = fmt_u(o, OSFX_ABI);
        o = put(o, " sum="); o = fmt_u(o, fx_sum());       /* build 131: the Manager keeps a list with the same sum */
        goto done;
    }
    if ((r = word(c, "fxinfo"))) {
        uint32_t i = 0;
        const char *q = r;
        while (*q == ' ') q++;
        const struct fxreg *g = *q >= '0' && *q <= '9' ? (q = parse_u(q, &i), fxreg_at((int)i)) : 0;
        if (!g) { o = put(o, "err fxinfo <i>"); goto done; }
        static const char *const ITCM_RO wh[4] = {"factory", "installed", "hidden", "replaced"};
        o = put(o, "fxinfo i="); o = fmt_u(o, i);
        o = put(o, " num="); o = fmt_u(o, g->num); o = put(o, " val="); o = fmt_u(o, (uint32_t)g->val);
        o = put(o, " kind="); o = fmt_u(o, g->kind); o = put(o, " flags="); o = fmt_u(o, g->flags);
        o = put(o, " ver="); o = fmt_u(o, g->version); o = put(o, " where="); o = put(o, wh[g->where & 3]);
        o = put(o, " size="); o = fmt_u(o, g->size); o = put(o, " cost="); o = fmt_u(o, g->cost);
        o = put(o, " id="); o = put_pct(o, g->id); o = put(o, " name="); o = put_pct(o, g->name);
        o = put(o, " author="); o = put_pct(o, g->author);
        o = put(o, " knobs="); o = fmt_u(o, g->nknobs);
        for (int k = 0; k < g->nknobs; k++) {
            const struct osfx_knob *kn = &g->knob[k];
            ROOM();
            o = put(o, " k"); o = fmt_u(o, (uint32_t)k); *o++ = '='; o = put_pct(o, kn->name);
            *o++ = ','; o = fmt_val(o, kn->lo); *o++ = ','; o = fmt_val(o, kn->hi);
            *o++ = ','; o = fmt_val(o, kn->def);
            *o++ = ','; o = fmt_u(o, kn->unit); *o++ = ','; o = fmt_u(o, kn->taper); *o++ = ',';
            for (int j = 0; j < kn->nlabels; j++) { ROOM(); if (j) *o++ = ';'; o = put_pct(o, fxreg_knob_label(g, k, j)); }
        }
        goto done;
    }
    if ((r = word(c, "fxput"))) {                          /* v77: install a module: fxput <len> <crc32>, then the file */
        uint32_t len = 0, crc = 0;
        const char *q = r;
        while (*q == ' ') q++;
        q = parse_u(q, &len);
        while (*q == ' ') q++;
        if (!(*q >= '0' && *q <= '9')) { o = put(o, "err fxput <len> <crc32>"); goto done; }
        parse_u(q, &crc);
        if (out_ble || !flash_ok || len < sizeof(struct osfx_header) || len > FXSTORE_FILE_MAX) { o = put(o, "err fxput size"); goto done; }
        up.active = 1; up.ble = 0; up.len = len; up.got = 0; up.crc = crc; up.last_ms = 0; up.dw = 0; up.fx = 1; up.lw = 0;
        o = put(o, "ready");
        goto done;
    }
    if ((r = word(c, "fxdel")) || (r = word(c, "fxrestore"))) {   /* v77: delete one (a factory one: hidden); show one
                                                                         hidden factory one again, or (no number) all */
        uint32_t num = 0;
        const char *q = r;
        while (*q == ' ') q++;
        int del = c[2] == 'd';
        if (del && !(*q >= '0' && *q <= '9')) { o = put(o, "err fxdel <num>"); goto done; }
        if (*q >= '0' && *q <= '9') parse_u(q, &num);
        const char *e = !flash_ok ? "no flash" : del ? fxstore_del(num) : fxstore_restore(num);
        fxmods_reload();
        o = put(o, e ? "err " : "ok "); o = put(o, del ? "fxdel" : "fxrestore");
        if (e) { *o++ = ' '; o = put(o, e); }
        goto done;
    }
    if (word(c, "report")) { o = report_usb(buf, o); goto done; }   /* build 104: Developer > Save a Report */
    if (word(c, "prof")) {                                 /* v59e: the dearest DSP block since the last 'prof', by block */
        uint32_t each[DSP_INST + 1], t = dsp_prof(each, 1);
        o = put(o, "prof worst="); o = fmt_fix(o, (int32_t)((uint64_t)t * 1000u / dsp_period), 1); *o++ = '%';
        for (int b = 0; b <= DSP_INST; b++) {
            if (!each[b]) continue;
            *o++ = ' '; o = put(o, b < DSP_INST ? chain_name[b] : "rest"); *o++ = '=';
            o = fmt_fix(o, (int32_t)((uint64_t)each[b] * 1000u / dsp_period), 1);
        }
        goto done;
    }
    if ((r = word(c, "chain"))) { o = chain_usb(o, r); goto done; }   /* v58: free chains (chain.h) */
    if (word(c, "presets")) {                              /* list: "NN name" or "NN (empty)" */
        presets_scan();
        for (int i = 0; i < PRESET_COUNT; i++) {
            char l[40], *q = l;
            q = fmt_u(q, (uint32_t)i + 1); *q++ = ' ';
            q = put(q, preset_used[i] ? preset_names[i] : "(empty)");
            put(q, "\r\n");
            out_write(l);
        }
        o = put(o, flash_ok ? "ok presets" : "err flash not ready");
        goto done;
    }
    /* preset N | preset_save N [name] | preset_name N name | preset_delete N | preset_new N [free|fixed] (build 138:
     * as pressing an empty preset in the pedal's list: every value at its default, a free chain with no blocks (the
     * default) or the fixed chain, named "Preset NN", saved and in use; one that isn't empty: err)
     * (a loop, not c[7]: Unicorn mis-runs the IT block GCC made of that, see tests/emu_flash.py) */
    static const struct { const char *w; char what; } pcmd[] = {
        {"preset", 'l'}, {"preset_save", 's'}, {"preset_name", 'n'}, {"preset_delete", 'd'}, {"preset_new", 'c'}};
    char what = 0;
    for (unsigned k = 0; k < 5 && !what; k++) if ((r = word(c, pcmd[k].w))) what = pcmd[k].what;
    if (what) {
        float fn = 0;
        if (!parse_float(r, &fn) || fn < 1 || fn > PRESET_COUNT) { o = put(o, "err preset 1..100"); goto done; }
        int i = (int)fn - 1, e;
        const char *nm = r;
        while (*nm == ' ') nm++;
        while (*nm && *nm != ' ') nm++;
        while (*nm == ' ') nm++;
        if (!flash_ok) { o = put(o, "err flash not ready"); goto done; }
        if (what == 'l') { e = p_load(i); if (!e) ctl_src_preset = SRC_USB; }
        else if (what == 'c') {
            if (preset_used[i]) { o = put(o, "err preset_new: not empty"); goto done; }
            e = p_create(i, !word(nm, "fixed"));
            if (!e) ctl_src_preset = SRC_USB;
        }
        else if (what == 's') e = p_save_named(i, nm);
        else if (what == 'd') {
            e = preset_delete(i);
            presets_scan();
            if (preset_cur == i) preset_cur = -1;
        } else {                                           /* rename: rewrite with the same values */
            if (!*nm) { o = put(o, "err preset_name N name"); goto done; }
            e = preset_read(i, &pbuf);
            if (!e) {
                int k = 0;
                for (; k < PRESET_NAME - 1 && nm[k]; k++) pbuf.name[k] = nm[k] >= 32 && nm[k] < 127 ? nm[k] : '?';
                pbuf.name[k] = 0;
                e = preset_write(i, &pbuf);
            }
            presets_scan();
        }
        if (e == SCENE_FULL) { o = put(o, "err preset: the scenes change too many values"); goto done; }
        if (e) { o = put(o, "err preset "); o = put(o, e < 0 ? "-" : ""); o = fmt_u(o, (uint32_t)(e < 0 ? -e : e)); goto done; }
        o = put(o, what == 'l' ? "ok loaded " : what == 's' ? "ok saved " : what == 'd' ? "ok deleted " : what == 'c' ? "ok created "
                                                                                                    : "ok renamed ");
        o = fmt_u(o, (uint32_t)i + 1);
        if (what != 'd') { *o++ = ' '; o = put(o, preset_names[i]); }
        goto done;
    }
    if ((r = word(c, "slots"))) {                        /* slots [ir] */
        struct picker *pk = word(r + (*r == ' '), "ir") ? &pk_ir : &pk_nam;
        scan_slots(pk);
        for (int i = 0; i < SLOT_COUNT; i++) { out_write(slot_label(pk, i)); out_write("\r\n"); }
        o = put(o, flash_ok ? "ok slots" : "err flash not ready");
        goto done;
    }
    /* build 139: slotname N [ir] <name>: a NAM / IR slot renamed in place (its first 4 KB sector only: the model and a
     * NAM slot's fitted filter stay, nothing reloads) */
    if ((r = word(c, "slotname"))) {
        static uint8_t sec[0x1000] __attribute__((section(".tuner.io")));
        float fn = 0;
        if (!parse_float(r, &fn) || fn < 1 || fn > SLOT_COUNT) { o = put(o, "err slotname 1..100 [ir] name"); goto done; }
        const char *q = r;
        while (*q == ' ') q++;
        while (*q && *q != ' ') q++;
        while (*q == ' ') q++;
        const char *a = word(q, "ir");
        struct picker *pk = a ? &pk_ir : &pk_nam;
        if (a) { q = a; while (*q == ' ') q++; }
        if (!*q) { o = put(o, "err slotname 1..100 [ir] name"); goto done; }
        if (!flash_ok) { o = put(o, "err flash not ready"); goto done; }
        audio_dsp_pause(0);
        int i = (int)fn - 1, e = slot_rename(pk->kind, i, q, sec);
        scan_slots(pk);
        if (e) { o = put(o, "err slotname "); o = put(o, e < 0 ? "-" : ""); o = fmt_u(o, (uint32_t)(e < 0 ? -e : e)); goto done; }
        o = put(o, "ok renamed "); o = put(o, pk->kind == SLOT_KIND_IR ? "ir " : "");
        o = put(o, slot_label(pk, i));
        goto done;
    }
    if ((r = word(c, "save")) || (r = word(c, "delete"))) {   /* save N (the last upload) [keep] | delete N [ir] */
        int del = c[0] == 'd';
        float fn = 0;
        if (!parse_float(r, &fn) || fn < 1 || fn > SLOT_COUNT) { o = put(o, "err slot 1..100"); goto done; }
        int i = (int)fn - 1;
        const char *q = r;
        while (*q == ' ') q++;
        while (*q && *q != ' ') q++;
        struct picker *pk = del ? (word(q + (*q == ' '), "ir") ? &pk_ir : &pk_nam) : last_upload;
        if (!flash_ok) { o = put(o, "err flash not ready"); goto done; }
        if (!del && !pk->usb_len) { o = put(o, "err nothing uploaded (oslink load first)"); goto done; }
        audio_dsp_pause(0);
        int e = del ? slot_delete(pk->kind, i) : slot_save(pk->kind, i, pk->usb_image, pk->usb_len + SLOT_HDR);
        scan_slots(pk);
        pk->slot_gen++;
        if (e) { o = put(o, del ? "err delete " : "err save "); o = put(o, e < 0 ? "-" : ""); o = fmt_u(o, (uint32_t)(e < 0 ? -e : e)); goto done; }
        o = put(o, del ? "ok deleted " : "ok saved "); o = put(o, pk->kind == SLOT_KIND_IR ? "ir " : "");
        o = put(o, slot_label(pk, i));
        if (!del && !word(q + (*q == ' '), "keep")) *pk->sel = (float)(M_SLOT0 + i);   /* (build 139: 'keep': not selected) */
        goto done;
    }
    if ((r = word(c, "perf"))) {                           /* perf | perf bench [n] (settings: fb_mem, dly_mem, lcd_dma, lcd_diff) */
        const char *a;
        float n = 20;
        if ((a = word(r + 1, "bench"))) { parse_float(a, &n); o = perf_bench(o, (int)n); goto done; }
        o = put(o, "ok perf "); o = perf_state(o);
        goto done;
    }
    /* v64: screen mirroring (tools/osscreen.py), USB only, read-only. 'fbsum': one checksum per 8-line band (30), so
     * the computer fetches only bands that changed; 'fb <band> <count>': those bands' pixels (RGB565, little-endian,
     * rows top to bottom) in base64, streamed: "fb <band> <count> <base64>". "fbsum off": no framebuffer; "fbsum
     * disabled": Settings > USB > Screen sharing is off (the default, v64b). */
    if (word(c, "fbsum")) {
        if (out_ble || !lcd_fb()) { o = put(o, "fbsum off"); goto done; }
        if (s_screen_share < 0.5f) { o = put(o, "fbsum disabled"); goto done; }
        o = put(o, "fbsum");
        for (int b = 0; b < LCD_H / LCD_BAND; b++) { *o++ = ' '; o = fmt_hex(o, lcd_band_sum(b)); }
        goto done;
    }
    if ((r = word(c, "fb"))) {
        float fb0 = -1, fbn = 0;
        while (*r == ' ') r++;
        if (parse_float(r, &fb0)) { while (*r && *r != ' ') r++; parse_float(r, &fbn); }
        const volatile uint16_t *fb = lcd_fb();
        int b0 = (int)fb0, nb = (int)fbn;
        if (s_screen_share < 0.5f) { o = put(o, "err fb: Screen sharing is off"); goto done; }
        if (out_ble || !fb || b0 < 0 || nb < 1 || b0 + nb > LCD_H / LCD_BAND) { o = put(o, "err fb <band 0-29> <count>"); goto done; }
        o = put(o, "fb "); o = fmt_u(o, (uint32_t)b0); *o++ = ' '; o = fmt_u(o, (uint32_t)nb); *o++ = ' '; *o = 0;
        out_write(buf);
        const uint8_t *px = (const uint8_t *)(uintptr_t)(fb + b0 * LCD_BAND * LCD_W);   /* (RGB565 little-endian) */
        uint32_t total = (uint32_t)nb * LCD_BAND * LCD_W * 2u;
        for (uint32_t at = 0; at < total; at += 1536u)    /* 1536 bytes (a multiple of 3) -> 2048 characters */
            b64_out(buf, px + at, total - at < 1536u ? total - at : 1536u);
        o = buf; *o = 0;
        goto done;
    }
    /* v66: read-only flash, USB only, through the flash driver (the Manager's installer: backups of pedals on Open
     * Stomp, and finding which stored backup is this pedal's). Offsets from 0x60000000, decimal.
     *   flashread <offset> <length 1-65536>  -> "flashread <offset> <length> " then the bytes in base64, streamed in
     *                                           2048-character pieces (1536 bytes each) as 'fb'
     *   flashcrc <offset> <length 1-1048576> -> "flashcrc <offset> <length> <crc32, 8 hex digits>" */
    int fcrc = 0;
    if ((r = word(c, "flashread")) || (fcrc = 1, r = word(c, "flashcrc"))) {
        float f0 = -1, fn = 0;
        while (*r == ' ') r++;
        if (parse_float(r, &f0)) { while (*r && *r != ' ') r++; parse_float(r, &fn); }
        uint32_t a = (uint32_t)f0, n = (uint32_t)fn, max = fcrc ? 0x100000u : 0x10000u;
        if (out_ble || !flash_ok || f0 < 0 || fn < 1 || n > max || a >= 0x1000000u || n > 0x1000000u - a) {
            o = put(o, fcrc ? "err flashcrc <offset> <length 1-1048576>" : "err flashread <offset> <length 1-65536>");
            goto done;
        }
        static uint8_t fr[1536] OCRAM_BUF;
        o = put(o, fcrc ? "flashcrc " : "flashread "); o = fmt_u(o, a); *o++ = ' '; o = fmt_u(o, n); *o++ = ' '; *o = 0;
        if (!fcrc) out_write(buf);
        uint32_t crc = 0xFFFFFFFFu;
        for (uint32_t at = 0; at < n; at += sizeof fr) {
            uint32_t k = n - at < sizeof fr ? n - at : sizeof fr;
            if (flash_read(a + at, fr, k)) { o = put(buf, "err flashread: read failed"); goto done; }
            if (fcrc) crc = crc_more(crc, fr, k); else b64_out(buf, fr, k);
        }
        if (fcrc) { o = fmt_hex(o, ~crc); goto done; }
        o = buf; *o = 0;
        goto done;
    }
    if ((r = word(c, "crashtest"))) {                     /* build 93: test the crash / hang screens on purpose. hang:
                                                             the main loop stops (the hang watch shows and saves it
                                                             after 2 s); fault: an undefined instruction (the fault handler) */
        const char *a = *r ? r + 1 : r;
        if (word(a, "hang")) { out_write("ok crashtest hang\r\n"); for (;;) { } }
        if (word(a, "fault")) { out_write("ok crashtest fault\r\n"); __builtin_trap(); }
        o = put(o, "err crashtest hang|fault");
        goto done;
    }
    /* #98 Normalize (levels.h): normalize: each Amp's ("amp1 file=+8.4 normalize=+1.5 learning=- crc=..."; learning: its
     * percent while Learn Normalize runs); normalize 1|2 learn|stop|<dB>: start Learn Normalize on that Amp, stop it,
     * or set its model's Normalize (-24..24; 0: the file's level; used at once, saved once it rests 1 s, as the knob) */
    if ((r = word(c, "normalize"))) {
        float fa = 0, db = 0;
        if (parse_float(r, &fa)) {
            int e = (int)fa - 1;
            const char *q = r;
            while (*q == ' ') q++;
            while (*q && *q != ' ') q++;
            while (*q == ' ') q++;
            if (e < 0 || e > 1 || !*q) { o = put(o, "err normalize [1|2 learn|stop|<dB>]"); goto done; }
            if (word(q, "stop")) { if (lv_eng == e) lv_stop(); o = put(o, "ok normalize stopped"); goto done; }
            if (word(q, "learn")) {
                const char *why = lv_start(e);
                o = why ? put(put(o, "err normalize "), why) : put(o, "ok normalize learning");
                goto done;
            }
            if (!parse_float(q + (*q == '+'), &db)) { o = put(o, "err normalize [1|2 learn|stop|<dB>]"); goto done; }
            if (!amp_crc[e]) { o = put(o, "err normalize No model loaded"); goto done; }
            amp_nz[e] = nz_clamp(db);                      /* (lv_poll: as turned on the pedal) */
            lv_poll();
            o = put(o, "ok normalize");
            goto done;
        }
        for (int e = 0; e < 2; e++) {
            if (e) *o++ = ' ';
            o = put(fmt_u(put(o, "amp"), (uint32_t)e + 1), " file=");
            o = fmt_fix(o, (int32_t)(amp_file_db[e] * 10.0f + (amp_file_db[e] < 0 ? -0.5f : 0.5f)), 1);
            o = put(o, " normalize=");
            o = fmt_fix(o, (int32_t)(amp_nz[e] * 10.0f + (amp_nz[e] < 0 ? -0.5f : 0.5f)), 1);
            o = put(o, " learning=");
            if (lv_eng == e) o = fmt_u(o, lv_pct()); else *o++ = '-';
            o = fmt_u(put(o, " crc="), amp_crc[e]);
        }
        goto done;
    }
    if ((r = word(c, "restest"))) { o = restest_usb(o, *r ? r + 1 : r); goto done; }   /* build 105 (settings.h) */
    if (word(c, "version")) {                             /* v63: ok version <MAJOR.MINOR.PATCH> build <n> model=<n> */
        o = put(o, "ok version " FW_VERSION " build "); o = fmt_u(o, FW_BUILD);
        o = put(o, " model="); o = fmt_u(o, (uint32_t)hw_model);
        goto done;
    }
    if (word(c, "help")) {
        o = put(o, "params:");
        for (unsigned i = 0; i < NKEYS; i++) { ROOM(); *o++ = ' '; o = put(o, keys[i].key); }
        out_write(buf); o = buf;                           /* (the usage text below: the whole of buf) */
        o = put(o, " <v> | chain [gate,drive,...] | ui cw|ccw|press|back|hold|sys|savebtn|geqbtn|fsl|fsr|fsboth|fshold [n] | upload <len> <crc32> | slots [ir] | save <1-100> | delete <1-100> [ir] | presets | preset N | preset_save N [name] | preset_name N name | preset_delete N | settings | charge_usb 0|1 | themes | theme <n> | theme_color <role> <RRGGBB> | theme_copy | theme_colors | perf | perf bench [n] | fb_mem 0-3 | dly_mem 0-3 | lcd_dma 0|1 | lcd_diff 0|1 | tuner on|off|toggle | block <name|1-8> on|off|toggle | fsmap [set l|r <key> <1st> <2nd> | clear l|r] | tap | events on|off | scene 1-4|next|prev | loop a|b|undo|redo|clear|half|rev|wave | loopread <sample> <count> | loopload <samples>|done | loopwrite <sample> <bytes> <crc32> | ble at <cmd>|log|raw|rate [bps]|blast <n> | version | fbsum | fb <band> <count> | flashread <offset> <length> | flashcrc <offset> <length> | crashtest hang|fault | restest [n] [nofix|read] | normalize [1|2 learn|stop|<dB>] | datawrite <offset> <len> <crc32>");
        goto done;
    }
    o = put(o, "? "); o = put(o, c);
done:
    put(o, "\r\n");
    out_write(buf);
#undef ROOM
}
