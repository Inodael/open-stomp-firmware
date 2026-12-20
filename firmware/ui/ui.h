/* Open Stomp on-device UI (layout: the "C" mockups, analysis/ui-redesign.md): a status bar on every page (preset,
 * DSP load, USB, battery); Home = the preset name in big type, the chain as 2 x 4 tiles with each block's setting,
 * the footswitch targets; one page per block (a header card that switches it on/off, then its controls); the preset
 * lists, the Name page and Settings. Colours come from a theme. Driven by the edit knob (turn / press); HOME goes back.
 * Hardware-independent: draws through lcd.h, takes input events, reads/writes parameters through
 * pointers. The desktop preview (harness/ui_preview.c) runs the same code. */
#pragma once
#include <stdint.h>

/* build 104: code that only the main loop runs and that needn't be fast (Settings, the USB command line) goes to the
 * resource area in flash and runs from there (app.ld), to leave ITCM for the code that must be fast. Never on anything
 * an interrupt can reach (tests/res_check.py), nor anything that runs while the flash is written. */
#if defined(__arm__) && !defined(OS_SIM)
#define UI_COLD __attribute__((section(".res.code"), noinline))
#define UI_OCRAM __attribute__((section(".ocram"), aligned(4)))   /* build 109: main-loop-only data, out of DTCM */
#else
#define UI_COLD
#define UI_OCRAM
#endif

enum ui_fmt { UI_TENTH, UI_PCT, UI_DB, UI_MS, UI_LIST, UI_HZ, UI_ONOFF, UI_ACTION, UI_Q, UI_LCUT, UI_HCUT, UI_CENT,
              UI_NUM, UI_SEMI, UI_PAN,     /* v77: a number (3 figures), semitones; build 83: -1..1, "L 40" / "C" / "R 40" */
              UI_DBH, UI_DBOFF,            /* build 92: dB to the half ("-2.5 dB"); whole dB, "Off" at min */
              UI_HEAD, UI_GO };            /* build 104 (Settings): a section heading (not a stop); a row that opens
                                              group (int)min (label(0): the value shown, or NULL) */
/* 0..1 as 0.0-10.0 | % | dB | ms | label(i) | Hz | On/Off | a button | a filter Q | Hz, "Off" at min | Hz, "Off" at max |
 * cents */
/* UI_ONOFF: a switch (0 / 1): a press flips it, no edit mode */
/* UI_ACTION: a button (Settings): label(0) = the text at its right; a press calls label(1), which does it and returns
 * a message to show (or NULL). v may be NULL. */
/* UI_HZ, UI_Q, UI_LCUT, UI_HCUT: step is a ratio per detent (v *= 1 + step), and the bar is logarithmic */
/* build 104: UI_LIST labels may carry a help line after a tab ("Lighten first\tAmp to Fitted Filter, ..."): lists and
 * rows show the part before it, a Settings list the part after it in its help bar. UI_ONOFF with a label: label(0) /
 * label(1) instead of Off / On. */

/* v77: the row whose list label is being asked for (a label function shared by many rows can tell which; build 104:
 * also a Settings action's or UI_GO row's) */
extern const struct ui_param *ui_label_p;
struct ui_param {
    const char *name;
    volatile float *v;
    float min, max, step;     /* step per knob detent */
    uint8_t fmt;
    uint8_t readonly;         /* UI_RO: shown, not editable (e.g. level set by the master knob); build 104, Settings:
                                 UI_DEP: belongs to the row above it (indented), dimmed while that one is 0 / Off;
                                 UI_DEPN: the same, dimmed while that one isn't 0;
                                 UI_MODEL (block pages): kept by the model, not the preset (the line under the dials
                                 says so) */
    const char *(*label)(int);  /* UI_LIST: name of entry i (value = index) */
};

