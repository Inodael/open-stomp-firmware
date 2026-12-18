# Open Stomp

Custom firmware for the **SORAN Dual Stomp Lite, Dual Stomp and Tiny Stomp** guitar pedals, written from scratch: a
Neural Amp Modeler (NAM) amp, IR cab, effects, looper, tuner, drum machine, MIDI over USB and Bluetooth, a USB audio
interface, and a new screen UI.

It is free software (GPL-3.0) and an unofficial project: see the warning below before installing it.

---

## Warning: use at your own risk

**Open Stomp is an unofficial project. It is not made, endorsed or supported by SORAN, by Ji You Technology Co., Ltd
(the pedal's maker), or by anyone connected with them.** All product names belong to their owners.

Installing it replaces the software that came with your pedal. Read this before you do:

- **You can brick your pedal.** The install has safety checks (see [How it installs](#how-it-installs)), and the
  pedal's own update mode is never touched, so a bad install can normally be undone. "Normally" is not "always": a
  power cut at the wrong moment, a bug in the tools, or a unit that differs from ours could leave it unusable, and
  bringing it back may then need opening it and a flash programmer.
- **Your warranty is probably void** once you install anything that isn't official.
- **Loud noise is possible.** A bug in audio code can produce full-scale noise or feedback. Start at low volume, and
  never test with headphones on your ears or through a PA at gig volume.
- **Battery charging** is controlled by the firmware. It has been tested on few units. Don't leave the pedal charging
  unattended until you trust it.
- **Your presets, NAM models and IRs** are not kept in the stock format. Back up anything you care about with SORAN's
  own app before installing.
- It has been tested on **one** of each pedal: a Dual Stomp Lite, a Dual Stomp and a Tiny Stomp. Other units and
  hardware revisions are untested (see [Supported pedals](#supported-pedals)).

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED. IN NO EVENT SHALL THE AUTHORS OR
CONTRIBUTORS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, INCLUDING DAMAGE TO YOUR PEDAL, YOUR EQUIPMENT OR
YOUR HEARING, ARISING FROM THE USE OF THIS SOFTWARE. If you are not comfortable with that, don't install it.

---

## What it does

| Area | Features |
|---|---|
| Sound | Neural Amp Modeler (NAM) amp, IR cab with low / high cut, 10 OD/FX types, gate, parametric / 6-band / 10-band EQ, 9 modulation types, 5 delays, 5 reverbs, wah, global EQ |
| Chain | Fixed order (the 8 classic blocks) or a **free chain** per preset: up to 12 blocks in any order, with copies (up to 3 OD/FX, EQ, Mod and Delay; 2 Amps, Cabs and Reverbs) and a Split into two parallel rows |
| Presets | 100 presets, 4 scenes each (switched without a gap; tails ring on), a Preset page for chain type, clearing and saving |
| Live | Footswitch modes (Presets / Scenes / Stomp), tap tempo, tuner (both switches held), coloured footswitch lights |
| Extras | Looper (record / overdub / undo / redo, before or after the effects, about 135 s), drum machine (15 patterns) |
| Control | USB MIDI and Bluetooth MIDI in / out, program change, assignable CCs (global and per preset), MIDI learn, MIDI clock, expression pedals (the Dual Stomp's own, the Tiny Stomp's Exp / Ctrl jack, MIDI pedals and footswitches) |
| Audio I/O | USB audio interface (record the processed sound, play back from the computer), Bluetooth audio playback |
| Setup | Any action on any button or combination of buttons (Settings > Knob and Buttons > Button Shortcuts); switches that bring back earlier behaviour |
| Safety | DSP load shown on screen; overload protection, an overload guard when adding blocks, a grace period on preset changes |

Up to 100 NAM models and 100 IRs live on the pedal. They are loaded with **[Open Stomp Manager](https://github.com/JackMechem/open-stomp-manager)**,
the desktop app for Linux, macOS and Windows, which also installs the firmware, edits every preset and setting, mirrors
the pedal's screen, and backs up the pedal's data.

How to play it: the **[user guide](docs/guide/README.md)**, with pictures of every screen (also at
[open-stomp.dev/firmware](https://open-stomp.dev/firmware/)). What's new in each version: the **[changelog](CHANGELOG.md)**.

## Supported pedals

| Pedal | Status |
|---|---|
| SORAN Dual Stomp Lite (JME-02) | **Works.** Developed on it. |
| SORAN Dual Stomp (with expression pedal) | **Works.** Same firmware as the Lite; the expression pedal is volume / wah on its button, or mapped to any control, with calibration. |
| SORAN Tiny Stomp | **Works.** It has only the footswitches and two knobs, so the other buttons are on the screen: a menu on Home, Settings and Save icons on the Performance Home, and press-and-hold on the edit knob = Back. Its Exp / Ctrl jack takes an expression pedal or a footswitch. |

The maintainer tests each release on one unit of each; users run it on theirs, and on rebrands of the same hardware
(LEKATO ME-100, Strich Pipe Tones: see [Compatibility](https://open-stomp.dev/compatibility)). **One update file fits every model**, as SORAN's own does. Details, and how a port
to another model was done: [`docs/OTHER-PEDALS.md`](docs/OTHER-PEDALS.md). Have a different unit or revision? Please
open an issue with what you found.

## Installing

### With Open Stomp Manager (recommended)

Install [Open Stomp Manager](https://github.com/JackMechem/open-stomp-manager/releases) **0.11 or newer**, connect the
pedal (on SORAN's firmware V1.1.1) over USB and open **Install** (Settings > Firmware). The Manager downloads the
newest release, backs up the pedal's flash (your way back to stock), runs the safety check against that backup, and
installs the file through the pedal's update mode (USB cable plugged in, hold both footswitches while powering on: [details](docs/guide/install.md#entering-update-mode)). Later updates go the
same way and keep your presets, settings, NAM models and IRs.

**Betas:** new features come out first as pre-releases (`1.2.1-beta.1`, marked *Pre-release* on
[Releases](https://github.com/JackMechem/open-stomp-firmware/releases)), for trying them early. The Manager's Install
page offers the newest beta beside the stable release; choose **Update Channel: Beta** in its Settings to hear about
new ones. Betas may have bugs; going back to the stable release keeps your presets and models. See
[Betas](docs/guide/install.md#betas).

Step by step, with USB access on Linux and what to do if something goes wrong: **[Install](docs/guide/install.md)**
in the user guide. Each release file (`open-stomp-<version>.bin` on
[Releases](https://github.com/JackMechem/open-stomp-firmware/releases)) is built from its tagged commit by GitHub
Actions; its SHA-256 is in the release.

### Going back to stock

In the Manager's **Install** page, **Restore the Original Firmware** puts back everything the stock firmware used,
from your own backup; SORAN's official update file works too. The stock firmware overwrites part of Open Stomp's
storage, so the Manager first offers a data backup to put back later. Details: [Going back to stock](docs/guide/install.md#going-back-to-stock).

### From the command line (Linux, advanced)

The same steps with the tools in this repository. You need Python 3, Rust and [Nix](https://nixos.org) (to build).

1. **Back up your pedal's flash** with the stock firmware running:
   `cd tools/fwread && cargo run --release --bin dump -- my-backup.bin` (Tiny Stomp: add `200230a8` after the file
   name; the read address differs, and the wrong one makes the pedal hang until power-cycled).
2. **Build** (see [Building](#building)) and make the update file:
   `python3 -I tools/mkupdate.py solo firmware/build/v7-ui.bin -o open-stomp.bin`
3. **Check it** against your backup. It must end with `PASS: safe to flash.`
   `python3 -I tools/stompflash.py --backup my-backup.bin check open-stomp.bin`
4. **Enter update mode** (USB cable plugged in, hold both footswitches while powering on: [details](docs/guide/install.md#entering-update-mode)) and check that the pedal answers:
   `python3 -I tools/stompflash.py --backup my-backup.bin info`
5. **Flash.** It runs the check again and asks you to type `FLASH`:
   `python3 -I tools/stompflash.py --backup my-backup.bin flash open-stomp.bin`
6. Power-cycle the pedal.

`tools/oslink.py` then talks to the firmware over USB (status, commands, loading models and IRs).

### If something goes wrong

See [If something goes wrong](docs/guide/install.md#if-something-goes-wrong) in the guide. In short: update mode
keeps working whatever the app does, so a known-good build or the stock firmware can always be installed again.

## How it installs

The pedal has a boot program and an update loader that Open Stomp never changes. The boot program copies the app
into fast RAM and runs it; holding **both footswitches** at power-on enters SORAN's update mode instead, before any
app runs. Open Stomp's update file replaces only the app and its fonts (flash `0x60040000..0x60100000`); everything
below it stays as it was. So:

- **Update mode keeps working** whatever the app does, and you can always go back.
- Every update file is checked offline before it is sent: the flasher replays the exact USB reports through a model
  of the update loader against the backup of your pedal's flash, and refuses anything that would touch the boot
  program, the update loader or its staged copy (`tests/test_gate.py` proves it refuses each kind of bad file it
  knows). The same check is in the Manager (the `flasher/` crate) and in `tools/stompflash.py`.

Details: [`analysis/boot/README.md`](analysis/boot/README.md), [`analysis/selector-checks.md`](analysis/selector-checks.md)
and the development log, [`docs/PROJECT.md`](docs/PROJECT.md).

## Building

To change the firmware, start with **[CONTRIBUTING.md](CONTRIBUTING.md)** (setup, tests, conventions, trying a build
on a pedal) and the map of the source, [docs/dev/architecture.md](docs/dev/architecture.md).

Everything builds in a pinned Nix shell (ARM GCC, Python with the test tools):

```sh
cd firmware
nix develop -c make OUT=build build/v7-ui.bin     # the app
nix develop -c ../tests/run_all.sh build          # every test (about 35 s)
```

The version and build number are set in `firmware/version.mk`: see [`docs/VERSIONING.md`](docs/VERSIONING.md).

The tests build the DSP and UI for the desktop and run the real ARM binary in an emulator (Unicorn): audio paths,
the UI, the flash driver (against a model of the flash chip), USB, overload handling, the tuner and more. Tests that
need SORAN's update file or a pedal's backup are skipped without them (`run_all.sh` lists what it skipped). A screen
preview renders UI states to images: `firmware/harness/ui_preview`.

## Repository layout

| Path | What |
|---|---|
| `firmware/apps/v7-ui/` | The app: `main.c` (audio interrupt, settings, USB / MIDI commands), `chain.h`, `buttons.h`, `ccmap.h`, `lights.h` |
| `firmware/dsp/` | DSP: `os_dsp.cpp` (the chain), NAM engine, effects, looper, drums |
| `firmware/ui/` | Screen UI and tuner screen |
| `firmware/drivers/` | Hardware: audio codec / SAI, LCD, flash, buttons, power, Bluetooth |
| `firmware/usb/` | USB device (TinyUSB): serial console, audio, MIDI |
| `firmware/harness/` | Desktop builds of the DSP and UI, checks and the screen preview |
| `firmware/third_party/` | CMSIS-DSP, CMSIS-Core, TinyUSB, DaisySP, font licences |
| `flasher/` | The safety-checked flasher (Rust), used by Open Stomp Manager |
| `tests/` | Emulator and safety tests (`run_all.sh`) |
| `tools/` | `stompflash.py` (flasher + safety check), `mkupdate.py` (update files), `oslink.py` (USB console), `nam2os.py` / `ir2os.py` (models / IRs), `fwread/` (flash backup) |
| `analysis/` | Hardware and design notes, one per topic |
| `docs/` | The user guide (`guide/`, its screen pictures drawn by `tools/guide_screens.py`), the firmware's architecture for contributors (`dev/`), other pedals, versioning, the development log (`PROJECT.md`) |

The notes and the log refer to files that are **not in this repository**: SORAN's update files (`stock/`), flash
backups of the maintainers' pedals (`backup/`), and measurements, logs and captures from them (`logs/`, `builds/`).
They are SORAN's code or hold unit identifiers. The tools that need such a file take it as an option.

## Related projects

- **[Open Stomp Manager](https://github.com/JackMechem/open-stomp-manager)**: the desktop app (install, presets,
  settings, NAM models and IRs, screen mirror, data backup).
- **[open-stomp-lib](https://github.com/JackMechem/open-stomp-lib)**: the Rust library for the pedal's stock MIDI
  protocol, used by the Manager, `flasher/` and `tools/fwread`. Its documentation is at [open-stomp.dev](https://open-stomp.dev).

## To-do

- [ ] Tune the Mod / Delay / Reverb sounds and the EQ presets by ear.
- [ ] Drum machine: it works, but the stock one (real samples) sounds better. Open to anyone who wants to improve it,
      for example with sample-based kits (`firmware/dsp/drums.c`).
- [ ] Signed releases, so the Manager can check who made an update file, not only that it is consistent.

## Licence

Open Stomp is free software: you can redistribute it and/or modify it under the terms of the **GNU General Public
License, version 3** (GPL-3.0-only), as published by the Free Software Foundation; see `LICENSE`. Anyone who shares a
changed version, firmware files included, must share its source under the same licence.

It is distributed in the hope that it will be useful, but **without any warranty**; without even the implied warranty
of merchantability or fitness for a particular purpose. Installing it on a pedal is at your own risk: see the GPL's
sections 15 and 16.

`flasher/` (the safety-checked flasher, also used by Open Stomp Manager) is licensed under **MIT or Apache-2.0**, at
your option, like the Manager and open-stomp-lib (`flasher/LICENSE-MIT`, `flasher/LICENSE-APACHE`).

Third-party code keeps its own licence: CMSIS-DSP and CMSIS-Core (Apache-2.0), TinyUSB and DaisySP (MIT). The screen
fonts are Barlow (SIL Open Font License 1.1) and DejaVu Sans Mono (Bitstream Vera licence). See
`firmware/third_party/README.md`.

SORAN, Dual Stomp and Tiny Stomp are names of their owner; Open Stomp is not made, endorsed or supported by SORAN.
