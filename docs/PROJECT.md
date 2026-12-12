# Open Stomp: development log

This is the public development log of Open Stomp, trimmed from the maintainers' working notes: unit
identifiers, private files and the manufacturer's firmware are left out. Dates and build numbers are
as they happened.

Work on modifying the firmware of the **SORAN Dual Stomp Lite** (model JME-02, reports "JME-01" over
USB; FCC ID 2BST7-JME02; maker Ji You Technology Co., Ltd). Related work: the open-source editor
Open Stomp Manager and its library open-stomp-lib.

---

## Status (2026-12-06)
- Test unit is the **Dual Stomp Lite** (the backup is from this unit). Goal: fully custom firmware
  from source, with stock always one flash away.
- **Boot program decompiled** (`analysis/boot/README.md`): the both-footswitch update-mode check is
  in the never-updated first stage, before any app runs; it copies 0x3F000 bytes from 0x60040000 to
  ITCM 0x0 and jumps. HAB is open (IVT CSF = 0).
- **Linux flasher** `tools/stompflash.py` (hidraw, no deps): `check` / `info` / `flash`. The check
  replays the exact HID reports through a model of m_dfu against the backup and runs the brick
  checks on the predicted flash. `tests/test_gate.py` proves it refuses 9 kinds of bad file.
  `info` tested on the pedal 2026-12-06: the hidraw report path works, and the reply carries the
  version sector at byte 3.
- **First Linux flash, 2026-12-06: the stock V1.1.1 file, 83 s, no errors.** The pedal booted
  normally. Full 16 MB read-back (`fwread` dump, 123 s) is **byte-identical to the simulator's
  prediction**, apart from 247 bytes of m_dfu RAM in the version page, now modelled and masked. Preset
  names survived; user NAM/IR slots reset, as predicted. The flasher, report format and m_dfu model
  are now verified on hardware.
- Learned from the read-back: m_dfu programs whole 256-byte pages, so its 9-byte version write
  stores a full page of its RAM (version + USB descriptors; manufacturer string now "SORAN", was "XXX").
- **Correction (2026-12-06):** the `info` reply does NOT show update history. At startup m_dfu
  (`FUN_0000cdee`) reads 8 bytes at `0x6003E000`; if any byte is not an ASCII digit it substitutes
  its built-in `20201210` and **rewrites the version page** (`FUN_0000ce3c`). Every update writes
  `V1.1.0.x`, so the next update-mode entry turns it back into `20201210`. Whether the 11-19
  charge-on-usb build was ever flashed is unknown, and moot: the stock flash replaced it.