#define UI_RO   1
#define UI_DEP  2
#define UI_DEPN 4
#define UI_MODEL 8
/* A response curve (EQ), drawn on the block's page between the header card and the controls (then 3 rows show), and
 * small on its Home tile. response: the response in dB at n frequencies (20 Hz..20 kHz). band: band i's handle (a
 * dot on the curve) at *hz, edited by the block's parameters p0..p1 (indices in its current list: the selected row's
 * band is highlighted); returns 0 after the last band. */
struct ui_curve {
    void (*response)(const float *hz, int n, float *db);
    int (*band)(int i, float *hz, uint8_t *p0, uint8_t *p1);
};
struct ui_block {
    const char *name;
    volatile float *on;       /* NULL: always on, no on/off row */
    const struct ui_param *params;
    uint8_t n;                /* 0 with on == NULL: a placeholder for a block not built yet */
    uint16_t color;
    const char *abbr;         /* name on the home page's chain tile (NULL: name) */
    /* optional: the parameters depend on a setting (e.g. the OD/FX type): returns them and their count, used
     * instead of params / n. The page redraws when the returned list changes. */
    const struct ui_param *(*variant)(uint8_t *n);
    const struct ui_curve *curve;   /* optional: a response curve (EQ) */
    uint8_t panel;            /* v52: a status panel under the header card (as the curve: then 3 rows show): UI_PANEL_* */
    uint8_t kind;             /* v58: 1 + the block it is a copy of (theme colour, module button); 0: itself */
    uint8_t icon;             /* #79: its icon on Home (UI_IC_*; 0: the eight's, by kind; none for the rest) */
};
/* #79: the blocks' icons (the chain view's tiles): the eight in blocks.h order, then the Wah and the Split */
enum { UI_IC_NONE, UI_IC_GATE, UI_IC_OD, UI_IC_AMP, UI_IC_CAB, UI_IC_EQ, UI_IC_MOD, UI_IC_DELAY, UI_IC_REV, UI_IC_WAH,
       UI_IC_SPLIT };
#define UI_MAXB 21               /* v58: blocks the UI can hold (the eight, then the extra copies; v60e: + the Wah;
                                    build 83: + the Split; build 139: + the second Amp and Cab) */
enum { UI_PANEL_NONE, UI_PANEL_LOOPER, UI_PANEL_DRUMS };   /* v52: drawn from ui_set_looper / ui_set_drums */

void ui_init(const struct ui_block *blocks, int n);   /* n <= UI_MAXB; the first 8 are the module buttons' blocks */
/* v58: the free chain. free: Home shows only the blocks at a position >= 0 (ui_set_chain), laid out by how many there
 * are (up to 4: 2 x 2 tiles with two lines each; 6: 3 x 2; 8: 4 x 2 as before; 12: 4 x 3, just the name on the block's
 * colour), then an Add tile while there are fewer than max: a press opens add as a list (a UI_LIST param of the block
 * kinds; picking sets *add->v, for the app to act on). Block pages end with "Remove from chain", which calls
 * remove(b) (after going back Home). A module button opens the first of its blocks in the chain; pressed again on
 * it, the next one (with one, on / off as before). free 0: the eight in a fixed chain, as before v58. */
/* build 83: the Split (split: its block, -1 none): Home shows it as one tile, its rows' blocks (row[b] 1: A, 2: B) not;
 * a press opens the Split view: row A's blocks above, row B's below, each with a "+" (ui_add_where 2, 3), the Split's
 * own page from its title, back to Home on the arrow left (or HOME). extra(b, &n): rows after a block page's own (Path,
 * Output), before "Remove from chain". */
struct ui_chain {
    uint8_t free, max; const struct ui_param *add; void (*remove)(int b);
    volatile float *row; int8_t split; const struct ui_param *(*extra)(int b, uint8_t *n);
};
void ui_set_chain_mode(const struct ui_chain *c);
void ui_select(int b);           /* v58: Home, with block b selected */
/* turn: detents (+ = clockwise); press / back: 1 = pressed once */
void ui_input(int turn, int press, int back);
/* Module button for block b (or -1 for a block that doesn't exist yet, name for the message):
 * opens that block's page; pressed again on its page, switches the block on/off. */
