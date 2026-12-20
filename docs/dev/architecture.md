# Firmware Architecture

How the Open Stomp firmware is put together, for anyone changing it: what runs where, where each part of the source
lives, and the steps for the most common changes. To set up, build and test, see
[Contributing](../../CONTRIBUTING.md).

The notes in [`analysis/`](../../analysis/) go deeper, one topic each (the audio codecs, the display, the boot
program, the free chain, modules, MIDI ...). Read the one for the area you change. Many source files also start with
a comment that explains them; that comment is the reference when this page and the code disagree.

## The hardware

The three pedals share one board design and one firmware file:

- an NXP i.MX RT1040 (Arm Cortex-M7);
- two audio codecs on SAI1 and SAI3, at 48 kHz;
- a 320 x 240 ST7789V screen on the SEMC bus;
- 16 MB of QSPI NOR flash and 32 MB of SDRAM;
- a Bluetooth MIDI module on a UART;
- knobs, buttons and footswitches on GPIOs and the ADC.

The model is read at start-up from the unit config in flash (`BOOT JME=n`: 1 the Dual Stomp, 2 the Lite, 3 the Tiny
Stomp). The Tiny Stomp has fewer buttons, other knob pins and a second copy of the app at another address. How the
other pedals were ported: [`docs/OTHER-PEDALS.md`](../OTHER-PEDALS.md).

## How it starts

SORAN's boot program (never changed by Open Stomp) copies 0x3F000 bytes from flash `0x60040000` into ITCM and jumps
to the reset vector there. Holding both footswitches at power-on enters SORAN's update mode instead, before any app
runs. An Open Stomp update file replaces only flash `0x60040000..0x60100000`: the app, its second copy for the Tiny
Stomp, and the resource area. That is why update mode keeps working whatever the app does
([`analysis/boot/README.md`](../../analysis/boot/README.md)).

`firmware/apps/common/startup.c` sets up the memory and calls `main()` in `firmware/apps/v7-ui/main.c`.

## What runs where

| Context | What it does |
|---|---|
| SAI interrupts | Move samples between the codecs and rings. Nothing else |
| The DSP interrupt (low priority, every 32 frames: 0.67 ms) | `proc()` in `main.c`: copies the parameters into a `struct dsp_params` and runs the chain (`dsp/os_dsp.cpp`); the looper, the tuner's input, USB audio. It also reads the knob and buttons (debounced), drives the footswitch lights' PWM and runs the overload guard |
| The main loop (`main()`, the end of `main.c`) | Everything that may take time: USB (TinyUSB), MIDI and Bluetooth input, the screen (`ui_refresh` every 50 ms), saving settings and presets, loading NAM models, IRs and effect modules, the tuner's analysis |
| Effect modules | Called from the DSP interrupt, but unprivileged, in a sandbox (`drivers/modfx.c`): a module that faults, runs too long or outputs NaN is switched off and its block plays dry |

Parameters are `volatile float` globals in `main.c`. The UI, USB, MIDI and the footswitches write them, through the
control layer (`ctl_*` in `main.c`) where a change has to be reported. The DSP reads them once a block and smooths
them itself, so any of them may change at any time.

## Memory

`firmware/apps/common/app.ld` lays out the memory and checks it when linking:

| Memory | What's there |
|---|---|
| ITCM (0x3F000 bytes, the part the boot program fills) | The app's code, then the effect modules' code pool. The link fails if less than 48 KB is left for the pool |
| DTCM | Data the audio path uses, and the stack. The link fails if less than 24 KB is left for the stack. Data only the main loop uses (lists, Settings, the EQ graph) goes in OCRAM (`OCRAM_BUF`, `UI_OCRAM`) |
| OCRAM | USB buffers (the first 8 KB, uncached), then `.ocram`: buffers and main-loop data. Both are zeroed at start, like `.bss` |
| SDRAM | The framebuffer (the first 1 MB), `.sdram` (1 MB), the tuner, module RAM (4 MB from `0x80300000`), the looper (from `0x80700000`) |
| Resource area (flash `0x600C0000`) | Fonts, `main.c`'s and `ui.c`'s read-only data, the packed effect modules, and `UI_COLD` code (Settings, the USB command line), read and run in place |

The resource area can't be read while the flash is being written (saving a preset). Code that an interrupt can reach
must not read it or run from it: put its tables in ITCM with `ITCM_RO`, and don't mark it `UI_COLD`.
`tests/res_check.py` checks both.

