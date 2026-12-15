# Porting Open Stomp to the full Dual Stomp and the Tiny Stomp

Status: **full Dual Stomp done; Tiny Stomp in progress** (2026-12-09). The full Dual Stomp runs the custom firmware
(v60g, model 1) and is being used. The Tiny Stomp has not been changed; its backup is not finished (see "Tiny Stomp
session findings" below). The Dual Stomp Lite also runs v60g (model 2). No flash or port code on the Tiny Stomp until
its backup is in hand and the maintainer agrees.

## Tiny Stomp Exp / Ctrl jack (measured 2026-12-15, build 122)

Read live over USB (`peek` of ADC1 and the GPIO pads) with nothing plugged in, a passive bass on a TS cable, and a
Yamaha TRS expression pedal:

- **Tip**: AD_B0_13, ADC1 IN2, with a weak pull-up (about 100k): 4079 with nothing plugged in.
- **Ring**: AD_B0_12, ADC1 IN1, with a strong pull-up (about 1k): it acts as the pedal's supply (about 3767 under a
  10k pedal).
- **Plug switch**: AD_B0_09 (GPIO1_09). The firmware reads it but doesn't rely on it yet (polarity not checked on
  hardware); the pins tell what is plugged in.
- A Roland / Boss pedal (wiper on the tip) reads tip 0 to about 3700, ring steady. A Yamaha / Korg pedal (wiper on the
  ring) reads heel: ring 17, tip 294; toe: both about 3767. The ring's reading is curved by the 1k pull-up: `r / (4096 -
  r)` is linear in the travel, and the firmware straightens it that way.
- A TS footswitch shorts the tip (and the ring, through the sleeve) to ground: ring below 100, tip above 3900 when
  open.

`firmware/apps/v7-ui/expr.h` (`jack_poll`) tells these apart, as torvalds/GuitarPedal's `exp.h` does (the approach,
not its code): what's plugged in after half a second of the same readings, the wiring from which pin moves, and each
end learnt as the pedal reaches it.

## Tiny Stomp session findings (2026-12-09)

The Tiny Stomp is on its stock firmware and connected over USB. What we learned:

- **It reports the same identity as the other two:** version `V1.1.1`, maker `SORAN`, internal id `JME-01`, product
  `JME STOMPBOX`, build `202305180101`. Over USB it answers the stock editor handshake normally — version, product and
  all its presets / user-amp / IR slots stream back. (`tools/fwread` `probe hello` sends only the handshake, no
  read-back; that worked once the unit was powered on.)
- **The full-flash backup did not complete.** `tools/fwread` `dump` reads the flash with the stock firmware's
  "read 136 bytes from read-buffer-base + offset" command, using base `0x20023b2c` (the value for the "master" app, the
  one the Dual Stomp and Lite run). On the Tiny Stomp the very first read made the pedal stop responding; it needed a
  manual power cycle. Nothing is written during a backup, so the flash was not changed.
- **First guess (wrong, see the next point):** the "jme3" app uses a *different* read-buffer base, `0x200230a8` (app2 caller
  `FUN_00011ff6`, `DAT_00012250`; app1's is `DAT_...=0x20023b2c`). A merely-wrong base would only shift the returned
  bytes, not stop the pedal — so the Tiny Stomp most likely runs a firmware build whose memory layout differs from the
  Dual Stomp / Lite images in `images/` and `analysis/`. We cannot predict its layout from the images we have.
- **Solved: it runs "jme3", and the first read faulted the chip.** With jme3's base `0x200230a8`, `dump`'s first
  request (made for master's `0x20023b2c`) lands at `0x5FFFF57C`: 0xA84 bytes *below* flash, in unmapped memory.
  So the stall was a wrong base after all. It was not an unknown build. Checked one read at a time (2026-12-09,
  `tools/fwread` `probe`):
  1. `probe intended`: the stock in-bounds user-amp read (offset 0). Normal reply (header, 136 zero bytes).
  2. `probe 200230a8 60010000`: the unit config. The reply starts exactly at `BOOT JME=3`, so the base is
     `0x200230a8` and **model 3 = Tiny Stomp**. (With master's base the same request would have read `0x60010A84`.
     Either way, it stays inside flash.)
- **Backup:** `backup/tinystomp/dump1.bin` and `dump2.bin`, via `dump <out> 200230a8`. Each took 123 s, and the
  two are byte-identical (kept by the maintainer, not in the repository: a flash dump holds the unit's identifiers).
- **Same as the Dual Stomp:** both stock apps (master and jme3), everything from `0x600C0000` to the IR area, and
  the IR area. So one update file really does serve all three units. The units differ in which app they boot.
- **Different boot program** (`analysis/boot/tinystomp/first_stage_decomp.c`, `main` = `FUN_600047a0`):
  - normal boot copies **`0x3F000` bytes from `0x60080000`** (jme3), not `0x60040000`. Same ITCM target, same
    length, same entry (`*(u32 *)4`);
  - update mode (`FUN_60004810`, 16 samples 10 ms apart): **`GPIO1_19` and `GPIO1_14` low**, GPIO2_20 high. The
    Lite uses GPIO1_19 and GPIO1_20, so one footswitch is on a different pin. Presumably it is still "both
    footswitches at power-on", but that has not been tried yet;
  - the update-mode copy is the same (`0x30000` from `0x60020000`, m_dfu).
- **Also different:** the unit config (`BOOT JME=3`, plus `SORAN` at +0x120), the version-sector string at
  `0x6003E000` (`V1.1.0.x` vs `20201210`), and user-amp content.
- **Consequence for custom firmware:** on the Tiny Stomp an Open Stomp build has to sit at `0x60080000`. Our
  builds currently put the app at `0x60040000` (which the Tiny never runs) and, since v48, their **resource area at
  `0x60080000`**. That would overwrite the app the Tiny boots, so it would boot resource data and crash, recoverable
  only through update mode. **The gate now refuses this:** `nuxdfu.gate` fails any backup whose boot program does
  not copy from `0x60040000` (checked with v7-ui against all three backups: Lite and Dual Stomp pass, Tiny Stomp
  fails).
- **Hardware: same chip, different wiring (from the firmware alone, 2026-12-09).**
  - Same: the flash chip settings (FCFB), the SDRAM and clock setup (DCD), and the peripheral blocks both apps
    use (SAI audio, LPSPI, LPI2C, LPUARTs, ADC1/2, USB, FlexIO2). So the processor, memory and DSP headroom are the
    same.
  - Not set up by the Tiny's boot program (the Dual Stomp's sets them all up): the module buttons and their
    lights, the footswitch lights (GPIO2_4/7/9/11), the edit-dial press (GPIO2_24), the audio output enables
    (GPIO2_5/6) and Bluetooth power (GPIO2_10). It sets up only one pin the Dual's doesn't: GPIO1_14, which is
    ADC1 IN3 (the Dual Stomp's expression pedal).
  - jme3's own GPIO setup (`r_app2_jme3.c` ~line 4220): inputs GPIO1_9/14/17/19/20/21 and GPIO2_20; outputs
    GPIO1_10/15/16 and GPIO2_12/15/25. Its debounce routine (~line 4772) reads GPIO1_20, GPIO1_19, GPIO1_14,
    GPIO2_20 and GPIO1_9. That fits two footswitches, the edit-knob press and the encoder, but **which pin is which
    was unconfirmed**; measured below. jme3 switches GPIO1_15 on the same flag (+0x7e) that master uses for Bluetooth power
    (GPIO2_10), so on the Tiny, Bluetooth power is probably GPIO1_15.
- **Pin map, measured (2026-12-09, stock firmware, read-only).** Snapshot `tools/fwread` `regs <out> pins 200230a8`
  (`logs/regs-tinystomp-pins.txt`, compared with the Lite's `logs/regs-stock-audio.txt`), then `pins 90 200230a8`
  while each control was used (`logs/pins-tinystomp-1.log`):

  | Control | Tiny Stomp | The Lite's same pin |
  |---|---|---|
  | Left footswitch | GPIO1_14 (AD_B0_14), active low | ADC1 IN3: the Dual Stomp's expression pedal |
  | Right footswitch | GPIO1_19 (AD_B1_03), active low | a footswitch |
  | Edit knob press | GPIO1_20 (AD_B1_04), active low | a footswitch |
  | Edit knob turn | GPIO1_17 + GPIO1_21 (AD_B1_01 / 05), pull-ups | MOD / AMP lights (the Lite's knob: GPIO1_9 / 10) |
  | Master volume | analogue on AD_B1_07 (GPIO1_23 flipped as it turned): ADC1 IN12, to confirm | (the Lite: AD_B0_12, IN1) |

  So update mode (boot: GPIO1_19 + GPIO1_14 low) is still **both footswitches at power-on**. **Tested 2026-12-09:**
  held at power-on, the Tiny came up as the update loader (USB 9527:c157) and answered `stompflash.py info` with
  `20201210`, as the Lite does. Entering update mode rewrote the version page (`V1.1.0.x` -> `20201210`), the
  stock loader's normal behaviour (docs/PROJECT.md, 2026-12-06 correction), so the backup's version page is now out of
  date; the gate allows that sector to change.
  - **No lights** (the maintainer: the Tiny has none). None of the Lite's 14 light pins is an output.
  - **Outputs:** the Lite drives GPIO2_3..12, 14, 15, 23, 26, 27, GPIO1_11/17/21 and GPIO3_13/17; the Tiny drives only
    GPIO1_10, GPIO1_15, GPIO1_16, GPIO2_12, GPIO2_15, GPIO2_25 and GPIO3_13, all high. GPIO2_12, GPIO2_15 (power
    hold) and GPIO3_13 (data-flash chip select) match the Lite. **GPIO1_10, GPIO1_15, GPIO1_16 and GPIO2_25 are the
    Tiny's own**, in place of the Lite's audio output enables (GPIO2_5/6), GPIO2_8 and Bluetooth power (GPIO2_10).
    jme3 switches GPIO1_15 with Bluetooth's flag. Which of the others does what is open: keep all four high in a
    first build, as stock does.
  - **Battery: ADC1 IN7** (AD_B1_02), from its stock app (v61b; see docs/PROJECT.md): the Lite's IN2 reads ~0 here.
  - The rest of the pin setup (124 pads, select inputs, GPR) matches the Lite apart from about 10 pads.
- **Step 3 done (v61, 2026-12-09, offline):** `mkupdate solo --tiny` (fonts at 0x60040000, app at 0x60080000, the
  same binary), the gate's Tiny mode (`nuxdfu.boot_source`), `emu_solo_tiny`. Checked: each file passes only against
  the units it fits (Lite, Dual Stomp: solo; Tiny: `--tiny` or the official file).
- **One file for every model (build 68, 2026-12-10):** `--tiny` is gone. `mkupdate solo` writes the app at 0x60040000
  and the same bytes at 0x60080000 (each boot program copies one), the fonts at 0x600C0000 (stock DSP tables there
  before; Open Stomp never reads them); the update owns 0x60040000..0x60100000, still well short of the staged loader
  at 0x60180000. The gates (Python and Rust) require both slots identical and refuse the one-model files.
- **First flash (v61, 2026-12-09): works.** Screen, both footswitches, the knob, master volume, audio through and USB
  audio from a PC. Battery showed 0 % (fixed in v61b: IN7). Knob-only navigation (step 5): v62 (hold = Back, a menu on Home, Settings > Menu; docs/PROJECT.md).
- **Working rule for this unit:** still one command at a time, with the maintainer's OK.

## What we know

**From the maintainer** (both units are here, sent by SORAN):
- The boards are the same as the Lite's apart from the controls, and the screen is the same size on all three.
- **Full Dual Stomp** = the Lite plus a built-in expression pedal.
- **Tiny Stomp** has only the footswitches, a master volume knob and the edit knob. None of the other buttons
  (HOME, SYS, SAVE, G-EQ, the eight module buttons).

**From the stock firmware** (the Lite's backup and SORAN's V1.1.1 update; `analysis/`):
- **One update file serves all three pedals.** The update holds two apps: "master" at `0x60040000` and "jme3" at
  `0x60080000` (`analysis/firmware_report.md`), and the pin tables cover keys and lights the Lite doesn't have
  (`analysis/selector-checks.md`: 14 lights, some never wired on the Lite).
- **Each unit says what it is** in a per-unit config block at `0x60010000`, written at the factory and never by an
  update: it starts `BOOT JME=n` (the Lite: `BOOT JME=2`). Master reads it (`FUN_0000d178`) into a model byte
  (1, 2 or 3) and branches on it in a handful of places: DSP routing (`== 2`), screen layout values (`== 1`, `== 2`).
  So the Lite is model 2. Confirmed since: model 1 = full Dual Stomp, model 3 = Tiny Stomp.
- **The boot program on the Lite always copies the app from `0x60040000`** (`analysis/boot/README.md`). The Tiny
  Stomp's boot program copies from `0x60080000` instead ("jme3"; see the Tiny Stomp findings above).
- **Knobs:** stock reads ADC1 inputs IN1, IN2 and IN3 (`analysis/audio.md`). IN1 is master volume, IN2 is the
  battery (`drivers/power.h`), and IN3 doesn't move on the Lite. **IN3 is the first candidate for the expression
  pedal.**
- Update mode (both footswitches at power-on) is decided by the boot program on GPIO1_19 / GPIO1_20, with GPIO2_20
  high. On the Lite that is the footswitches; on the other units it is the same if their boot program is the same.

## Found on the full Dual Stomp (2026-12-09, read-only, stock firmware)

- **Backup:** `backup/dualstomp/` (two `fwread dump` reads, identical; not in the repository).
- **Boot program, update loader, version page and both stock apps are byte-identical to the Lite's.** So the boot rule
  (copy `0x3F000` bytes from `0x60040000`), update mode and the flash gate apply unchanged: `stompflash.py check`
  against this unit's backup passes for the current Lite build (v59h).
- **Unit config:** `BOOT JME=1` (the Lite: `BOOT JME=2`). Its first 4 KB (the fields the apps read) differ only in
  that digit. So model 1 = full Dual Stomp, model 2 = Lite, and 3 is most likely the Tiny Stomp.
- **Expression pedal = ADC1 IN3**, stock's third ADC result (`peek`, `logs/peek-dualstomp-1.log`): heel to toe
  59 .. 212 of 255 on this unit (not the full range: needs calibrating). IN1 = master knob (steady at 97 / 98), IN2 =
  battery (215).
- **The pedal's volume / wah button = key 15, GPIO1_15, active low, momentary** (high at rest, low while pressed; on
  the Lite the same pin reads low permanently, so it must only be used when the model is 1). No light changed with it.

- **Port status:** v59h was flashed on it 2026-12-09 and runs (audio, buttons, knob). v60 adds the pedal
  (`firmware/apps/v7-ui/expr.h`).

## The big risk: the boot region differs per unit

Everything that makes flashing safe on the Lite (the gate in `tools/stompflash.py`, `mkupdate.py solo`, the emulator
test of the predicted boot) rests on **this unit's** boot program: what it copies, from where, how many bytes, and the
update-mode check. The boot region is not in any update file, so each unit's has to be read from that unit.

If the Tiny Stomp's boot program copies "jme3" from `0x60080000`, a `solo` update (which only writes
`0x60040000..0x60080000`) would leave stock running there: harmless, but useless. If it differs in some other way,
the gate's predictions would be wrong for it. **So the first step on each unit is a read-only backup, and nothing
gets flashed until its boot program has been read and the gate taught about it.**

## Step by step

### 1. Backups (read-only, each unit, stock firmware)
1. Run the stock firmware (as shipped). Note its version.
2. `tools/fwread` `dump`: the full 16 MB, twice, compare. Keep both files private (`backup/<model>/`): they hold the unit's identifiers and SORAN's firmware.
3. From each: the boot region (`0x60000000..0x60010000`), the unit config at `0x60010000` (`BOOT JME=n`), and which
   app slot holds what.

### 2. Read each unit's boot program and config
1. Decompile its boot region as for the Lite (`analysis/boot/README.md`) and diff against the Lite's. Same bytes:
   nothing more to do. Different: find what it copies and the update-mode pins.
2. Record `BOOT JME=n` for each unit: that settles which model number is which.
3. Teach `stompflash.py` / `nuxdfu.py` the unit's boot program where it differs, and add an emulator test that boots
   the predicted flash for that unit (like `tests/emu_solo.py`).

### 3. Detect the model at run time
One build for all three: the app reads `BOOT JME=n` at start-up (the block is plain memory-mapped flash) and sets a
`model` value the rest of the code uses. On the Lite nothing changes. Unknown values behave as the Lite.
`mkupdate.py solo` stays the same, unless step 2 shows a unit boots from somewhere else.

### 4. Find the hardware on each unit (live, with the stock firmware and `peek`)
As was done for the Lite (`logs/peek-1.log`, read-only register reads over USB while pressing things):
- **Dual Stomp:** move the expression pedal and watch ADC1 IN3 (and the others); check for a toe switch on a GPIO.
- **Tiny Stomp:** the footswitch, knob and light pins; which of the Lite's pins are absent.

### 5. Full Dual Stomp (first)
Small, because everything else is the Lite:
- Read the expression pedal (ADC channel from step 4), with calibration in Settings (heel / toe), smoothing, and a
  dead band so it doesn't jitter.
- Assign it like a MIDI CC: the existing CC map (`apps/v7-ui/ccmap.h`, global and per preset) gets an "Expression"
  source, so any parameter can follow it, with min / max. Volume and wah as presets of that.
- A toe switch, if there is one: an action in Settings > Buttons.
- Home screen: a small expression meter when assigned.
- The Manager: the new settings.
- Test on the Lite in the emulator and the desktop harness (a fake ADC value), then on the Dual Stomp.

### 6. Tiny Stomp (second)
Bigger, because the UI is built around the Lite's buttons:
- **Navigation with the edit knob only:** turn to move, press to open / change, and an on-screen **Back** item (or
  press-and-hold = back) in place of HOME. Every page needs a way out without HOME.
- **On-screen buttons** for what HOME, SYS, SAVE and G-EQ did: a small menu on the Home screen (for example the gear
  becomes a menu: Settings, Save, Global EQ, Tuner, Looper, Drums).
- **Module buttons** (Gate .. Reverb pages and on / off): already reachable by selecting tiles on Home; the Stomp
  footswitch mode covers on / off live.
- Button combinations (Settings > Buttons) don't apply; hide the page.
- Lights: only what the unit has.
- The screen preview (`harness/ui_preview`) gets a Tiny mode so every page can be checked without the pedal.

### 7. Each port's first flash
Only after steps 1-4 for that unit, with the gate passing against **that unit's** backup, and with the maintainer's go for
that file. The first build should do as little as possible (start, screen, footswitches, audio through), so that a
problem is easy to tell apart.

## Questions for the maintainer
1. OK to start with step 1 (read-only backups with the stock firmware) on both units?
2. Expression pedal: which parameters matter most (volume, wah, delay mix, amp gain ...)? Should the wah be a new
   block?
3. Tiny Stomp: an on-screen menu in place of the buttons, or press-and-hold shortcuts on the knob, or both?