void ui_block_button(int b, const char *name);
/* A button for a page outside the chain (G-EQ: the global EQ page): opens it (HOME returns to Home, or to Settings
 * if it was pressed there); pressed again on its page, switches it on / off. With prefs.module_toggle it just
 * switches it on / off. */
void ui_page_button(const struct ui_block *b);
/* v52: a button pair for a page outside the chain (the Looper, the Drums): elsewhere it opens the page (HOME: Home),
 * and with start also switches it on if it is off (v52; v54: start 0 = just the page); on its page it switches it on /
 * off. While another screen has the display or a name is being typed, it only switches it. */
void ui_page_chord(const struct ui_block *b, int start);
/* v52b: 1 while b's page shows (or a list opened from it; also under another screen such as the tuner) */
int ui_on_page(const struct ui_block *b);
/* v55 (MIDI learn): the control selected now: a block's (or a page's) parameter row or its On / Off card, a Settings
 * row, or the setting a list was opened for. Returns 1 and its value and a label ("Delay: Mix", <= 40 characters);
 * 0 when nothing is (Home, lists of presets, the Info page, a button). */
int ui_selected(volatile float **v, char *label);
/* build 117: a block's row (or its On / Off) found by its value: name "<block> <row>" (< 40), value as the page shows
 * it (< 24); 0: no block has it */
int ui_param_text(volatile float *v, char *name, char *value);
/* v55: a Settings group's rows changed (count, names): redraw, the selection kept in range */
void ui_settings_changed(void);
/* The start-up screen: the Open Stomp logo, "Open Stomp", and a line under it (e.g. the build). Drawn at once. */
void ui_splash(const char *line);
/* Redraw whatever changed (parameters may change from footswitches, knobs or USB). */
void ui_refresh(void);
/* Status bar data, about every 100 ms: DSP load (tenths of a percent; red from 90 %).
 * With ui_power(): "USB" while a computer is connected, the Bluetooth logo while a device is, a bolt while
 * charging, the battery. */
void ui_footer(int dsp_tenths);
struct ui_power {
    int pct;                  /* battery level 0..100, -1 not known yet */
    int mv;                   /* battery voltage */
    uint8_t vbus;             /* USB power present */
    uint8_t host;             /* a computer is connected (USB data) */
    uint8_t charging;
    uint8_t paused;           /* USB power, but not charging because a computer is connected */
    uint8_t bt;               /* v49: a device is connected over Bluetooth (MIDI / the Manager): the logo */
    uint8_t exp;              /* v60c: the expression pedal's slot: 0 none, 1 Volume, 2 Wah, 3 / 4 A / B mapped */
};
void ui_power(const struct ui_power *p);
/* Colour themes (all dark). block[i] = 0: block i keeps its own colour (ui_block.color). RGB565. */
struct ui_theme {
    const char *name;
    uint16_t bg, panel, sel, accent, text, dim, off, track;
    uint16_t block[8];
};
#define UI_THEMES 8
extern const struct ui_theme ui_themes[UI_THEMES];
void ui_set_theme(const struct ui_theme *t);   /* copied; the screen redraws */
/* Settings (SYS opens and closes it): a list of groups; press opens one, HOME goes back up (and closes Settings
 * from the list). A group with p == NULL is the Info page (ui_set_info), or with page set, that page (a block page
 * outside the chain, e.g. the global EQ; its On / Off shows in the list; HOME comes back here); a group of one
 * UI_ACTION is a button right in the list. Values are changed in place; the app saves them. */