Code runs from the resource area only because the CPU caches it. `main()` turns the instruction cache on
(`icache_on`, build 105: the boot program turns both caches off), and the data cache is on by default (**CPU Data
Cache**). Without the instruction cache every instruction there is fetched over the 60 MHz flash bus, and a Settings
redraw took up to 2 s. While the flash is busy with an erase or program, the CPU may read ahead from it and get
garbage. So `flash.c` drops the resource area's cached lines (data and instructions) after every erase and program
(`flash_xip_base` / `flash_xip_len`, set by the app). Build 104 lacked both and crashed on a garbled veneer
address. The USB command `restest [n] [nofix|read]` checks this on a pedal: it erases a sector n times and compares
16 KB of the resource area, read in place, with the flash. It also clears the saved crash record.

`mkupdate.py solo` prints how full the app and resource areas are. Code space is the tightest budget: if a change
doesn't fit, look for data that can move to the resource area, or code that can become a module.

## Flash layout

| Range | What | Source |
|---|---|---|
| `0x60000000..0x60040000` | SORAN's boot program, its update loader (`0x60020000`) and the unit config: never written | |
| `0x60040000..0x60100000` | The app, its second copy and the resource area: written only by an update | `tools/mkupdate.py` |
| `0x60180000..0x60190000` | The update loader's staged copy: never written | |
| `0x60200000..0x60690000` | NAM and IR slots 11 to 100, presets 21 to 100 | `drivers/slots.h`, `drivers/presets.h` |
| `0x60700000..0x60900000` | Installed effect modules (63 places of 32 KB) | `drivers/fxstore.h` |
| `0x60EE0000..0x61000000` | NAM and IR slots 1 to 10, the last-used log, settings (two images: `0x60F59000`, then `0x60F5B000` for what doesn't fit), the crash record, each NAM model's Normalize (`0x60F5C000`, build 163), presets 1 to 20 | `drivers/slots.h`, `drivers/presets.h`, `apps/v7-ui/levels.h` |

`drivers/flash.h` lists the only ranges the firmware may erase or program. Presets and settings are stored as
key / value pairs by name, so presets keep working when the firmware adds or drops a parameter. One image holds
200 pairs. The settings use two: the global CC map and the first settings in the first image, the rest in the
second, which is erased while everything fits the first. New settings go at the end of `skeys[]`, so a firmware
that reads only the first image (build 108 and older) still finds the ones it knows.

## Source map

All paths are under `firmware/` unless they start with `tools/`, `tests/` or `docs/`.

### The app: `apps/v7-ui/`

| File | What it holds |
|---|---|
| `main.c` | The parameters and their defaults; `keys[]` (every preset parameter: key name, range, type); presets and scenes; the Settings variables, their rows (`g_*` tables, `LABELS` lists), the groups (`groups_def[]`) and `skeys[]` (every setting's key and range); the control layer (`ctl_*`); MIDI in; tap tempo; the audio interrupt's `proc()`; `main()` and the main loop's steps (`link_poll`, `inputs_poll`) |
| `blocks.h` | Each block's page: its rows (`struct ui_param`), the OD/FX, EQ, Mod, Delay and Reverb types' names and controls |
| `chain.h` | The free chain: copies of blocks, the Wah, the Split, adding and removing |
| `fxtypes.h` | The effect blocks' Type rows, from the registry of factory and installed modules |
| `buttons.h` | Settings > Knob and Buttons > Button Shortcuts: any action on any button or combination |
| `lights.h` | The footswitch lights' colours and PWM |
| `ccmap.h` | Assignable MIDI CCs and MIDI learn |
| `expr.h` | The Dual Stomp's expression pedal |
| `commands.h` | The USB / Bluetooth command line (`command()`); a feature's own commands are in its header (`cc_usb`, `chain_usb`, `btn_usb`, `fsl_usb`) |
| `crash.h` | Crash and hang records: saved to flash, drawn on the screen, read back over USB |
| `info.h` | Settings > Info and Reset > Info |
| `settings.h` | The Settings menu as shown (`groups_order`: per model), MIDI's switches and their stored masks, the dot for a changed setting (`set_isdef`), MIDI > Incoming and its CC editor, the MIDI monitor and the Developer pages |
| `icons.h` | The Settings cards' icons, made by `tools/mkicons.py` (do not edit) |
| `usb_descriptors.c` | USB descriptors (serial, audio, MIDI) |

`apps/v0-lights` to `apps/v6-usb` are the bring-up steps that first ran code on the pedal (lights, screen, meters,
audio, USB). `apps/common/` holds the start-up code, a small C library and the linker script. `selector/` is the boot
selector of the early layout that kept SORAN's app beside Open Stomp; the current `solo` update doesn't use it.

### The screen: `ui/`

| File | What it holds |
|---|---|
| `ui.h` | The UI's interface: `struct ui_param` (a row: name, value pointer, range, step, format, list labels), `struct ui_block`, `struct ui_group`, the formats (`UI_PCT`, `UI_DB`, `UI_LIST` ...) |
| `ui.c` | Every page: the status bar, Home and its tiles, block pages, response curves, preset lists, the Name page, Settings, themes |
| `tuner_ui.c` | The tuner screen |

The UI draws through `drivers/lcd.h` and doesn't touch hardware, so the same code runs in `harness/ui_preview`, the
emulator and the browser demo.

### The sound: `dsp/`

Hardware-independent C++ (no allocation, no hardware access, floats), built for the pedal and for the desktop
harness.

| File | What it holds |
|---|---|
| `os_dsp.h`, `os_dsp.cpp` | The chain: `struct dsp_params`, the blocks in order, the free chain and the Split, the output level, global EQ and limiter |
| `od_fx.h` | The OD/FX types |
| `fx_types.h` | The Mod, Delay and Reverb types |
| `os_fx.h`, `eq_design.h`, `os_math.h`, `os4_fir.h` | Shared filters, the EQ designs, fast maths without libm, the oversampling filter |
| `fx_engine.h` | Each effect type as an engine of its own (`Pick<kind, type>`): what a module carries |
| `fx_host.h` | What the chain asks of the host that runs the engines |
| `fx_host_builtin.cpp` | The desktop host: the engines compiled in (harness, browser demo) |
| `modules/engine.cpp` | One engine as a module; `tools/fxmods.py` builds one per type and packs them |
| `nam_a2.cpp` | The NAM engine (A2-Lite WaveNet) |
| `nam_light.cpp` | The Fitted Filter amp engine |
| `ir_conv.cpp` | The cab: partitioned convolution |
| `tuner.cpp`, `looper.c`, `drums.c` | The tuner, looper and drum machine |

### Hardware and storage: `drivers/`

| File | What it holds |
|---|---|
| `audio.c` | The codecs, SAI, the DSP interrupt |
| `lcd.c`, `lcd_text.c`, `font_data.h` | The screen and text (`font_data.h` is generated by `tools/mkfont.py`) |
| `flash.c` | Flash erase and program, limited to the ranges in `flash.h` |
| `presets.c`, `slots.c` | Presets and settings images; NAM and IR slots |
| `fxstore.c` | Installed modules, and the registry of every module the pedal knows |
| `fxmods.c` | The pedal's host for effect engines: loads modules into the code pool and module RAM |
| `modfx.c` | The module loader and sandbox (MPU, unprivileged calls, time limits) |
| `ble.c` | The Bluetooth module |
| `power.c`, `adc.c`, `mem.c` | Battery and charging, the knobs' ADC, SDRAM memory types and cache |

### Other firmware folders

| Path | What |
|---|---|
| `usb/` | TinyUSB glue: serial console, USB audio, MIDI |
| `include/` | Register definitions (`rt.h`, also where the version lives in the vector table), the battery table, the volume curve |
| `sdk/` | The effect SDK ([its guide](../../firmware/sdk/README.md)) |
| `harness/` | Desktop builds of the DSP and UI, and the checks `run_all.sh` runs; `qemu_*` are the QEMU test programs |
| `sim/` | The WebAssembly build for the website's demo ([`sim/README.md`](../../firmware/sim/README.md)) |
| `third_party/` | CMSIS-DSP, CMSIS-Core, TinyUSB, DaisySP and the fonts' licences |

### Tools: `tools/`

| Tool | What it does |
|---|---|
| `mkupdate.py` | Makes update files (`solo`: the one to use) |
| `stompflash.py`, `nuxdfu.py` | The safety check and the command-line flasher; a model of SORAN's update loader |
| `fwread/` | Reads a backup of the pedal's flash through SORAN's firmware |
| `oslink.py` | The USB console: status, commands, loading models and IRs |
| `nam2os.py`, `ir2os.py`, `namlight.py` | Converts NAM models and IRs into slot images; fits a Fitted Filter |
| `osfx.py`, `fxmods.py` | The SDK's desktop tool; the firmware's own effects as modules |
| `guide_screens.py` | The user guide's pictures, from the firmware in the emulator |
| `pedal_pty.py` | The firmware in the emulator as a serial port, for the Manager |
| `demo_flash.py` | The browser demo's flash image |

The Rust crate in `flasher/` is the same safety check and flasher for the Manager. `tests/test_flash_parity.py`
compares it with the Python tools.

## Common changes

### Add a setting

1. Add a `static volatile float s_<name>` near the other settings in `main.c`. Its default is the new behaviour.
2. Add it to `skeys[]` with its key and range. That alone saves it with the settings (by key), sets it over USB
   (`<key> <value>`) and lists it in the `settings` reply.
3. Add a row to the right `g_*` table (`struct ui_param`) and its help line to the `h_*` table beside it (a
   `_Static_assert` checks they are the same length). For a list, add its labels with `LABELS(...)` next to the
   others.
4. Use it.
5. If it brings back an old behaviour, say so in its comment and add it to the guide's
   [Switches back to the old way](../guide/settings.md#switches-back-to-the-old-way).
6. Add a check to `tests/emu_flash.py` if it changes what the pedal does.
7. Document it in `docs/guide/settings.md`, and add the setting to the Manager's `app/src/fwParams.ts` (its Settings
   groups mirror `groups_def[]` and the `g_*` tables).

Build 86 added one, "Delays at a load" (key `dly_keep`), together with Delay Sync: `git show 4ae3cec -- firmware/apps/v7-ui/main.c`
shows every place it touched.

### Add a control to a block

1. Add the value to `main.c`'s parameters, and to `keys[]` with its key, range and type tag (`od`: which type of
   the block it belongs to; the comment above `keys[]` explains the numbers). Presets store it from then on; an old
   preset gets the default.
2. If the DSP needs it, add a field to `struct dsp_params` (`dsp/os_dsp.h`), fill it in `proc()` in `main.c`, and use
   it in `dsp/os_dsp.cpp` or the effect's engine. Update the desktop harness if it sets that struct.
3. Add its row to the block's page in `blocks.h` (and to a copy's rows in `chain.h` if copies have it).
4. If scenes must not change it, add it to `key_scened()` in `main.c`.
5. Test it: a harness check for the sound, `tests/emu_flash.py` for presets and the UI.
6. Guide page and pictures; the Manager's `fwParams.ts`.