## Boot selector + custom firmware (2026-12-06)
- Layout: selector at `0x60040000` (≤16 KB), custom app at `0x60044000` (≤0x3C000, header in vector
  words 7–9: "OSFW", size, CRC), stock app relocated to `0x60080000` (jme3 slot) (0x3F000 bytes, CRC in the
  selector's config at +0x40). Power-on: **SYS held → custom**, both footswitches → update mode
  (boot program), nothing → stock. The selector refuses to boot stock if the staged loader !=
  installed loader. Error blinks on both footswitch lights: 2 custom bad, 3 stock copy bad,
  4 staged loader mismatch (go to update mode), 5 fault.
- Feasibility analysis: `analysis/selector-checks.md`. Source: `firmware/` (nix flake, `make`).
- `tools/mkupdate.py install|dev|selftest`. selftest rebuilds the official file byte-identically.
  `dev` updates are 0x60040000..0x60080000 only (~2 s) and need `--backup` = a read-back of a
  pedal that has an install.
- The gate replays the selector's checks on the predicted flash. `tests/emu_selector.py` runs the
  real selector binary in Unicorn (stock path: ITCM == stock app, entry 0x30619; SYS: custom; three
  corruption cases refused). `tests/emu_app.py` checks v0 only writes the two light bits. The
  emulator caught a CRC bug before anything was flashed.
- **First install (selector v1, stock copy at 0x60EE0000), flashed 2026-12-06:** a normal boot gave
  error 5 (fault). Cause: the boot block (FCFB) declares a **4 MB** flash (`sflashA1Size =
  0x400000`), so before the stock app widens FlexSPI to 16 MB, reads past `0x60400000` bus-fault.
  **SYS held booted v0 correctly** (lights alternate): the first custom code on the pedal.
- Fix (selector v2): the stock copy now goes into the unused jme3 slot `0x60080000`. The gate checks
  every selector read is inside the FCFB window, and the emulator maps only that window (it
  reproduces the v1 fault). The faulting v1 install file was kept.
- Lesson: custom apps that need flash above 4 MB must reconfigure FlexSPI first.
- **Selector v2 install flashed 2026-12-06 (82 s): normal boot runs stock (checked on the pedal); SYS runs
  v0.** The read-back (kept as the
  baseline for dev updates) matches the prediction exactly, apart from the harmless leftover v1
  stock copy at `0x60EE0000`.
- **Display works on hardware (2026-12-06):** v1-display (after the SEMC window fix) shows text,
  correct RGB colour bars, live footswitch state and uptime. The update-mode device is now user-accessible
  through a udev rule (a group, mode 0660), so no setfacl is needed.
- **Selector v2 broke stock audio (found 2026-12-06):** every preset silent (tuner bypass worked).
  v2 put the stock copy at 0x60080000 and **erased 0x600BF000..0x60140000**, assuming the jme3 slot
  was unused because no code constant pointed there. But 0x600C0000..0x60140000 holds float DSP
  tables that the stock app reaches through data pointer tables. The gate's diff report did show the
  range; nothing enforced it. There is no 64 KB of free flash anywhere in the first 4 MB.
- **Selector v3 (current design):** the stock app stays in place. Its reset vector is redirected
  to a 596-byte stub in its own zero padding (image 0x3E000, flash 0x6007E000, inside the
  boot-copy window). SYS → custom app from the jme3 code slot (0x60080000..0x600AF162, max 0x2F000);
  otherwise a trampoline at ITCM 0x3F800 re-zeroes the padding, restores the vector and enters
  stock, so ITCM is byte-identical to a normal boot (emulator-verified). **The gate now enforces
  that every byte outside {vector, stub, custom slot, user slots} equals the official image.**
- **v3 install flashed 2026-12-06 (83 s): stock audio works on factory presets, SYS boots v1-display**
  (checked on the pedal). The read-back matches the prediction exactly (only the old v1 leftover at
  0x60EE0000 differs, which nothing reads); it is now the baseline read-back.
- **Audio v2 (input meters) built, not flashed:** `firmware/drivers/audio.c` + `apps/v2-meters`;
  findings in `analysis/audio.md`. Emulator: all 35 audio registers equal the stock snapshot.
- **v6 (USB serial status/commands), built 2026-12-06, not flashed yet:** TinyUSB (MIT, vendored) CDC-ACM
  as 1209:0001 (pid.codes test ID). USB1 0x402E0000 / IRQ 113 / USBPHY1, bring-up mirrors m_dfu
  (CCGR6, REG_3P0 0x1701, PLL_USB1 EN_USB_CLKS, PHY reset/PWD, TX 0x6060C, charger detect off);
  `firmware/usb/`. Status line every 200 ms; commands drive/tone/mix/level/bypass/help.
  Host: `tools/oslink.py watch|once|send`. A udev rule gives users access to the tty.
- **Model storage (2026-12-06, built + emulator-tested, NOT on hardware yet):** flash driver mirroring
  stock (stock LUT, 60 MHz, 16 MB, SDK transfer sequence) with a write guard limited to the free tail;
  10 NAM (16 KB) + 10 IR (32 KB) slots; USB `upload`/`save N`/`delete N`/`slots`/`flash`; Model list =
  slots, built-ins, USB. `tests/emu_flash.py` (36 checks). Plan and details: `analysis/flash-write.md`.
  Next: the read-only hardware step.
- **Storage on hardware (2026-12-06):** v9b flashed (adds a read-only SR1/SR2 readout). Chip 5E4018, unprotected.
  First save (slot 10, a NAM capture) works, plays, survives power-cycle. Full stock read-back vs simulated
  flash: the only differences are 8146 bytes in 0xF04000..0xF06000 = exactly the slot image. Baseline advanced to that
  read-back (the old one kept). The stock app's live FlexSPI settings were captured for reference.
- **v11-v13 (flashed 2026-12-06):** Cab (IR convolution), anti-aliased UI with 8 condensed tiles, then EQ / Mod (chorus) /
  Reverb (`dsp/os_fx.h`). Emulator estimate with everything on: ~85% DSP (not yet measured on hardware).
- **v14 presets (built 2026-12-06, not flashed yet):** 20 presets, 4 KB each at
  0xF60000 (room kept for 64, to 0xFA0000), plus a "last used" append log at 0xF58000 (4-byte records, one erase per
  1024). Every parameter of `keys[]` is stored BY NAME ("OSPR" v1, crc), so adding/removing parameters keeps old presets
  working (missing = power-on default, unknown = ignored); values are clamped on load. The master level is not
  part of a preset. UI: SYS = preset list (press loads), SAVE = save list (press or SAVE again stores; name follows the
  current preset, else "Preset NN"); Home's title = "NN Name", "*" when edited. Footswitches: previous / next saved
  preset (skip empty, wrap; edits dropped; name shown in the hint; lights blink off on a press). Drive/Delay are
  now switched only from their module buttons. Power-on loads the last used preset
  (without writing the log). USB: `presets`, `preset N`, `preset_save N [name]`, `preset_name N name`,
  `preset_delete N`, `ui sys|savebtn|fsl|fsr`; status line has `preset=` and `edited=`. `tests/emu_flash.py` section 7.
  **Unicorn quirk:** an IT block whose last instruction is condition-false right before a `bl` leaves stale IT state,
  so Unicorn skips the callee's first instruction(s). Real hardware is fine; restructure the C if a test hits it.
- **v14 flashed 2026-12-06.** **v15 module lights**: each module
  button lights while its block is on; pins and order from stock (analysis/selector-checks.md). `tests/emu_lcd.py
  --lights=Gate,OD/FX,Amp,Cab` checks which lights the app drives and that it drives no other GPIO1/GPIO3 pin.
- **v15 flashed 2026-12-06.** **v16 naming on the pedal**: SAVE > slot >
  Name page (23 cells; knob = letter from " A-Z a-z 0-9 -_.'&+/#()!", press = next, footswitches = cursor, SYS = delete
  letter, SAVE = store, HOME = back to the list; module buttons ignored). Renaming = save onto the same slot.
  Empty name -> "Preset NN". emu_flash drives the real UI code for it (ui_init/ui_set_presets via symbols).
- **v16 flashed 2026-12-06.** **v17 chain order**: `os_dsp.cpp` runs 8 stage
  functions in `dsp_params.order` (default = old fixed chain, verified BIT-IDENTICAL on the desktop harness, full chain).
  A new order switches at the bottom of a duck: input and output fade linearly to exactly 0 over 8 ms, the order
  changes, the input fades back, the output follows 2 blocks later (past drive's ~40-sample oversampler latency).
  `harness/chain_check` (click bound derived from the fade; tail-free swap converges to the new order). App: keys
  `pos_gate`..`pos_rev` (so presets carry the order; old presets = default), `chain_normalize()` each loop pass
  (stable sort by position, copy to the DSP with IRQs off), USB `chain [names]`. UI like stock: Home, hold the edit
  knob (0.5 s) = pick up the selected block, turn = move, press = place, HOME = cancel; on Home short presses count on
  release. Also fixed: `help` overflowed its 160-byte reply buffer (now 768); status buffer 1280; dsp_init now
  resets all smoothed state (a second dsp_init gives identical output). Unicorn IT quirk hit again (ui_state).
- **v17 flashed 2026-12-06.** **v18 big preset name**: Home header 70 px:
  "Preset NN  Edited" + level (14 px), the preset name in Barlow SemiBold 40 px (`font_big`, 26 KB) for reading from the
  floor; tiles 36 px high. The preset name is the leftmost stop when turning on Home (selected at power-on); press =
  preset list; while selected the panel shows where the L/R footswitches go. SYS is free (kept for a settings page);
  it only deletes a letter on the Name page.
- **v19 battery + charging + Settings (built 2026-12-07; flashed 2026-12-07, 2 s, no errors; hardware checks pending):** found that
  the boot program leaves the charge-enable pin GPIO2_15 high (= off), so the custom firmware never charged while on.
  v19 follows stock: battery from ADC1 IN2 through stock's table (`include/battery.h`, `analysis/battery.md`),
  charger on 3 s after USB power appears unless a computer is connected. SYS = Settings page: "Charge from
  computer" (default off; saved by name at 0xF59000, same format as a preset), plus battery %, V, USB power,
  computer, charging. Footer on every page: "USB" (computer), bolt (charging), level + battery icon. USB:
  `charge_usb 0|1`, `settings`; status line `bat= bat_mv= bat_adc= vbus= host= charging= paused= gpio2_20=`.
  emu_flash 99/99 (settings sector only, load/save, SYS page), emu_lcd PASS (GPIO2_15 allowed), emu_usb PASS,
  gate PASS. Hardware checks to do: analysis/battery.md "To confirm on hardware".
  **On hardware: always 100 % (bat_adc constant 238).** The ADC pins were still at their reset pad config (keeper
  on); stock sets pad 0xB0 itself (FUN_0000c996). **v19b** (flashed 2026-12-07, 2 s, no errors) does the same in
  adc_init. Details: analysis/battery.md.
  **v19b on hardware: battery reads right** (3.80 V = 35 % off charge). Charging adds ~0.13 V at once (35 % shows as
  65 %), so **v19c** holds the level while charging:
  up at most 1 %/min, never down; fresh average on charge start/stop; no rises for 2 min after. (Never flashed:
  folded into v19d.)
  **v19d** (flashed 2026-12-07, 2 s, no errors) = v19c + flicker fixes (seen on the pedal): Home with the
  preset name selected redrew the footswitch panel every 50 ms from power-on (the change check compared the
  selected block's values against copies only kept while a block is selected; an old bug); the footer cleared and
  redrew its right half every 100 ms; Settings cleared its power panel on every 10 mV. Now: only changed parts are
  drawn, never cleared first. `harness/build/ui_preview <dir> --flicker` counts pixels that blink within one
  update (put back, the old code gives 2141 / ~900 blinking pixels); all 10 cases 0.
- **v20 USB audio (built 2026-12-07, flashed 2026-12-07, 2 s, no errors):** stock's USB audio captured
  from the live pedal (`analysis/usb-audio.md`): UAC2, 48 kHz only, 2x2, 24-bit in
  32-bit slots, playback async + feedback, plus USB MIDI; its capture is the processed mono output on both channels.
  v20 matches that (MIDI later) next to the CDC serial port: TinyUSB audio class, transfers in the USB interrupt,
  FIFO-count feedback; recording taps the chain before the master level; USB playback is mixed into the outputs
  (scaled by the master level); the engine has left/right outputs now. `tests/emu_usb_audio.py` 26/26 (enumeration,
  controls, streaming both ways incl. 0.1 % clock drift); `tests/thumb_it.py` works around the Unicorn IT bug
  generically (it hit TinyUSB). All other tests pass; ARM DSP = desktop (-121 dB), DSP cost unchanged.
  **On hardware: enumerates (ALSA card "Open Stomp custom firmware"), then crashes** (screen frozen, footswitch lights
  flashing = fault handler), probably when the host opens the audio. **v20b** (flashed 2026-12-07): the fault handler now shows PC, LR, xPSR, CFSR, HFSR, MMFAR, BFAR, R0 and the
  exception number on screen (`app_fault_report`, weak in startup.c); unhandled IRQs go through it too.
  Result: lights flash, screen stays frozen (no report drawn); crashes only with USB plugged in (charging setting
  irrelevant); kernel log: enumeration + SET_CONFIGURATION OK, then every audio class request times out (-110).
  **v20c** (flashed 2026-12-07): the crash record (frame, CFSR,
  HFSR, BFAR, MMFAR, ICSR, active IRQs, USB audio state) is saved to flash 0xF5A000; a hang detector in the SAI1
  interrupt (no main-loop pass for 2 s) saves one too; the next start shows it until the edit knob is pressed.
  **Root cause (from v20c's saved record):** HardFault ← UsageFault UNALIGNED in thread mode, PC 0x5cfa =
  `tud_audio_get_req_entity_cb` (the sample-rate RANGE reply, Linux's first audio request): an unaligned `str.w` to
  the stack at 0x2003xxxx. **The boot program's MPU** (FUN_60004bf4) is NXP's layout for a 128 KB ITCM / 128 KB DTCM
  split: region 3 = 0..1 GB **Device**, regions 4/5 = ITCM/DTCM **128 KB** Normal, 6 = OCRAM 256 KB; region 1 =
  0x80000000 1 GB Device (SDRAM!), 2 = flash Normal. FlexRAM is 256 + 256 KB, so the upper halves of ITCM and DTCM
  (our stack, half of .bss, code above 128 KB) were Device memory, where any unaligned access faults. The emulator
  has no MPU, so every offline test passed. **Fix (v20d, flashed 2026-12-07):** startup.c
  `mpu_fix_tcm()` widens regions 4 and 5 to 256 KB (only if they are exactly as expected); `tests/emu_mpu.py` runs it
  against the boot's real values. Note for later: SDRAM is Device under this MPU (no unaligned access, no caching)
  until a region for it is changed.
  **v20d on hardware: USB audio works.** Same ALSA view as stock; recording a bass (20 s) is continuous and clean,
  L == R, levels like stock's; playback heard at the output; no underruns. Details: analysis/usb-audio.md.
- **v21 OD/FX types (built 2026-12-07, flashed 2026-12-07, 2 s, no errors):** the OD/FX block gets stock's
  nine Lite types (Red Comp, RS Comp, Yellow Dist, Boost RC/AC, Red Drive, Cruncher, Face Fuzz, ST Drive; stock's knob
  names) with our own DSP (`dsp/od_fx.h`), plus the original drive as type 0. Level-matched at noon (measured table),
  click-free type changes, stable at every knob corner, ~12 % CPU; UI: Type row + per-type knobs, scrolling block
  pages; presets carry the type and every type's knobs (PRESET_MAX 96). Details and numbers: `analysis/odfx.md`.
- **v22 framebuffer (built 2026-12-07, flashed 2026-12-07, 2 s, no errors):** redraws were visible
  (every change cleared its area to the background on the panel, then drew). Now the v7 UI draws into a screen copy
  in SDRAM (0x80000000, first use of SDRAM; checked with a pattern at start, else direct drawing as before) and
  `lcd_flush()` sends only the changed 8-line bands, merged, once per main-loop pass: each pixel goes from old to new
  directly. Status line `fb=1/0`. emu_lcd maps SDRAM and renders the panel from the flushes. SDRAM is Device memory
  under the boot MPU: aligned 16-bit accesses only.
- **v23 overload protection (built 2026-12-07, flashed 2026-12-07, 2 s, no errors):** before, a DSP load
  over 100 % kept the DSP interrupt looping forever (it ran while blocks were waiting): audio broke up and the main loop
  (UI, buttons, USB control) never ran again until power-off. Now `audio.c`: more than 4 blocks waiting = overload:
  the backlog is dropped, 50 ms of blocks go out silent without the processor (the main loop runs), then it resumes
  with a one-block fade-in; `audio_stats.overloads` counts. The app switches off the heaviest block that is on (Amp,
  Cab, Reverb, Mod, Delay, OD/FX, EQ, Gate; once per second at most) and says so; footer DSP % is red from 90 %;
  status `ovl=`. `tests/emu_overload.py` (125 % load returns, counts, rests; 90 % doesn't trigger; fade-in after).
- **v59d no overload on a preset change (flashed 2026-12-09):** near 80 % a
  preset change could overload the DSP and its relief switched the Amp off. Cause: a delay (or reverb) coming into the
  chain whose line was not clear yet (it left a moment ago, or since power-on for the copies) was cleared all at once in
  the audio interrupt, 1 MB in one block. Now it is bypassed (the dry signal through) while `clear_absent` finishes
  its line, two slices a block (~60 ms for a delay), then it starts fresh. chain_check 18 (+2).
- **v59e / v59f preset change, the chain at once (flashed 2026-12-09):**
  measured with a USB `prof` command (each block's share of the worst DSP block): the old chain ran for a few dozen ms
  with the new preset's values (2 -> 1: 107-130 %). Now the DSP rests while a preset loads, the new chain starts from
  silence (`dsp_params.cut`), blocks the new preset has off stop at once, and an OD/FX that is off costs nothing (was
  ~10 %). Single switches: worst block 100-107 %, no overload.
- **Build 71 = version 1.0.0 (2026-12-10), the first public release:** build 70 with only the version changed.
- **Build 70: the pedal's own USB ID; Windows (2026-12-10):** Open Stomp's USB device reports 3962:2000, the ID the
  stock firmware reports ("JME STOMPBOX"), instead of 1209:0001 (pid.codes' test PID, not for distributed devices).
  Stock has no serial port, so a serial port on 3962:2000 means Open Stomp; update mode (9527:c157) is unchanged.
  The device version (0x0010) and serial number differ from stock's, so hosts treat it as a new device. The Manager
  and `oslink.py` also accept 1209:0001 (builds up to 69). Windows 11: the Manager loads presets and flashes after
  raising DTR on the serial port (the firmware only sends while DTR is up; Windows doesn't raise it on open).
- **Builds 63-69, the Manager's installer, release prep (2026-12-09 .. 2026-12-10):** version 0.9.0 with a build
  number (`firmware/version.mk`, bumped per flashed file; `version` replies "0.9.0 build N model=n"). Build 66:
  `flashread` / `flashcrc` (the Manager's data backup); 67: `datawrite` (data restore, only inside the two data areas;
  settings stop saving until a restart only when the settings sector was written). **Build 68: one update file for
  every model:** the app at 0x60040000 and again at 0x60080000 (the Tiny's boot program copies from there), fonts at
  0x600C0000; both gates refuse the one-model files of build 67 and before. **Build 69: hang-watch fix:** a 1 MB
  `flashcrc` (128-byte reads in the main loop) took close to the watch's 2 s and sometimes tripped it; the record
  then read and wrote the flash from the interrupt mid-read, which spoiled the Manager's check and gave a bogus
  "code CHANGED". Now `flash_beat` counts flash progress and nothing in a record uses the flash while `flash_busy`;
  the Manager also asks for 256 KB pieces. App 257,800 of 258,048 bytes.
  Open Stomp Manager: Install page (backup over stock, model-checked; the safety check; flashing through update mode;
  **full Restore to stock**, 0x60040000..0x60EE0000 from the pedal's own backup), data backup / restore, preset
  export. **Full round trips** (Open Stomp -> Restore -> stock -> build 69 -> data back) on all three pedals,
  2026-12-10, clean; after the Restore, every byte the stock firmware uses matched the pedal's factory backup. macOS:
  the Manager flashed build 69 (hidapi). Licence GPL-3.0-only (`flasher/` MIT OR Apache-2.0); the tests run without
  any of SORAN's files (`nuxdfu.stand_in`).
- **v62d build number, Expression pedal group (built 2026-12-09, `firmware/build58`, update files for both layouts; flashed on all three pedals 2026-12-09):** `FW_BUILD` had stayed 59 since v59 (start-up screen, Info, crash records): now 62
  (bump it with every version). Settings > Expression pedal shows on the full Dual Stomp even when set to Off (it hid
  its own switch). v62c flashed on the full Dual Stomp 2026-12-09 (its flash log: model=1, exp seen).
  Manager (separate repo): Settings groups by model (`groupShown`: Menu on the Tiny, no
  Buttons / Footswitch lights there, Expression pedal when present or on model 1), `knob_menu` / `knob_fs`.
- **v62c the menu icon in the status bar (built 2026-12-09, `firmware/build57`; flashed 2026-12-09):** Home's menu icon moves from the name
  line to the status bar's top left (Home only; an accent box when the knob is on it: still the first stop, before the
  preset name); the name line is the preset's again (name, gear, scenes). `st_menu`, in `status_hash`.
- **v62b clearer Tiny UI (built 2026-12-09, `firmware/build56`; flashed
  2026-12-09):** two menus with separate jobs: the menu icon moves to the left of the preset name (the first knob stop on
  Home) and holds the pedal (Settings, Global EQ, Tuner, Looper, Drums); the gear right of the name stays the preset's
  (its Save / rename replaces the menu's Save preset; hints say "the gear > Save / rename"). With the knob on either,
  Home's bottom bar says what it holds. A **Back button** ("<", top left) on every list, Settings page, the menu, the
  Preset page, pickers and block pages (left of the header card): a knob stop above the first row (`LO()`, index -1:
  ui_state "...:back"); pressed: Back. Holding the knob still goes back too. Only with `UI_KO_ON` (the Tiny); the Lite
  unchanged (checked). emu_flash v62b; ui_preview k1..kb. App 255568 of 258048 B.
- **v62 knob only on the Tiny (built 2026-12-09, `firmware/build55`;
  flashed on the Tiny 2026-12-09):** the Tiny has no HOME / SYS / SAVE / G-EQ, so (only when model 3; the Lite / Dual Stomp unchanged):
  holding the edit knob is **Back** everywhere (lists, pages, Settings, the picker, moving a block: cancel; the tuner:
  leave); on Home a hold opens the **menu** (on a block tile it still picks the block up), and a **menu icon** (three
  bars) sits left of the gear, a knob stop after the preset name. The menu: Settings, Save preset, Global EQ, Tuner,
  Looper, Drums (a row sets `menu_go`; the main loop closes the menu, then `menu_do`). The Name page: a hold opens
  Store the preset / Delete letter / Back to the list (the list comes back on its slot: `save_list_back`, also fixing
  Back after the picker had used `lsel`). Hints say "Hold: back / close / store", "Menu > Save preset". Settings >
  **Menu** (Tiny only, after Footswitches): Open the menu = Icon and hold / Icon on Home / Hold on Home (one always
  stays: Settings is in it); Footswitches in menus = As on Home (default) / Left: back, right: Home / Left: back,
  right: press. Buttons and Footswitch lights groups hidden on the Tiny. `ui_prefs.knob_only` (UI_KO_*),
  `ui_set_menu`, `ui_at_home`. Also: the tuner's knob press no longer gets lost when a hold was armed (it counted on
  release only on Home). emu_flash 8n / v62 Lite checks; ui_preview k1..ka. App 254964 of 258048 B (3 KB left).
- **v61b the Tiny's battery (built 2026-12-09, `firmware/build54`):** v61 ran on
  the Tiny (flashed 2026-12-09: screen, footswitches, knob, volume, audio in and USB audio all work) but showed the
  battery at 0 %: IN2 reads ~0 there. Its stock app's ADC_ETC chain is IN1, IN2, IN7, IN12 (`FUN_00007c34`); the
  battery routine (`FUN_00007fd0` -> `FUN_0000805c`, the same level table as master's) takes result 2 (`FUN_00007db4`:
  `0x403B002C` low half), so the Tiny's battery is **ADC1 IN7** (AD_B1_02, keeper off as stock); the volume is result 3
  (IN12). `power_set_bat_ch`. emu_flash 8m checks it.
- **v61 the Tiny Stomp layout (built 2026-12-09, `firmware/build53`; not flashed):** the Tiny Stomp's boot program copies
  the app from 0x60080000, where solo files keep the fonts. `mkupdate solo --tiny` swaps the two (fonts at 0x60040000,
  app at 0x60080000); the same app binary finds its fonts in either slot (`lcd_text.c` `res_ok` sets `res_delta`, now
  called before the splash's text). The gate reads which slot the unit's boot program copies (`nuxdfu.boot_source`) and
  checks the app there; on a Tiny only the official file or a `--tiny` file passes, and a `--tiny` file is refused on
  the Lite / Dual Stomp. Tests: test_gate +7, `emu_solo_tiny` (boots the predicted Tiny flash, EMU_MODEL=3,
  `EMU_RES_AT`; run only where a flash read-back of a Tiny Stomp is present; fails on v60g as it should).
  **The Tiny's pins** (`tiny_setup`, model 3, from the measured map in docs/OTHER-PEDALS.md): footswitches GPIO1_14 /
  GPIO1_19, knob press GPIO1_20, knob A / B GPIO1_21 / GPIO1_17 (as its stock app samples them), volume ADC1 IN12; the
  Lite's other buttons read as released (`bt_used`), no lights, no expression pedal, Bluetooth power GPIO1_15
  (`ble_set_power_pin`); its outputs GPIO1_10 / 15 / 16, GPIO2_25 high; every pin's mux / pad as its stock app leaves
  them; the Lite's ADC pads and GPIO2_5/6 untouched. emu_flash 8m (+1), emu_lcd's model-3 write rules (emu_solo_tiny).
  Two update files: a `--tiny` one (passes the gate against the Tiny's backup only) and one in
  the Lite / Dual Stomp layout (nothing changes there).
- **v60g the edited mark (flashed on the Lite 2026-12-09):** an accent "*" after the
  preset's name (Home's big name; the status bar on other pages; the preset list) in place of "Edited" / "edited",
  to save room. Display > Edited mark: "The word (as before)" (`ui_prefs.edited_word`, skey `edited_mark`).
  ui_preview y1-y3.
- **v60f `chain` names the Wah (flashed on the Lite 2026-12-09):** the USB `chain` command
  refused `wah` in a fixed chain (found from the Manager). Now a fixed chain holding the Wah takes the eight plus
  `wah`; the eight alone keep the Wah where it was. The Manager (sends the eight, then `pos_wah`) works with v60e and
  v60f. emu_flash 8h +1.
- **v60e the Wah block, Delete preset (flashed on the Dual Stomp 2026-12-09):** v60b's wah sounded
  backwards on the pedal (its 30 % low-pass "body" made the toe bassy). The pre-chain wah is gone; the Wah is a chain
  block: extra instance 9 (`DSP_WAH`, kind 8, keys `wah`, `wah_type`, `wah_pos`, `wah_mix`, `wah_level`, `pos_wah`),
  five models (Classic, Vintage, Vocal, Wide, Bass: os_dsp.cpp `wah_models`, a band-pass with a small flat leak).
  First in a fixed chain (Settings > Chain > Wah in fixed chains, Off: the eight as before), one per free chain from
  Add. The pedal's slot B writes its Position (not an edit, no `ctl_set`); the button switches the Wah on / off and the
  slot follows the Wah's state. The Wah's settings (`wah_lo/hi/q/body`) went. A fixed chain of 9 tiles is 5 x 2. On the
  Lite the Wah is there for a MIDI expression pedal (a CC mapped to `wah_pos`). Preset page > Delete preset: press twice
  (3 s), deletes the preset in use (`pp_delete`, the main loop), no preset loaded after. Manager: the Wah block in Add
  and the block list, `wah_fixed`. chain_check: the wah tests rewritten for the block; emu_flash 8h: +4.
- **v60d status bar (built 2026-12-09):** the pedal's slot moved left of the DSP load;
  "USB" is a logo (`usb_logo`, 11 x 13), to save room.
- **v60c the pedal's slot in the status bar (built 2026-12-09):** VOL / WAH / EXP A /
  EXP B left of the battery (`ui_power.exp`). To make room, the battery's % is inside its icon, cut out of the fill as
  iOS draws it (4 x 7 digits, `battery_pct`): Display > Battery, new first entry "% in the icon"; "Icon and % (as
  before)" is the old look (was 0, now 3).
- **v60b the wah reshaped (built 2026-12-09):** v60 tested on the full Dual Stomp:
  pedal, button, Calibrate and Volume work; the wah was thin at the toe (a narrow band-pass at 2.2 kHz, nothing else).
  Now 350 Hz..1.8 kHz, Q 5 at the heel to two thirds of it at the toe, plus "body": 30 % of the input through a
  one-pole low-pass at the wah's frequency (the low end). Settings > Expression pedal: Wah heel / toe / resonance /
  body (also in the Manager). chain_check +1.
- **v60 the full Dual Stomp's expression pedal (flashed on the full Dual Stomp 2026-12-09):**
  v59h runs on the full Dual Stomp unchanged (flashed there 2026-12-09: audio, buttons, knob fine). New `expr.h`: the
  model from the unit config ("BOOT JME=1" at flash 0x60010000); the pedal on ADC1 IN3, calibrated (Settings >
  Expression pedal > Calibrate; default ends 960..3376 of 4095, as measured), 3 % dead at each end; its button on
  GPIO1_15 switches slot A / B (or another job: Pedal button). Unmapped, A is a volume pedal (x the master knob), B a wah
  before the chain (os_dsp.cpp `Wah`: TPT band-pass 350 Hz..2.2 kHz, Q ~4.5; no cost while off). Either slot can drive
  any control through the CC maps as CC 128 / 129 (learnt by moving the pedal while MIDI learn is on; stored with bit
  21, which v55..v59 drop). The settings group shows only with a pedal (the Lite: unchanged). Expression pedal: Off is
  the revert switch. Tests: emu_flash +8 (model, volume, button, mapping, storage, learn, Calibrate, Off), chain_check
  +6 (the wah), emu_lcd boots as model 1 / 2 (EMU_MODEL). Manager: the settings, CC 128 / 129 shown as Exp A / B.
- **v59h measured costs, lighter off blocks, review fixes (flashed 2026-12-09):**
  every block and type measured on the pedal with `prof` (`tools/dsp_bench.sh`, table in
  `analysis/free-chain.md`): Amp 47.5 %, Cab 20 %, OD/FX ~10 % (compressors 2.4 %), reverbs 2.7-6.4 % (the copy, in
  SDRAM, up to 12.6 %). The overload guard uses them by type (v58's estimates were far low) and no longer runs on a
  preset change. Off blocks cost nothing: Gate, EQ / global EQ (off and flat: skipped), and a delay whose repeats have
  died away (`quiet` > twice its time). A code review found, fixed with tests: Remove from chain left the
  page's row in Home's selection (EQ: row 19 read as a block id, past the tables: a likely crash on the next press);
  a block page's row past its end after a type change (clamped); the looper's finishing lap not backed up, so a
  resumed and dropped overdub put stale samples into the undo buffer (heard as noise on undo); a block out of a free
  chain (-1) sorted first when the chain became fixed by its setting; "Moving X: n of 8"; the preset list's "of 20"
  (100 slots); the guard's pending sum raced the interrupt; a signed overflow in chain_poll's signature.
  Docs: README rewritten for a future public release (warning, install, recovery), `docs/USER-GUIDE.md`,
  `docs/OTHER-PEDALS.md` (port plan), and a release checklist (not published).
- **v59g overload after a switch (flashed 2026-12-09):** switching fast still
  tripped it. Within 1.5 s of a preset change an overload only mutes (50 ms) and says so; no block is switched off.
  Settings > Chain > Overload: wait after switch (off: as before). Status gains `ovl_gap` / `ovl_cyc` (% of a block:
  the DSP held off, or its own work) and `ovl_after` (ms since the preset change) to find the cause.
- **v59c new preset, "+" on the row (flashed 2026-12-09):** pressing an empty
  slot in the preset list asks "New preset NN": Free chain (empty) or Fixed chain (the eight); the pick makes it from
  the defaults, saves it as "Preset NN" and it is in use (HOME: back to the list on that slot). `ui_presets.create`,
  `p_create`. The "+ after" now sits right after the last block on its row: when that row is full the layout takes
  one more column (2 blocks: 3 columns), or with 8 blocks a narrow column of its own. Tests: emu_flash 243 (+1);
  ui_preview q1..q4.
- **v59b add before / after (flashed 2026-12-09):** a free chain's big Add tile is
  now two small "+" buttons: one in a narrow column left of the first tile (adds the block at the start, an arrow into
  the first tile), one small box after the last tile (adds at the end). An empty chain keeps one "+ Add a block". The
  knob: name, gear, scenes, + before, the tiles, + after (`ui_state` "home:add:start" / "home:add";
  `ui_add_where()`; `chain_add(kind, first)`). Tests: emu_flash 242 (+1); ui_preview p6b, p6c.
- **v59 Preset page, order lines (flashed 2026-12-09):** Home has a gear right of
  the preset name (the knob: name, gear, scenes, then the chain). It opens the Preset page (titled with the preset's
  name): Chain (Fixed / Free), Clear the chain, Save / rename. These two chain rows left Settings > Chain, which keeps
  Overload guard. The tiles are joined by the signal's path (an arrow across each gap, at a row's end down, back and
  down into the next row); gaps 8 px. The small solid tiles' colour is darker (62 %) with light text, so the selection
  frame shows. Free 2x2 tiles: the name and the first setting on one line, the second below; 3x2: one line. Fix: the
  module button lights (and a Stomp footswitch's light) were lit for blocks out of a free chain whose switch was
  still on: now lit only for a block in the chain that is on. Tests: emu_flash 241 (+2); ui_preview p1..p8.
- **v58 free chain (flashed 2026-12-09):** a preset's chain is
  Fixed (as before: the eight, each on / off) or Free: up to 12 blocks in any order, from an empty chain, with one
  Gate, Amp and Cab, up to 3 OD/FX, EQ, Mod and Delay, and 2 Reverbs. Home: an Add tile (a list), a block page's last
  row removes it; tiles show more when there are fewer (up to 4: 2x2 with two lines, 6: 3x2, 8: 4x2, more: 4x3 with
  the name on the block's colour). A module button steps through its copies in chain order. Settings > Chain: This
  preset's chain (Fixed <-> Free: free keeps the blocks that were on; fixed brings the eight back and drops the
  copies), Clear the chain, Overload guard (a block switched on while the DSP would pass 92 % stays off, and a
  message says so; costs per kind, to calibrate on the pedal). Overload relief also switches copies off. DSP
  (`dsp/os_dsp.cpp`): 9 extra instances (`dsp_params.x`, `chain_n` / `chain`), their state in SDRAM (`.tuner.dsp`),
  the two extra delay lines in `.looper` (the looper went from 152 s to 140 s); a block that leaves the chain has
  its tail cleared a slice per block. Presets store only values that differ from the defaults (a load starts from the
  defaults: older presets load as before), so 250 keys + scenes fit. USB `chain` reads `chain fixed|free a,b,..`;
  `chain free` / `chain fixed` / `chain clear`. Revert: a Fixed chain is exactly the old behaviour. Details:
  `analysis/free-chain.md`. Tests: chain_check 16 (+10), emu_flash 239 (+13); ui_preview h1..hb.
- **v57c looper lights by state (flashed 2026-12-09, with v57b):** Looper
  lights By state is the default (Mode colour: v57). Each footswitch is lit in the colour of what it is doing and dim
  in the colour of what a press will do (record blue, play yellow, overdub white): left (rec / play / dub) empty dim
  blue, recording blue flashing (full / dim), playing dim white, overdubbing white, stopped dim yellow; right (stop /
  play) playing or overdubbing yellow, stopped dim yellow, empty off. Home's tag: recording / empty blue, playing /
  stopped yellow, overdubbing white. Tests: emu_flash 226 (+1).
- **v57b long USB replies whole (built 2026-12-09):** `usb_write` put only
  what fit the free part of the 2 KB CDC TX FIFO: v56's `settings` (~3 KB with the btn_ keys) lost its end (tc_gate ..
  dcache), so the Manager didn't see those settings. Now it goes out in pieces, running the USB task, for at most 100
  ms. Also: settings of 1e6 and more (theme colours, up to 16777215) print whole (they overflowed int32 thousandths:
  "2147483.647").
- **v57 footswitch light colours (flashed 2026-12-09):** `apps/v7-ui/lights.h`.
  The lights' two LEDs (blue, yellow) are switched from the audio interrupt, on for d of every 8 ticks (187 Hz, no
  flicker seen on the pedal), so they mix and dim. Settings > **Footswitch lights** (new group after Footswitches;
  Lights moved there): Colours By mode / Yellow (as before); a colour per mode (Yellow, Blue, White, Light blue, Warm
  white; defaults Presets yellow, Scenes blue, Stomp white, Looper light blue), Looper lights Mode colour / By state
  (rec blue, play yellow, dub white), Tuner lights Yellow / Colours (flat blue, sharp yellow, in tune white; default),
  Brightness Full / Half / Low, Unlit lights Off / Dim. Home's mode tag sits on a rounded box of the lights' colour
  (plain with Yellow (as before) or the lights off). USB `fslight` (pins, duties), `fslight <l> <r>`, `fslight pwm`.
  Manager: the group. Tests: emu_flash 225 (+1 colours by mode / brightness / dim / as before / tag colour).
- **v56b footswitch light test (flashed 2026-12-09):** v56 + USB `fslight`:
  each footswitch light has two channels, A = blue (GPIO2_7 / GPIO2_9), B = yellow (GPIO2_4 / GPIO2_11, the one used so
  far), both = white; `analysis/footswitches.md` "Light colours".
- **v56 button mapping, Settings reordered (flashed 2026-12-09):** `apps/v7-ui/buttons.h`,
  `analysis/buttons.md`. Settings > **Buttons**: 30 actions (Back, Settings, Save, Global EQ, Home page, Looper, Drums,
  Tuner, Tap tempo, previous / next preset, previous / next scene, Footswitch mode, each block's page, each block on /
  off), each with one set of buttons from HOME, SYS, SAVE, G-EQ and the 8 module buttons (settings `btn_<name>`, bit
  masks). Press a row, press the button(s) (together, or one after another before the last is let go): a set another
  action has is swapped; turn = cancel, knob press = none; Back and Settings always keep buttons (also forced if USB
  clears them). Any set of 2+ makes its buttons wait 80 ms after the last press (or until one is let go), as v46 /
  v51's pairs, which are now just the default sets (Looper = EQ + Mod, Drums = Delay + Reverb; "Footswitch cycle" /
  "Their blocks only" still switch them off). Defaults = the stock layout: nothing changes until something is set.
  Knob press and turn stay fixed; footswitches: Settings > Footswitches. In the tuner only Back (or Tuner) acts.
  Settings: groups in the most-used order (Footswitches, Buttons, Looper, Drums, Tuner, Global EQ, Display, Knob and
  lists, Audio, MIDI, MIDI CCs, Bluetooth, USB, Power, Info, Reset); Display > Settings order: As before = v55's
  (Buttons after Controls, now "Knob and lists"; Module buttons moved to Buttons as "Block buttons"). USB `btn`, `btn
  learn <name>|off`, `btn reset`; status `btn_learn=`. Manager: Settings > Buttons (listen on the pedal, or tick the
  buttons; swaps; reset), groups in the new order. Tests: emu_flash 224 (+6), the pair tests through btn_input.
- **v55 assignable MIDI CCs (flashed 2026-12-09):** `apps/v7-ui/ccmap.h`,
  `analysis/midi.md` "Assignable CCs". A global map (32 entries, saved with the settings) and the loaded preset's (8,
  saved in the preset; its entries for a CC replace the global map's for that CC; an entry with no target silences
  one); a CC may drive several targets; an assigned CC skips its fixed job. Targets: every preset parameter (not the
  chain order, model or IR), the global EQ, the drums' pattern / tempo / level / tap, the loop level, `volume` (x the
  master knob, for the chain), `drums`, `looper`. CC 0..127 over a range (percent of the target's; lo > hi turns it
  round): linear, log for frequencies / rates / times, rounded for lists, >= 64 for switches. Mapped preset values
  changed on the pedal go out as their CC. MIDI learn: Settings > **MIDI CCs** > MIDI learn, then select a control
  (any page row or On / Off card, a Settings row) and move a knob; "Learn into" Global / This preset; the group lists
  every entry (Global / This preset / Remove). USB `cc [list] | targets | set g|p <cc> <target|none> [lo hi] | del |
  clear | learn`; status `cc=<g>/<p> cc_learn=`. Stored as "@<target>" entries (value cc + 128 lo + 16384 hi).
  DTCM and OCRAM were full: the tables live in SDRAM (`.tuner.cc`). Manager: Settings > MIDI CCs (table, add, learn).
  Tests: emu_flash 218 (+7: mapping, ranges, log / list targets, fixed CC replaced, MIDI out, the preset's map saved and
  loaded, learn, settings storage, the Settings rows; the Settings group count), Manager cargo 70 (+cc parse, job).
  On the pedal (USB MIDI, amidi): CC 0/64/127 -> delay_mix 0/0.503/1; range 20..60 -> 0.199..0.599; eq_bass_hz log
  40/142.8/500; delay_type 0..4; MIDI out CC 20 = 64, CC 23 = 95 for mix 0.5; midi_rx 10, late 0, err 0.
- **v54 opening a page doesn't start it (flashed 2026-12-09):** the
  Looper / Drums button pairs pressed elsewhere now only open the page; pressed again there they switch it on (then
  off). Settings > Looper / Drums > "Start on opening" (keys `loop_start`, `dr_start`, default off; on: as v52 / v53).
  `ui_page_chord(b, start)`. Tests: emu_flash 211 (the v46 / v51 pair checks run with "Buttons open the page" off;
  the v52 checks follow the new default and check both switches).
- **v53 Looper mode with its page (flashed 2026-12-09):** after v52 on the
  pedal: leaving the Looper page (HOME) left the footswitches on the looper at Home, which was confusing. Now Looper
  mode ends when the page is left (a list opened from the page, or the tuner over it, doesn't count): the footswitches
  go back to the mode before; the loop plays on (the pair brings the page back). Settings > Looper > Footswitches:
  "On its page only" (default) / "Until switched off" (as v52); key `loop_keep`. The footswitch cycle's Looper mode
  (no page) is unchanged. `ui_on_page()`. Tests: emu_flash 211 (the v52 looper check extended).
- **v52 Looper and Drums pages (flashed 2026-12-09):** the button
  pairs open a page of their own (as the Global EQ page: a header card with On / Off, a status panel in the curve's
  place, then 3 rows at a time). EQ + Mod: the **Looper** page (On / Off = the footswitches in Looper mode; the panel:
  the state with its sign, the time to 0.1 s, where it plays / how full a recording is, what each footswitch does now;
  rows Loop level, Position, After recording). Delay + Reverb: the **Drums** page (On / Off = playing; the card shows
  the pattern; the panel: the pattern as a grid of its voices with the step playing lit; rows Pattern, Tempo, Level,
  Tempo follows tap). A pair pressed elsewhere opens its page, and switches it on if it was off; on its page it
  switches it off / on (`ui_page_chord`; the tuner or the Name page: it only switches). `pages_sync` keeps the pages'
  On / Off and Looper mode / the drums in step both ways (USB, MIDI, Settings switch them too). Settings > Looper /
  Drums > "Buttons open the page" (keys `loop_page`, `dr_page`, default on; off: as v46 / v51, no page). `ui_block`
  has a `panel` field (UI_PANEL_LOOPER / _DRUMS); `ui_looper` gains `max`, `tenths`; `ui_drums` the pattern and a
  `mark` callback (drums_mark). Manager: the two switches. Tests: emu_flash 211 (open / toggle / card / USB / revert,
  both pairs; the crash-record check reads FW_BUILD), ui_preview x1..x5, y1..y7.
- **v51b Bluetooth waits bounded (flashed 2026-12-09):** v51 started with a
  saved "HANG in exception 0" record from v50c (PC in `hist_feed`, 31 s after a start): a 150-line test over
  Bluetooth, where v50c's resend stall made ~30 lines wait 300 ms each, ~9 s without a main-loop pass (the hang watch
  fires at 2 s). v50d / v51 removed that stall, but nothing bounded the waits together: a stuck link could still
  hold the UI for seconds. Now once one wait has run out, the rest of the pass drops its Bluetooth text at once
  (`ble_midi` starts the next pass afresh), and `ble_beat` counts while text drains so a long reply isn't taken for a
  hang. Tests: emu_flash 208. On the pedal (2026-12-09): `tools/ble_linetest.py` 5 × 150 lines at 3,000 / 6,000 B/s,
  all 150 / 150 (up to 32 resend requests a run), no reset, `late=0`, `ble_lost=0`.
- **v51 drum machine (built 2026-12-08, not flashed yet; includes v50d):** the
  **Delay + Reverb** module buttons pressed together start / stop a drum machine (each waits 80 ms for the other, as
  EQ + Mod do for the looper). `dsp/drums.c`: five synthesised voices (kick, snare, closed / open hat, rim), 15
  patterns (Metronome, Rock, Rock 16ths, Pop, Half-time, Funk, Disco, Hip-hop, Metal, Shuffle, Blues 12/8, Waltz,
  Country, Reggae, Bossa nova; sixteenths or triplet eighths, some swung), mixed into the outputs after the looper
  (not looped, not in USB recording) at its level × the master knob, muted with the output while tuning. Settings →
  **Drums**: a start / stop button, Pattern, Tempo (40–240), Level (−24..+6 dB, default −6), "Tempo follows tap"
  (on: one tempo with tap tempo and MIDI clock; a tap moves the setting, the setting moves the tap tempo but not the
  delay), "Delay + Reverb buttons" (Start / stop drums, or Their blocks only: as before, no wait). The status bar
  shows the tempo and a light on each beat (green on the bar's first). USB `drums on|off|toggle`, status `drums=`,
  keys `dr_pat dr_bpm dr_level dr_tap dr_via`. Manager: the Drums group. Tests: `harness/drums_check.c` (every hit
  on its sample, swing, 12/8, tempo changes, stop rings out then exact silence, levels; with a directory argument it
  writes a WAV of each pattern), emu_flash 207 (chord, revert switch, USB, tempo sync).
  Review fixes in the same build: Bluetooth text goes whole or not at all (a line cut by the 300 ms wait had no gap
  for the Manager to see and ran into the next); the send allowance is topped up from the 1.5 kHz audio tick (only
  once a main-loop pass, a slow pass capped it near 1 KB/s); asked for a frame no longer kept, the pedal goes back
  to the oldest it still has (08 names it) instead of skipping them; a new connection isn't the tunnel's host until
  it speaks it; `ui=` has no spaces (it split the Bluetooth status deltas); a tap / MIDI clock moving the drum tempo
  doesn't write the flash by itself; a waiting chord button acts before a later different one.
- **v50–v50d Bluetooth reliable (built 2026-12-08; v50c flashed, v50d not yet):**
  even paced, the module corrupts or loses 1–10 % of frames, so pedal→host text now goes as numbered frames (06, a
  checksum) kept in a 64-frame history; the Manager asks for a resend (07) from the first gap, the pedal says (08)
  when a frame is gone, 09 / 0A sync the numbering. Short lines join the last unsent frame; at most 24 unsent frames
  and 256 bytes in the send ring (v50b); 3,000 B/s (v50c). v50d: a resend no longer holds up new text (it was
  dropped after 300 ms: `ble_txdrop=`, no longer counted in `ble_err=`). On the pedal (v50c): 150 / 150 lines at
  3,000–6,000 B/s with resends. `analysis/bluetooth.md` "v50". Tests: emu_flash 201.
- **v49b Bluetooth paced (built 2026-12-08):** the module passes only ~1.8 KB/s
  over BLE and dropped the rest (Manager garbled / slow), so sending to it is paced at 1.5 KB/s, and the Bluetooth
  status line carries only the fields that changed (whole every 20 s). `analysis/bluetooth.md` "v49b". Tests:
  emu_flash 195.
- **v49 Bluetooth in Settings and the status bar (built 2026-12-08):**
  Settings → **Bluetooth** (its own group after USB: "Bluetooth" on / off, "Bluetooth audio"; v47–48 had the switch
  under MIDI and the audio one under Audio; keys unchanged: `ble`, `bt_audio`). The status bar shows the Bluetooth
  logo (10 × 13, USB blue) while a device is connected over Bluetooth MIDI (the Manager or a MIDI app). The tunnel's
  byte count restarts on each connection (the Manager's first credit is then 256). Manager: the same group.
  Tests: emu_flash 193.
- **v48b / v48c (2026-12-08):** v48b (flashed): a device connecting during the module's set-up no longer cuts it
  short; the tunnel verified from Linux. v48c (flashed, heard on the outputs): Bluetooth audio, which
  the module plays into SAI3 L/R, mixed into the outputs like USB playback (Settings → Audio → "Bluetooth audio").
  `analysis/bluetooth.md` "v48b / v48c". Tests: emu_overload +1 (the SAI3 frames reach the processor in order).
- **v74 the app's read-only data in flash (2026-12-11):** `apps/v7-ui/main.c` is compiled to its own object and
  app.ld puts its `.rodata` (menu text, labels, parameter tables: ~37 KB) in the resource area beside the fonts, read in
  place. While a flash command runs that area can't be read, so nothing interrupt code reads may be there: such tables
  are marked `ITCM_RO` (the overload guard's costs, `base_on`, `mod_btn`, and the "Update incomplete" text, shown when
  the area is wrong). `tests/res_check.py` follows every function reachable from the vector table and the audio
  callbacks and fails on any read of the area; emu_flash runs the audio processor (every block on), the input tick and
  the overload guard with a read watch on it. Every flash write copies its source to RAM first. App 217,512 B of
  258,048 (was 254,416); resource area 95,916 B of 262,144.
- **v48 editing over Bluetooth, fonts in flash (2026-12-08, flashed):**
  `analysis/bluetooth.md` "v48". The USB serial channel tunnelled in BLE-MIDI SysEx (`F0 7D 4F 53`, types 04 / 02 /
  05 credit), interrupt-driven sending, module renamed "Open Stomp", status over Bluetooth once a second, `in4=`
  (all four inputs' peaks). The fonts (58 KB) moved to a resource area at flash 0x60080000 (stock's "jme3" slot):
  `mkupdate solo` writes it with the app and fills its header (size, CRC, the app's CRC); the gate (nuxdfu
  `check_solo`) allows 0x60080000..0x600C0000 only with a valid header for this app; at boot a mismatch shows
  "Update incomplete" and stops. App 198,600 B of 258,048 (was 255,892). Tests: emu_flash 191, test_gate +4.
- **v47d Bluetooth MIDI (flashed 2026-12-08; v47 / v47b / v47c flashed on the way):** works on
  the pedal both ways (v47b: power pin high = on; v47d: the module's lines start F5 F4). `analysis/bluetooth.md`. The
  BLE-MIDI module on LPUART5 (115200, pins B1_12 / B1_13, power GPIO2_10 high = on) as stock drives it: stock's set-up
  (0xFF, AT+SETBLENAME / SETLOCALNAME "Soran Dual Stomp", AT+SETDACENABLE=1, 0xFE), its `+IND=BLE(DIS)CONNECTED`
  lines, MIDI in as USB-MIDI (PC, CCs, clock), the pedal's MIDI out mirrored while connected. Settings > MIDI >
  Bluetooth (on; off = module off; skey `ble`). Status `ble= ble_rx= ble_tx= ble_msgs= ble_err=`; USB `ble at <cmd>`, `ble log`. Tests: emu_flash 188.
- **v46b (built, not flashed):** one setting, Footswitches > Looper: EQ + Mod
  buttons / Footswitch cycle (as v45) / Both (`loop_via`), in place of v46's `fs_cyc_looper` and `mod_chord`.
- **v46 EQ + Mod = looper (flashed 2026-12-08):** the EQ and Mod module buttons pressed
  together switch the footswitches to Looper mode and back (each alone waits <= 80 ms for the other; Settings >
  Controls > EQ + Mod buttons: Each its block = before). Cycle: Looper now off by default. Tests: emu_flash 183.
- **v45 looper (flashed 2026-12-08):** `analysis/looper.md`. Mono, 151 s,
  one undo / redo level, before or after the effects; Looper footswitch mode (left rec / play / dub, hold undo; right
  stop / play, hold clear), Stomp jobs, MIDI CC 60..63, USB `loop`. Core in `dsp/looper.c` (desktop `looper_check`, 19);
  emu_flash 8j (6). DTCM: 24.7 KB stack margin left (the limit is 24 KB): the looper's block buffers are in OCRAM.
- **v44 no half-drawn frames (flashed 2026-12-08):** fast knob turns showed dark lines over the
  whole screen: the DMA sends from the framebuffer while the next frame was already being drawn into it (background
  fills before contents). Now every LCD primitive first waits for a send in flight (`fb_wait`, ~15 ms at most), so
  only whole frames reach the panel. Settings > Display > Screen updates: Whole frames (default) / Faster (as
  before). Status: `draw_waits=`, `draw_wait_ms_max=`, `lcd_whole=`. Emulators have no DMA: checked on hardware only.
- **v43c (flashed 2026-12-08):** a preset or scene change shows no message over Home's footswitch
  bar (the big name and the scene boxes show it); elsewhere (block pages, Settings) it still does (`ui_note`).
  "Both footswitches" (its label overlapped) split into Tap both / Hold both (Next mode / Tuner / Nothing each) and
  Hold time. Tests 175.
- **v43b (flashed 2026-12-08):** no message on a mode change (the bar's tag
  only); every preset has its 4 scenes: "Skip Scenes if none" removed (it left no way to reach scenes on a preset
  without any); Home's scene boxes always shown (Settings > Display > Scenes on Home: or only when the preset has
  them). Tests 173.
- **v43 footswitch modes, scene knob, press-opens-list (flashed 2026-12-08):** `analysis/footswitches.md`. Modes
  Presets / Scenes / Stomp; both tapped = next mode, both held 0.8 s = tuner (while held); all configurable
  (cycle, jump to Scenes after a preset, hold time, the old both = tuner). Home's
  bar shows the mode. Scene boxes are a knob stop on Home (press, turn). List rows open as a list on a press (hold
  edits in place), or as before (Settings > Controls > List settings). Settings keys `fs_left` / `fs_right` kept
  (the Manager uses them; now Stomp mode's jobs). Tests: emu_flash 172 (older tests pin the old behaviour; 8i the new).
- **v42 scenes (flashed 2026-12-08):** `analysis/scenes.md`. 4 per preset, switched in place (values set, nothing
  loaded: no gap, tails ring on, NAM / IR stay); stored in the preset's record as scene 1 + scenes 2..4's differences
  (`2drive`; 44 values of room, SAVE refuses past it). Edit rule: scene 1's edit of a value no scene changes goes to
  all (found by the tests: else editing a preset without scenes made the untouched scenes "differ"). Shared: amp
  model, IR, chain order. Footswitch jobs Previous / Next scene, Scene 1..4 (`fs_left` / `fs_right` up to 16); Home
  scene boxes; MIDI CC 69 (waits for a preset still settling, so PC + CC 69 works); USB `scene`, status `scene=
  scene_vals=`, `ev scene=`. Tests: emu_flash 165.
- **v41 USB MIDI (flashed 2026-12-08; checked on the pedal: the port enumerates, CC
  blocks / tuner / tap, program change, MIDI out all work; includes v40):** `analysis/midi.md`. A USB MIDI 1.0 port next to audio and
  serial (interfaces 5..6 in an IAD, endpoints 0x05 / 0x85, bcdDevice 0x0009). In: program change -> preset, CC 80..87
  blocks, CC 64 tap, CC 68 tuner, CC 71 / 72 preset down / up, clock -> tempo (off by default); out: the pedal's
  changes as the same messages (no echo of MIDI's own). Settings > MIDI (Receive on: all / 1..16, Clock sets the
  tempo, Send the pedal's changes; keys `midi_ch`, `midi_clock`, `midi_out`), between USB and Power. Status:
  `midi= midi_rx= midi_tx= bpm=`. `.usbram` 0x11C8 bytes: MPU region 10 now 8 KB, queue heads first. Lesson: the
  MIDI RX FIFO must hold one 512-byte packet or TinyUSB never arms the OUT endpoint (SET_CONFIGURATION stalled in
  emu_usb_audio). Tests: emu_flash 157, emu_usb_audio 31 (MIDI both ways through the controller model).
- **v40 control layer (in v41):** one path for every change made from
  outside the UI: `ctl_set` (a preset key), `ctl_preset` / `ctl_preset_step`, `ctl_block`, `ctl_tap`, `ctl_tuner`, each
  told its source (pedal / USB / MIDI). The footswitches and the USB commands use it; MIDI and Bluetooth will. The UI
  still edits in place. `ctl_feed()`, every main-loop pass, compares against the last pass, so it sees changes from
  anywhere (UI, footswitches, USB, a preset load) and passes them on: USB `events on` gives `ev key=value` lines (value
  with 3 decimals; `ev preset=N` once for a whole preset load, not one per key; `ev tuner=0|1`; ` midi` appended when
  MIDI made it); a change isn't sent back to where it came from (USB doesn't hear its own). Sources last one pass
  (else a USB load of the preset already loaded hid the next footswitch change: found by the tests). New USB
  commands, all old ones unchanged (Open Stomp Manager compatible): `block <name|1-8> on|off|toggle`, `tap`,
  `events on|off`; `tuner on|off` now acts at once. Tests: emu_flash 8f (7 checks, 150 total). Test-harness lesson:
  a Unicorn code hook added mid-run misses code already translated (emu_flash's stubs and emu_tuner's instruction
  counter: it had counted 0 and passed); now flushed (tests/thumb_it.py), and emu_tuner requires a nonzero count.
- **Tests in 15 s (2026-12-08):** `cd firmware && nix develop -c ../tests/run_all.sh build39` builds the desktop checks
  and runs them, every emulator suite, the gate's negative tests and a solo update's boot copy in parallel, one line
  each (the dev shell now has unicorn / pyelftools / numpy / soundfile / pillow: flake.nix). Was ~20 minutes: the
  thumb_it hook restarted translation on every pass after every IT block (51 M Python calls in emu_flash), emu_lcd
  hooked every load and store, and `count=` instrumented every instruction. Now: wall-clock timeouts as hang guards
  (and every call checks it returned), hooks only on the addresses they model, thumb_it only steps in when IT state is
  really left over and only where needed (EMU_IT_STATS=1: emu_usb_audio 2366 times, emu_flash / emu_lcd / emu_overload
  0; EMU_IT=on forces it). emu_flash 16 min -> 4 s, emu_solo 3 min -> 2 s, same 143 checks.
- **v39 tuner, cab low / high cut (built + flashed 2026-12-08):** a new
  tuner (`analysis/tuner.md`): both footswitches open it (80 ms chord window; a single press waits that long or until
  released), full screen (note, cents meter, strobe, Hz), knob = A4 430..450, press = mute, any footswitch / HOME
  leaves; footswitch lights flat / sharp / both in tune. Output: the dry input at the master level, crossfaded 12 ms,
  the chain resting (not run) meanwhile and cleared on the way out (`dsp_reset`: no old echoes). Detector: McLeod
  NSDF (12 kHz coarse by FFT) + a 48 kHz fine stage on the low-passed fundamental over many periods, double sums:
  plucked bass / guitar within 0.4 cents, first reading ~140 ms. Settings > Tuner (`tuner_out`, `tuner_ref`); USB
  `tuner on|off|toggle`, `ui fsboth`, status `tuner= tun_note= tun_cents= tun_hz= tun_us=`. `.tuner` 118 KB at
  0x80200000 (MPU region 11, WB). Cab block: Low cut / High cut rows (12 dB/oct after the IR, the EQ engine's gliding
  cuts; Off at 20 Hz / 20 kHz; preset keys `cab_lcut` / `cab_hcut`, older presets off). Tests: harness `tuner_check`
  (29), `cab_check` (cuts, dsp_reset), `tests/emu_tuner.py` (ARM detector, cost), emu_flash 8e (chord, audio
  routing); ui_preview `u*` / `g*` screens. ITCM: 240 KB of 252 KB.
- **v38 100 + 100 slots, IR lead trim (built + flashed 2026-12-08):** IRs lose their leading silence at load (`ir_skipped`, status `ir_skip=`; an Ampeg SVT Beta52 IR had 1036 samples = 21.6 ms, felt as latency; ir2os / Manager trim on import too). NAM slots 51-100 at
  0x430000..0x4F8000, IR 51-100 at 0x4F8000..0x690000 (stock leftovers, unused since v32; slots 1-50 unchanged, nothing
  moves); the flash guard's second range now ends at 0x690000. Slot headers 12.8 KB in OCRAM (~3.7 KB OCRAM left).
  `lcd_diff` default off. oslink SLOTS = 100. emu_flash: `EMU_SLOW=0.5` prints slow calls with the firmware functions
  they ran (the emulator runs ~1 M instructions/s; the read hook narrowed, the Name test typing in fast turns).
- v37 flashed 2026-12-07 (cache on and packs; measured: `analysis/ui-speed.md`).
- **v37 NAM / IR packs: Model + Variant (built 2026-12-07, `firmware/build37`, NOT flashed yet):** slot names up to 47
  characters ("Model | Variant", the header's reserved bytes); the Amp / Cab pages list each model once, then its
  variants; a model change keeps the variant's name (same mic, other cab). `oslink.py import` takes zips and folders as
  packs and names their files. Presets unchanged (they store the slot). `analysis/packs.md`.
- **v36 the D-cache on (built 2026-12-07, NOT flashed yet):** v35's benchmarks
  showed the boot program leaves both caches off (the app ran entirely uncached). D-cache on at start (setting
  `dcache`, also Settings > Display > CPU data cache), `.usbram` (USB DMA buffers) uncached by MPU region 10.
  `analysis/ui-speed.md` (with the v35 measurements; `lcd_diff 0` set on the pedal meanwhile).
- **v35 UI speed, no missed presses (built 2026-12-07, flashed 2026-12-07):** buttons
  debounced in the audio interrupt (every press counted with its time; the main loop used to miss short presses during
  long redraws); SDRAM cached (MPU regions 8 / 9, write-back: the boot program leaves it Device, every pixel a bus
  access); only changed pixels written and sent; the panel sent by eDMA (start-up self-check, falls back to the CPU);
  the EQ curve's response computed only on value changes. USB-only saved switches `fb_mem`, `dly_mem`, `lcd_dma`,
  `lcd_diff`, `perf`, `perf bench [n]`; status `ui_ms_max`, `dma_ms_max`, ... Details: `analysis/ui-speed.md`.
  emu_flash: the panel equals the framebuffer after each of 260 UI calls (DMA model); emu_lcd DMA = CPU path. App 219 KB.
- **v34 Mod / Delay / Reverb types (built 2026-12-07, flashed 2026-12-07):** Mod: Chorus,
  Vibrato, Flanger, Phaser, Uni-Vibe, Tremolo, Rotary, Envelope filter, Detune. Delay (to 2 s, line in SDRAM 0x80100000):
  Digital, Analog, Tape, Mod, Reverse, + Tap note; tap tempo as a footswitch option (bar shows BPM, light flashes the
  beat). Reverb: Room, Hall (FDN), Plate (Dattorro), Spring, Shimmer (arena 184 KB OCRAM, cleared in slices on a type
  change). Click-free type changes; old presets sound the same (type 0 = the old engines). 154 preset keys. Details,
  costs and tests: `analysis/fx.md`. fx_check all pass, emu_dsp ARM = desktop, emu_flash 130/130, emu_solo, others pass.
  App 216 KB of 252. Linker: SDRAM region (NOLOAD) after the framebuffer's first MB; Makefile: the app now rebuilds
  when blocks.h / shared headers change (it didn't before).
- **v33 slots + logo (built 2026-12-07, flashed 2026-12-07):** 100 presets, 50 NAM and 50 IR
  slots. The first 20 presets / 10 + 10 slots stay at their old addresses (no migration); the rest use the stock
  app's former data area: NAM 11-50 0x200000..0x2A0000, IR 11-50 0x2A0000..0x3E0000, presets 21-100
  0x3E0000..0x430000. The flash guard (`flash_writable`) now allows exactly the tail and 0x200000..0x430000; it
  refuses the loader, its staged copy, the app and the gaps (tested). Stock leftovers there read as empty (headers /
  CRC). Slot headers moved to OCRAM, labels made on demand (DTCM was nearly full); 3-digit numbers (preset 100).
  `tools/oslink.py import PATH... [--dry-run]`: bulk import of .nam / IR .wav into the next free slots (skips names
  already saved). Boot splash with the Open Stomp logo (drawn from its geometry: blue rounded square, two linked
  rings), "Open Stomp" and the build, shown until the audio has settled; the logo also on the Info page title.
  emu_flash 127/127, emu_solo, others pass. App 180.4 KB of 252.
- **v32 CUSTOM FIRMWARE ONLY (built 2026-12-07, flashed 2026-12-07):** the app replaces the
  stock app at 0x60040000; the boot program copies 0x3F000 bytes from there into ITCM and jumps (the documented app
  contract, `analysis/boot/README.md`), so no selector, no SYS at power-on, and room for 0x3F000 = 252 KB of app
  (was 188 KB; v32 is 181.6 KB, ~75 KB free). `tools/mkupdate.py solo APP.bin -o OUT.bin` writes only
  0x60040000..0x60080000 (512 records, ~2 s); the gate's `check_solo` checks the app header / CRC inside the copy and
  that nothing outside that window changes. `tests/emu_solo.py UPDATE APP.bin`: the predicted boot copy is the app
  as built + 0xFF, and it runs in emu_lcd drawing the same screen as the app itself. The crash record's code check
  now reads the app at flash 0x40000 (APP_FLASH). Includes v31 (EQ presets). emu_flash 123/123, others pass.
  - Still safe: update mode (both footswitches) is decided by the boot program below 0x60040000, never written.
  - Stock is gone after this; to get it back flash the official V1.1.1 update file in update mode
    (full install, ~80 s, factory presets included). The stock app's boot-time copy of the staged m_dfu over the
    loader (brick trap 1) no longer runs. The old custom copy in the jme3 slot (0x60080000) is left, unused.
  - **From now on build updates with `mkupdate.py solo`** (not `dev`, which would put the selector + stock back).
- **v31 EQ presets (built 2026-12-07, NOT flashed yet):** a Preset row on each
  EQ type (Parametric 12, Graphic 6 8, Graphic 10 9) and on the Global EQ (7: room / headphones / speaker fixes);
  "Flat" first in each = reset. Turning applies at once; shows "Custom" after an edit. Not saved: worked out from
  the values (`eq_presets_poll`). Picker clamps a value below the list. emu_flash 123/123. App 181.6 KB of 188.
- **v30 G-EQ button (built 2026-12-07, flashed 2026-12-07):** the G-EQ button
  (key 6, GPIO2_0) opens the Global EQ page (HOME: back to Home, or to Settings if pressed there); pressed on that page
  it switches the global EQ on / off; with Module buttons = Switch on-off it only switches. USB `ui geqbtn`.
  emu_flash 122/122, others pass.
- **v29 EQ (built 2026-12-07, flashed 2026-12-07):** EQ types Parametric (low cut, bass shelf,
  3 peaks with Q, treble shelf, high cut, level; v28 presets sound the same), Graphic 6 (stock's bands), Graphic 10; the
  EQ page draws the response curve (the selected band highlighted) and the Home tile a small one; Settings > Global EQ
  (Parametric after the output level, outputs only). Click-free glides, cuts crossfade in / out. PRESET_MAX 96 -> 200.
  Details: `analysis/eq.md`. eq_check all pass, emu_flash 121/121. App 177.6 KB of 188 (15 KB left).
- **v28 pickers (built 2026-12-07, flashed 2026-12-07):** preset list: a press loads and returns
  Home. Hold the edit knob on any list row (amp model, cab IR, OD/FX type, Settings lists such as Theme or the
  footswitch assignments) to open it as a scrolling list (current one marked, empty slots shown and refused; press
  picks, HOME cancels). The hold is 0.5 s when "Hold to move a block" is Off. emu_flash 118/118, others pass.
- **v27 settings (built 2026-12-07, flashed 2026-12-07):** Settings reorganised into groups
  (Display, Controls, Footswitches, Audio, USB, Power, Info, Reset all settings) with ~27 working settings, an Info
  page and a two-press reset; footswitches can switch blocks; USB record source (processed / dry / both) for
  re-amping. Details: `analysis/ui-redesign.md` "Settings (v27)". emu_flash 114/114 (incl. proc routing with the
  DSP stubbed), emu_lcd, usb_audio, overload, usb, mpu pass. App 167 KB of 188.
- **v26 code guard (built 2026-12-07, flashed 2026-12-07):** after a crash photographed on v24/25
  (t 567 s: UNDEFINSTR at 0xFE72 = `stmdb` in audio.c rx(), entered from SAI1; stacked IPSR 0x78 instead of 0x48;
  the code there is valid and identical in v24 and v25, so the code in ITCM was most likely overwritten). Now:
  MPU region 7 makes ITCM read-only (a stray write faults at the writer, MMFAR = the address); crash records
  ("OSC2") carry the build number and compare ITCM with the app's flash copy (count, first/last changed word, its
  value and the original). emu_flash 107/107, emu_mpu checks region 7.
- **v25 rounded corners + bigger name (built 2026-12-07, flashed 2026-12-07):** anti-aliased rounded
  boxes (tiles with the colour strip following the corners, block card, On/Off pill, bottom bar, selected rows with a
  marker pill, Name cells); preset name 54 px (font_huge) -> 40 -> 24 then "...". The two big fonts are run-length
  coded (tools/mkfont.py, ~1/3 the size; lcd_text.c decodes per character) and trimmed of empty rows above the
  tallest glyph. App 158 KB of 188. emu_flash 105/105, emu_lcd, usb_audio, overload, usb, mpu pass.
- **v24 new UI + themes (built 2026-12-07, flashed 2026-12-07):** the mockup-C design:
  status bar on every page (preset, DSP %, USB, battery; no footer, no level), Home = big preset name (shrinks, then
  "..."), 2 x 4 chain tiles with each block's setting, footswitch targets in a bottom bar (also messages / moving);
  block page = header card (on/off, type) + control rows, no Back row or hints; lists, Name, Settings restyled.
  8 dark themes + Custom (Settings > Theme; USB `theme_color <role> <RRGGBB>`, `theme_copy`, `theme_colors`,
  `themes`, `theme <n>`; saved as settings). emu_flash 105/105; all other tests pass. `analysis/ui-redesign.md`.
- **NAM A2-Lite (2026-12-06):** `tools/nam2os.py` picks a model's A2-Lite submodel (smallest WaveNet:
  C=3, 23 layers, 1,871 weights, 132 ms receptive field), refuses anything the engine can't run, and
  writes `.osnam` (7.8 KB) + `.h` + a `.lite.nam` reference. `firmware/dsp/nam_a2.cpp`: static-memory
  engine, layer-major in 4-sample groups, per-layer history = look-back + 32 frames (85 KB DTCM).
  **Matches open-stomp-lib's WaveNet (NeuralAmpModelerCore port) to 4e-7 on 10 s of guitar, and is
  bit-identical across block sizes 1/7/32/64/100**; ARM build = desktop to −110 dB. Chain with NAM:
  ~209k instructions per 32-frame block (~52 % by count; TONE3000 quotes ~50 % for A2-Lite on a 600 MHz
  M7). Amp block (Input/Output dB, on/off) between Drive and Delay; AMP button opens it.
  The v8 update file embeds a NAM capture.
- **v7 (first UI), built 2026-12-06:** `firmware/ui/` is a hardware-independent UI (home page with the
  chain Gate, Drive, Delay, Output; one page per block with Status, controls and Back; edit knob
  turn/press, HOME = back). The edit knob is decoded like stock (GPIO1_9/10, polled from the DSP IRQ),
  the press is GPIO2_24, HOME is GPIO2_2. DSP gained a gate (open at threshold, close 6 dB below) and
  a delay (DaisySP DelayLine in OCRAM, 750 ms, gliding time, trails). Footswitches: left = Drive,
  right = Delay. USB: every parameter by name, plus `ui cw|ccw|press|back`. Desktop preview:
  `harness/build/ui_preview <dir>` (screenshots of a scripted walk-through). Tested: echoes exact,
  gate −85 → −150 dB, ARM = desktop (−102 dB), ~34k instructions/block, emu_usb PASS.
- **v6g on hardware (2026-12-06): USB works.** Enumerates as "Open Stomp custom firmware" (1209:0001,
  /dev/ttyACM0, user-accessible via the udev rule). `tools/oslink.py watch` streams status
  (DSP 10.6 %, late/starve/err 0, ~48000 Hz); `send "drive 0.6" "tone 0.4"` works.
- **USB root cause (2026-12-06):** TinyUSB was compiled without `-fno-strict-aliasing`, which it
  requires; GCC then dropped every queued event in `tud_task_ext` (setups received, never
  answered, never stalled → host -110). Found offline with `tests/emu_usb.py` (real firmware's USB
  stack in Unicorn with a fake host: bus reset + GET_DESCRIPTOR must give the descriptor callback and
  an 18-byte EP0 IN prime). Earlier fixes kept: descriptors linked (`--require-defined`), SBUSCFG=2 /
  SLOM / OTGSC like stock, OCRAM USB buffers, IRQ 113. v6g = the fix.
- **v5 on hardware (2026-12-06):** works well on the pedal. **DSP 10.8 % (max 10.9 %) of a 32-frame block at
  600 MHz**, matching the emulator estimate (31.8k instructions / 400k cycles). Only knob 1 (ADC1
  IN1, master) moves on the Lite: IN2/IN3 are not panel knobs here (expression input / other on
  the Dual Stomp?). Parameters need the edit dial (GPIO1_9/10) and buttons → UI work.
- **v5 (audio engine + first effect), built 2026-12-06:**
  - Engine (`drivers/audio.c`): SAI IRQs (priority 0x40) only move samples through rings; every
    `block` (32) frames of SAI1 L the DSP runs in GPR_IRQ (41, priority 0xC0) on floats; output to all
    4 outputs; cycle accounting, late/starve counters. Old monitor API kept (v2..v4 still build).
  - DSP (`dsp/os_dsp.cpp`, C++ with a C interface, hardware-independent): DaisySP DcBlock → drive
    (4x oversampled asymmetric soft clip, CMSIS-DSP polyphase FIR, `dsp/os4_fir.h`) → RBJ low-pass
    tone (CMSIS biquad) → mix → bypass crossfade → level → peak limiter (-1 dBFS). Own float
    `exp2`/`sin`/`cos` (`dsp/os_math.h`): no libm/libc in the firmware.
  - Third-party code vendored unmodified in `firmware/third_party/` (CMSIS-DSP, CMSIS-Core: Apache-2.0;
    DaisySP: MIT) with commits in its README.
  - Desktop harness `firmware/harness` (same DSP code on WAV files) + `mathtest`. Measured: bypass
    residual −113 dB vs DC-blocked input; aliasing at full drive −32 dB (vs −13 dB without
    oversampling).
  - `tests/emu_dsp.py`: ARM build of the DSP in Unicorn matches the desktop build to 1.6e-6
    (−102 dB); ~31.8k instructions per 32-frame block (budget 400k cycles at 600 MHz).
  - Unicorn's Cortex-M7 model lacks double-precision VFP; tests set the M7 CPU model.
- Lesson: "no code constant references it" does not mean unused flash; only bytes that are
  provably padding (all-FF/zero in the image and never written) are free.
- Dev loop from here: `make` in firmware/, `mkupdate.py dev`, then
  `stompflash.py --backup <read-back> check|flash` (update mode, ~1.5 s; v3 dev updates
  cover 0x60040000..0x600B0000).

## Status (2026-10-23)
- **Full flash backup made and verified** (read-only, over USB, no hardware). This is the safety net
  that makes modding reasonable. See Backup below.
- Firmware statically reverse-engineered: update format, flash map, brick traps, and a read primitive
  all understood. See `analysis/`.
- No modification attempted yet. Next step is a trivial cosmetic patch to prove the
  modify→flash→verify→revert loop.

---

## Hardware
- **MCU:** NXP **MIMXRT1043DFP6B** (i.MX RT1040, Cortex-M7, 600 MHz), BGA. Thumb-2, IAR toolchain.
- **Firmware flash (IC6):** Zbit **ZB25VQ128**, 16 MB QSPI NOR, SOIC-8, memory-mapped at
  `0x60000000`. This is what the update writes and what the backup captured.
- **Second flash (IC7):** Adesto **AT45DB041E**, 512 KB SPI DataFlash, on LPSPI. **Not** memory-mapped
  → the USB read primitive cannot reach it; backing it up needs a SOIC-8 clip + a
  Raspberry Pi 3B + flashrom. Likely holds some user data.
- SDRAM EM63A165TS (32 MB), audio codecs MS1808, a BLE module (PCB-antenna) driven by AT commands.
- Board: main `JME-01_MAIN_20250818R1`, tap `JME-01_TAP_20250702R1`. Internal photos were taken
  (not kept here).

## Flash map (addresses are the live memory-mapped flash; image offset = addr − 0x60040000)
| Flash address | What | In an update? |
|---|---|---|
| `0x60000000` | **FCFB** (FlexSPI config block) + first-stage/boot | **No** — never written by updates |
| `0x60010000` | per-unit config ("BOOT JME=n", read-only to apps) | No |
| `0x60020000` | installed **m_dfu** (the update-mode loader) | No |
| `0x6003E000` | a version string | No |
| `0x60040000` | app **"master"** (vectors: SP 0x2003B000, reset 0x30619) | Yes (image 0x00000) |
| `0x60080000` | app **"jme3"** (vectors: SP 0x2003B000, reset 0x28B01) | Yes (image 0x40000) |
| `0x60140000`,`0x60148000` | two copies of the 99 factory presets (image 0x100000/0x108000) | Yes |
| `0x60180000` | staged copy of **m_dfu** (⚠ brick trap, see below) | Yes (image 0x140000) |
| ~`0x60D00000` | float32 sample tables (built-in cab IRs, likely) | Yes |
| `0x60E40000` + slot·0x3000 | **user IR** slots (×10) | region written by a full update |
| `0x60EC0000` + slot·0x3000 | **user AMP / NAM** slots (×10) | region written by a full update |
| end of image ≈ `0x60EDE000` | — | — |

The apps run from ITCM (linked at 0x0); flash code is copied there at boot. No secure boot / HAB /
encryption anywhere (checked: no SHA/AES/RSA constants, no CSF/IVT/BEE).

## The update (.bin) format — the official V1.1.1 update file
- Container: `"NUX DFU\x02"` header; u32@8 = file size; u32@0x10 = **USB VID:PID 9527:C157** (not a
  checksum); name "JME STOMPBOX DFU"@0x14; section table @0x224 → TEXT (release notes), **BINA**
  (the payload), EXTR (zeros, a post-flash delay = 0).
- BINA = **29,937 records of 0x21C bytes** = 0x1C header + 0x200 data.
  - header byte 0: progress %, bytes 2–3: type BE (**1**=info, **2**=config, **4**=image),
    bytes 0xC–0xF: block index BE (0… then 0xFFFFFFFF on the last record).
  - record 0 (type 1, info): holds NOT("AE-100X") = model (the one device-side check) and
    NOT("V1.1.0.x"). Only these info strings are bitwise-NOT'd; all else is plain.
  - type-4 data, concatenated, is the flash image written to **0x60040000** (the reassembled flash image).
- **No integrity check of any kind.** No CRC, hash or signature; the device validates only the model
  string and that type-2/4 records follow a valid info record. So a modified update is just a
  **byte-patch of the stock file** — no field to recompute.

## ⚠ Brick traps (the only two ways a *well-formed-looking* update bricks the pedal)
1. **The staged m_dfu copy** (image `0x140000`–`0x14FB57`, i.e. file offsets `0x151DF4`–`0x1626F7`).
   At every boot the app copies these bytes over the installed loader at `0x60020000` **with no
   validation** (master `FUN_000076b0`). Corrupt them → the recovery path is gone. **Keep this range
   byte-identical to stock.**
2. **type-2 (config) records.** They overwrite the per-unit config and can run into the DFU loader.
   Stock has none. **Never add them.**
Also: keep the info record and the record structure intact, and only change bytes in type-4 data.

Everything else (the app area `0x60040000`+ except the staging copy) is freely re-flashable, because
update mode lives in the protected region below `0x60040000` and survives any app-only mistake.

## Backup
- The complete 16 MB flash, plus the un-updatable first 256 KB on its own (starts with "FCFB").
  Kept privately: it holds the manufacturer's firmware and the unit's own data.
- Made by sweeping the read primitive over 0x60000000–0x61000000. Two full passes were byte-identical.
  Verified: both apps + the installed DFU loader match the stock update; the only diffs vs the factory
  image are this unit's user IR/AMP slots. **The AT45 (IC7) is NOT in here** — needs hardware.

## The read primitive (how the backup was made; read-only, proven)
Stock firmware has a chunk-read SysEx command with an **unbounded offset**. In `FUN_000053d0`
(app "master") it does `memcpy(reply, BASE + offset, size)`, size ≤ 0x88, offset from the host,
unbounded; `BASE = 0x20023b2c`. The paired write helper **is** bounded, so this can only read.
- Message: `F0 00 21 7A 70 58 00 <8in7(payload)> F7`. Unpacked 12-byte payload:
  `[0]=0 status, [1]=0 slot (valid; read path never erases), [2]=0 sub=read-sample, [4..7]=offset LE
  = TARGET−0x20023b2c, [8..11]=total LE`. Reply (cmd 0x58 dir 2) echoes the header + up to 0x88 bytes.
- Tooling in `tools/fwread/`: `fwread` (one validated read) and `dump` (full 16 MB, ~750 reads/s,
  ~2.75 min, request/retry, flash-window only).

## Modding workflow (the loop)
1. **Pick a change.** Start with a data-only patch (a string/preset name) to prove the loop.
2. **Build the patched update:** byte-patch the official update file into a new update file.
   Only change type-4 data bytes; never the two brick-trap ranges.
3. **Safety-check:** `python3 tools/safety_check.py <update.bin>` byte-diffs the patched file
   vs stock and refuses it (non-zero exit) unless every change is a data byte inside a type-4 image
   record, in the app area, outside the m_dfu staging block. It first self-checks its record parsing
   against the reassembled flash image, so a parsing bug can't let a bad patch through. It prints each safe
   change as an image offset + flash address; exit 0 = safe to flash, 1 = do not flash, 2 = no change.
4. **Back up presets first** in the editor (a flash update resets user NAM/IR slots to the image's
   content; the 99 preset configs are preserved per the release notes — but export anyway).
5. **Flash (physical access):** hold both footswitches on power-on, then on Linux
   `python3 -I tools/stompflash.py flash <update.bin>` (it re-runs the full check and asks you
   to type FLASH), or the official Device Firmware Updater. Never flash a file that has not passed
   the check.
6. **Verify:** read the changed bytes back over USB with `fwread`-style reads; and/or factory-reset
   and view on the pedal (factory reset reloads the *running firmware's* default presets — so on
   modded firmware it loads the modded defaults; it does NOT revert firmware).
7. **Revert:** flash the official update file the same way. Fully repeatable.

Recovery if it ever goes wrong:
- App broke but update mode works (normal): reflash stock. No opening.
- Update mode broke too (only if a brick-trap rule was violated): hardware — SOIC-8 clip + Pi 3B +
  flashrom, write the full flash backup to IC6. Or the MCU ROM serial-downloader via
  the boot-mode pins (candidate: header **JP1** on the board — unconfirmed; check with a multimeter).

## "Modded mode" idea (gated features)
Run modified firmware that behaves exactly like stock **unless** a footswitch combo (e.g. held at
boot) enables the custom features. Safe-by-default, and a good design — but it's a **code** mod (hook
the footswitch handler, add a branch), so it comes after the data-patch loop is proven.

## Mod roadmap (rough, by value-for-effort)
1. Trivial cosmetic patch (string / preset name) — prove the loop.
2. Live-control features gated behind a footswitch combo (preset up/down, bypass-all, tap tempo,
   tuner) — highest practical value, fits the gated design, hooks existing input code.
3. A firmware command to read the AT45 (IC7) over USB — lets the editor fully back up the pedal,
   closes the one backup gap.
4. (Tempting but hard/risky, maybe never) lifting the IR tap limit — deep real-time DSP, tight
   timing/CPU budget, high brick risk.

## Layout
```
analysis/   reports (firmware/updater/readcmd)
tools/      verify_dump.py, fwread/ (Rust: read + dump), safety_check.py (the flash gate)
```
The flash backup, the official update file and updater, the reassembled images, the decompiled C and
the RE project are kept out of the public repository (manufacturer's firmware).
The Rust tools depend on the open-stomp library (open-stomp-lib, path dependency).