struct ui_group {
    const char *name; const struct ui_param *p; uint8_t n; const struct ui_block *page;
    /* build 104: a help line per row, shown in a bar at the bottom for the selected row (NULL: no bar) */
    const char *const *help;
    /* build 104: p and page NULL: a page of lines (live: redrawn as they change), from line (NULL: the Info page's,
     * ui_set_info). line(-1, msg, 0) on a press, line(-2, msg, 0) on SAVE: msg (40 characters) a message, or "" */
    int (*line)(int i, char *label, char *value);
    /* build 104: a card on the Settings home: its icon (18 x 18, 2 bits a pixel; NULL: not a card), colour (its name:
     * on two lines if it needs them) and what the line under the cards says when it is selected */
    const uint8_t *icon; uint16_t color; const char *desc;
};
/* build 104: Settings starts on its home: the groups with an icon, as cards (3 a row, scrolling; or as a list: prefs.set_list).
 * A UI_GO row opens another group (HOME back to the row); a group with page opens that page. */
void ui_set_settings(const struct ui_group *g, int n);
void ui_settings_go(int g);
void ui_settings_go_rows(const struct ui_param *p);   /* build 122: open the group with these rows (Settings or the Preset page) */
const struct ui_param *ui_settings_rows(void);   /* build 122: the open group's rows (0: none, or not in Settings) */
void ui_settings_at(const struct ui_param *p, int pre, int row);   /* build 123: open those rows (pre: the Preset page) at row */
void ui_set_default_hook(int (*h)(const volatile float *v, float *def));   /* build 156: a control's default (1: has one) */
void ui_set_press_hook(int (*h)(void));   /* build 123: a press on a page's or Settings' row goes here first (1: taken) */
int ui_settings_editing(void);   /* build 124: a Settings row is being edited (its value turning) */
void ui_settings_up(void);       /* build 104: back to the group above (HOME's way) */      /* build 104: open group g (from a row's action: as a UI_GO row would) */
/* build 104: whether x is v's default (1), not (0) or unknown (-1): a dot by a changed Settings row, "Default" in a
 * Settings list */
void ui_set_defaults(int (*isdef)(volatile float *v, float x));
/* v59: the Preset page: one group (its rows), opened by the gear right of the preset name on Home; its title is the
 * preset's name, HOME goes back to Home. NULL: no gear. */
void ui_set_preset_page(const struct ui_group *g, int n);   /* build 122: n groups (0 the page; others: pages its rows open) */
/* v62: the menu (knob only): one group of rows, opened from Home (UI_KO_ICON / UI_KO_HOLD); titled "Menu", Back
 * goes to Home. NULL: none. */
void ui_set_menu(const struct ui_group *g);
int ui_at_home(void);            /* v62: Home shows (not a page, list, Settings or the menu) */
/* v59b: the Add list was opened from the "+" before the chain (0) or after it (1): where the block goes; build 83:
 * the Split view's "+" of row A (2) or B (3) */