### Add an effect

Write it with the [effect SDK](../../firmware/sdk/README.md) first. It is then a module: anyone installs it from the
Manager, and the firmware doesn't change.

A new factory type (one built into the firmware) touches many places: the engine (`dsp/od_fx.h` or
`dsp/fx_types.h`), the type counts in `dsp/fx_engine.h`, `tools/fxmods.py` (its name, id and test values), `main.c`
(its keys and its knob array's new row), `blocks.h` (its name, its page and the type count: `OD_TYPES`, `MOD_N`,
`DLY_N` or `REV_N`; a build-time check fails if a knob array and its count disagree), the harness
checks, the guide and the Manager. To find every place, search for an existing type of the same block, for example
`git grep -n Detune`. A factory module's id (`os.<name>`) is stored in presets: never change one once released.

### Add a USB command

Add it to `command()` in `commands.h` (the `if (word(c, "..."))` blocks), or, for a feature with its own header, to
that header's `*_usb` function, and to the `help` reply at the end of `command()`. Replies
start with `ok`, or with `?` or `err` and the usage. The Manager's side is `app/src-tauri/src/fw_proto.rs`.
`tools/pedal_pty.py` passes commands straight to `command()`, so a new command works there too.

### Change the screen

Change `ui/ui.c` (or the rows in `main.c`, `blocks.h`, `chain.h`). Then:

- `tools/guide_screens.py` draws the guide's pictures again; commit the ones that changed. For a new screen, add a
  step (`shot("name")`) and use the picture in the guide.
- `harness/build/ui_preview <dir>` renders states with the desktop build, without the emulator.

### Change how the pedal behaves

Keep the old behaviour as a setting ([Add a setting](#add-a-setting)), with the new behaviour as the default unless
the maintainer agrees otherwise in the issue.