int ui_add_where(void);
/* Info page: line i's label and value (each < 32 characters); returns its colour, or UI_INFO_END after the last. */
enum { UI_INFO_END, UI_INFO_TEXT, UI_INFO_DIM, UI_INFO_GOOD, UI_INFO_WARN, UI_INFO_USB };
void ui_set_info(int (*line)(int i, char *label, char *value));
/* Display and control preferences (Settings), copied; the screen redraws when they change. */
struct ui_prefs {
    uint8_t name_size;        /* the preset name on Home: 0 auto (largest that fits), 1 large, 2 medium */
    uint8_t tiles;            /* chain tiles show: 0 the block's setting, 1 On / Off, 2 nothing */
    uint8_t show_bar;         /* Home's footswitch bar */
    uint8_t show_dsp;         /* DSP load in the status bar */
    uint8_t battery;          /* 0 the % inside the icon (v60c), 1 icon, 2 %, 3 icon and % (as before v60c) */
    uint8_t msg_ticks;        /* how long messages stay, in refreshes (50 ms) */
    uint8_t accel;            /* fast turns while editing go further: 0 off, 1 normal, 2 high */
    uint8_t hold_move;        /* hold the edit knob on Home to move a block */
    uint8_t list_load;        /* preset list: 0 load on press, 1 load as you turn */
    uint8_t module_toggle;    /* module buttons: 0 open the block's page (again: on / off), 1 switch on / off */
    uint8_t wrap;             /* footswitches wrap from the last preset to the first */
    uint8_t fs[2];            /* left / right footswitch: 0 previous preset, 1 next preset, 2 + b block b on / off,
                                 then (NB = number of blocks) UI_FS_TAP: tap tempo, UI_FS_SCENE_PREV / _NEXT,
                                 UI_FS_SCENE_1 + 0..3: scene 1..4 (v42) */
    uint16_t bpm;             /* the tapped tempo (0: none yet), shown on a Tap tempo footswitch */
    uint8_t scene;            /* Home: the scene in use, 1..4 (0: don't show scenes) (v42) */
    uint8_t fs_mode;          /* the footswitch bar's tag: 1 Presets, 2 Scenes, 3 Stomp (0: none) (v43) */
    uint8_t list_hold;        /* list settings: 0 a press opens the list (a hold edits in place), 1 the other way (v43) */
    uint16_t fs_tag_bg;       /* v57: the mode tag on a rounded box of the footswitch lights' colour (0: plain, as before) */
    uint8_t edited_word;      /* v60g: 0 an accent "*" after the preset's name, 1 the word "Edited" / "edited" (as before) */
    uint8_t knob_only;        /* v62 (the Tiny Stomp: no HOME / SYS / SAVE): UI_KO_* bits (0: the buttons, as before) */
    uint8_t set_list;         /* build 104: the Settings home as a list (as before), not cards */
    uint8_t fs_blk[2];        /* build 115: a block job's block (instance + 1; 0: not a block job): its name, on / off */
    const char *fs_txt[2];    /* build 117 (#57): a Per Preset footswitch's text ("Hold to map", a step, the setting); 0:
                                 not one */
    const char *fs_st[2];     /* its state: the setting's value */
    uint8_t perf;             /* #79: Home is the Performance Home (the preset big, the chain as a strip that opens the
                                 chain view); 0: the chain view is Home (as before) */
    uint8_t names;            /* #79: the chain view's tiles show the blocks' names (as before); 0: their icons */
    uint8_t load_each;        /* #79: turning the hidden knob on the Performance Home loads every preset it passes; 0:
                                 it shows them and loads the one it rests on (PH_REST ui_refresh calls later) */
    uint8_t dials;            /* build 154: block pages show their sliding controls as dials, in one line; 0: sliders
                                 (as before) */
    uint8_t dial_pos;         /* build 154: 1: the dials at the bottom of the page; 0: at the top */
    uint8_t dbl_def;          /* build 156: two quick presses on a dial or slider set it to its default; 0: no (as before) */
};
#define UI_KO_ON    1         /* holding the knob is Back (Name page: Store / Delete letter / Back); hints say so */
#define UI_KO_ICON  2         /* Home: the menu icon (left of the gear) */
#define UI_KO_HOLD  4         /* Home: a hold opens the menu (on a block tile it still moves the block) */
#define UI_KO_BTNS  8         /* the Performance Home: Settings (SYS) and Save (SAVE) icons, top left */
/* v43: Home's scene boxes are a stop for the edit knob (after the preset name): press, then turn = scene, press or
 * HOME = done. go(c) switches to scene c (0..3). */
void ui_set_scene_go(void (*go)(int c));
/* v45: the looper, for the footswitch bar: state 0 empty, 1 recording, 2 playing, 3 overdubbing, 4 stopped; after_dub:
 * a recording goes on as an overdub; pos: where it plays, 0..255 of the loop; secs: recorded so far / the loop's length.
 * v52, for the Looper page: max: the longest loop (s); tenths: secs to 0.1 s */
/* build 140: state 5 = armed; peak: the loop's peaks (npeak of them, 0..255; NULL: none), peak_gen: they changed;
 * flags: 1 reverse, 2 half speed, 4 stopping */
struct ui_looper { uint8_t state, after_dub, pos; uint16_t secs, max, tenths; const uint8_t *peak; uint16_t npeak, peak_gen; uint8_t flags; };
void ui_set_looper(const struct ui_looper *l);
/* v51: the drum machine, for the status bar: run = playing; beat: the step playing is 1 the bar's first beat, 2 another
 * beat, 0 between; bpm its tempo. v52, for the Drums page's grid: pattern pat (steps of it, per_beat a beat), now: the
 * step playing; mark(pat, voice, step): 'X' accent, 'x' hit, 'o' ghost, '.' none (voices: kick, snare, hat, open hat,
 * rim); NULL: no grid */
#define UI_DRUM_VOICES 5
struct ui_drums {
    uint8_t run, beat; uint16_t bpm;
    uint8_t pat, steps, per_beat, now;
    char (*mark)(int pat, int voice, int step);
};
void ui_set_drums(const struct ui_drums *d);
#define UI_FS_TAP(nb)         (2 + (nb))
#define UI_FS_SCENE_PREV(nb)  (3 + (nb))
#define UI_FS_SCENE_NEXT(nb)  (4 + (nb))
#define UI_FS_SCENE_1(nb)     (5 + (nb))
#define UI_SCENES             4
#define UI_FS_LOOP_A(nb)      (UI_FS_SCENE_1(nb) + UI_SCENES)   /* v45: looper rec / play / dub */
#define UI_FS_LOOP_B(nb)      (UI_FS_LOOP_A(nb) + 1)            /* looper stop / play */
#define UI_SAVE_SCENE_FULL    (-30)    /* P->save: the scenes hold more changed values than a preset can store */
void ui_set_prefs(const struct ui_prefs *p);
/* the preset footswitch dir (-1 / +1) goes to, following the prefs (wrap), or -1 */
int ui_step_preset(int dir);
/* Chain order: pos[b] = position (0..n-1) of block b, kept a permutation by the app. Home draws the chain in
 * that order. As on stock: on Home, hold the edit knob to pick up the selected block, turn to move it, press
 * to place it (HOME puts it back). */
void ui_set_chain(volatile float *pos);
/* 1 while a hold of the edit knob means something (Home): the app then sends a short press on release
 * and ui_hold() after ~0.5 s held, instead of the press on the way down. */
int ui_wants_hold(void);
int ui_menu_home(void);       /* build 111: Home, where a double press opens the menu (knob only, the menu there) */
void ui_menu(void);           /* build 111: open the menu (a double press on Home) */
void ui_hold(void);
/* Presets: Home shows the current preset's name in big type; turned to (left of the chain) and pressed, it
 * opens the preset list (turn, press to load). SAVE opens the save list; choosing a slot there (press, or SAVE
 * again) opens the Name page: turn = letter, press = next letter, footswitches = move, SYS = delete a letter,
 * SAVE = store, HOME = back. */
struct ui_presets {
    int count;
    const char *(*name)(int i);   /* NULL: empty */
    int (*current)(void);         /* -1: none */
    int (*edited)(void);
    unsigned (*gen)(void);        /* changes whenever a preset is saved, renamed or deleted */
    int (*load)(int i);           /* 0 = ok */
    int (*save)(int i, const char *name);   /* 0 = ok; name never empty */
    int (*create)(int i, int free);         /* v59c: a new preset in the empty slot i (free: an empty free chain, else
                                               the fixed chain), every value at its default; 0 = ok. NULL: none */
    volatile float *vol;                    /* build 92: the preset's volume (dB): Home shows it by the name when it
                                               isn't 0 dB. NULL: never */
};
void ui_set_presets(const struct ui_presets *p);
void ui_home_button(void);       /* v56: straight to Home (Settings > Buttons > Home page) */
int ui_settings_group(int set);  /* v56: the Settings group open (-1: the list, or not in Settings); set >= 0: open that one */
void ui_sys_button(void);        /* SYS: the Name page's delete; otherwise opens / closes Settings */
void ui_save_button(void);
/* Footswitch (dir -1 left, +1 right): 1 if the UI used it (Name page cursor), else 0. */
int ui_footswitch(int dir);
/* A short message in the hint line (a then b), e.g. the preset a footswitch just loaded. */
void ui_message(const char *a, const char *b);
void ui_note(const char *a, const char *b, int scene);   /* as ui_message, but not over Home (it shows the preset / scene) */
/* "home:<sel>|preset", "<block>:<row>[:edit]" (also a Settings page such as "Global EQ:<row>"), "presets:<row>", "save:<row>", "name:<cursor>", "move:<position>",
 * "settings:<row>" (the group list), "settings:<group>.<row>[:edit]" or "settings:info" for status reports. */
const char *ui_state(void);

/* build 92 (#19): level meters (Settings > Display > Level meters). Each meter's level and peak-hold in tenths of a dB
 * (dBFS; -990: silence); the bars show -48 .. 0 dBFS, green, yellow from -12, red from -3. UI_MTR_B(b): block b's
 * input, + 1 its output. Home: a block's two in its tile (input, output), the preset's (UI_MTR_OUT) under its name; a
 * block's page: In and Out in its header card; a page whose rows are `rows`: row i's meter row_mtr[i] (-1: none) under
 * its bar (the Mixer). Redrawn when the bars' pixels change. */
enum { UI_MTR_IN, UI_MTR_OUT, UI_MTR_PLAY, UI_MTR_LOOP, UI_MTR_DRUMS, UI_MTR_B0 };
#define UI_MTR_B(b) (UI_MTR_B0 + 2 * (b))
#define UI_MTR_N    UI_MTR_B(UI_MAXB)
struct ui_meters {
    int16_t lv[UI_MTR_N], hold[UI_MTR_N];
    const struct ui_param *rows;
    const int8_t *row_mtr;
};
void ui_set_meters(const struct ui_meters *m);   /* read at each refresh; NULL: off (the screen as without them) */

/* Another screen takes the display (on = 1): the UI draws nothing, ignores input and buttons, keeps its state and
 * its messages; off = 1 -> 0 redraws the page it was on. */
void ui_suspend(int on);
int ui_suspended(void);
const struct ui_theme *ui_theme_now(void);
/* drawing helpers for such screens: a box with anti-aliased rounded corners on `out`; b..c by k / 16 (RGB565) */
void ui_rbox(int x, int y, int w, int h, int r, uint16_t c, uint16_t out);
uint16_t ui_mix(uint16_t b, uint16_t c, int k);
/* text helpers for them: s, or v in decimal, at o (0-terminated; returns the end); f to the nearest int; one hash step
 * (FNV-1a over v's four bytes: a part is redrawn when its hash changes) */
char *ui_put(char *o, const char *s);
char *ui_put_u(char *o, uint32_t v);
int ui_iround(float f);
uint32_t ui_hash(uint32_t h, uint32_t v);

/* ---- the tuner screen (ui/tuner_ui.c): full screen, drawn while the UI is suspended ---- */
struct ui_tuner {
    uint8_t valid, live;      /* a note to show; live = sounding now (else held: dimmed) */
    int16_t note;             /* MIDI note number (69 = A4) */
    float cents;              /* from that note */
    float hz;
    float a4;                 /* the reference pitch */
    uint8_t mute;             /* the output is muted (else the dry signal) */
};
void ui_tuner_open(void);                                   /* the next ui_tuner_draw draws everything */
/* One frame: what changed since the last one, and the strobe moved by the time since (ms: a clock in ms). Call it
 * ~30..60 times a second while the tuner shows (the strobe's motion is worked out from ms). */
void ui_tuner_draw(const struct ui_tuner *t, uint32_t ms);
