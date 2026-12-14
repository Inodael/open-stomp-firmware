# Contributing to Open Stomp

Thanks for your interest in Open Stomp. You don't need a pedal for most of the work: the firmware builds and runs
its tests on a computer, in an emulator of the pedal's processor. You don't need to write C either: bug reports,
testing on your pedal, the user guide and new effects are all useful.

This page is the starting point. [Firmware architecture](docs/dev/architecture.md) is the map of the source, with
step-by-step notes for the most common changes.

## Ways to help

- **Report a bug or suggest a feature.** [Open an issue](https://github.com/JackMechem/open-stomp-firmware/issues).
  For a bug, give the pedal (Dual Stomp Lite, Dual Stomp or Tiny Stomp), the firmware's version and build
  (Settings > Info > Firmware), the Manager's version if it is involved, and the steps that lead to it.
- **Try the betas** on your pedal and report what you find ([Betas](docs/guide/install.md#betas)).
- **Tell us about your unit** if it differs from ours: another model, hardware revision or stock firmware version.
  Each pedal has been tested on one unit.
- **Improve the user guide** in [`docs/guide/`](docs/guide/README.md): fixes to anything unclear or wrong.
- **Write an effect** with the [effect SDK](firmware/sdk/README.md). An effect is a module that the pedal installs,
  so it needs no change to the firmware.
- **Write code.** The README's [to-do list](README.md#to-do) and the
  [open issues](https://github.com/JackMechem/open-stomp-firmware/issues) are where help is wanted.

For anything bigger than a small fix, open an issue first and describe what you plan to do, so we can agree on the
approach before you spend time on it.

## Which repository?

| Repository | What goes there |
|---|---|
| **open-stomp-firmware** (this one) | Everything that runs on the pedal with Open Stomp; its user guide (`docs/guide/`); the effect SDK; the safety-checked flasher (`flasher/`, also used by the Manager); tools for update files, models and IRs |
| [open-stomp-manager](https://github.com/JackMechem/open-stomp-manager) | The desktop app: its pages for a pedal on Open Stomp and on SORAN's firmware, the installer, its own guide |
| [open-stomp-lib](https://github.com/JackMechem/open-stomp-lib) | The Rust library for SORAN's stock firmware: its MIDI protocol, NAM and IR conversion for it, the protocol docs |
| [open-stomp-site](https://github.com/JackMechem/open-stomp-site) | The website, [open-stomp.dev](https://open-stomp.dev): the home page, Download, Compatibility and the browser demo. It copies the other repositories' docs in when it builds |

A firmware change the Manager should show (a new setting, a new control, a new USB command) usually needs a Manager
pull request too. Open both and link them to each other. The Manager has its own
[contributing guide](https://github.com/JackMechem/open-stomp-manager/blob/main/CONTRIBUTING.md).

## Setting up

Everything builds in a pinned [Nix](https://nixos.org) shell: the ARM compiler, `make`, a desktop compiler, QEMU and
Python with the packages the tests use (Unicorn, pyelftools, numpy, soundfile, Pillow). `firmware/flake.nix` defines
it for x86_64 Linux. Nix needs flakes turned on (`experimental-features = nix-command flakes` in `nix.conf`).

```sh
git clone https://github.com/JackMechem/open-stomp-firmware
cd open-stomp-firmware/firmware
nix develop          # a shell with everything; or prefix single commands with `nix develop -c`
```

The first test run downloads one file: open-stomp-lib's test NAM model, at a pinned commit, checked against its
SHA-256 and kept in `~/.cache/open-stomp/` (`tests/test_nam.sh`). Set `OS_TEST_NAM` to an A2 `.nam` file to use
another.

## Building

From `firmware/`:

```sh
nix develop -c make -j16 OUT=build build/v7-ui.bin
```

This builds the app (`build/v7-ui.elf`, `build/v7-ui.bin`, and its resource area `build/v7-ui-res.bin`) and, on
the way, the firmware's own effect modules (`tools/fxmods.py`, run by `make`). A build from scratch takes a minute
or two. `OUT` is the build directory; any name works (`OUT=build88`).

- Warnings are errors (`-Werror`).
- The linker script (`firmware/apps/common/app.ld`) checks the memory budget: the app's code must leave at least
  48 KB of ITCM for the effect modules, and the stack at least 24 KB. A change that adds code can fail here; see
  [Memory](docs/dev/architecture.md#memory).
- `make` with no target also builds the early bring-up apps (`apps/v0-lights` to `apps/v6-usb`) and the boot
  selector. They are not part of a release.

The version and build number come from `firmware/version.mk` ([Versions](docs/VERSIONING.md)).

To make an update file from a build (the file you install on a pedal):

```sh
nix develop -c python3 -I ../tools/mkupdate.py solo build/v7-ui.bin -o open-stomp-test.bin
```

It prints the version and build it carries, and how full the app and resource areas are.

## Running the tests

### Everything

Build first (`run_all.sh` does not build the firmware), then, from `firmware/`:

```sh
nix develop -c ../tests/run_all.sh build                   # every check, in parallel: about 35 s
nix develop -c python3 -I ../tools/guide_screens.py --check   # the guide's pictures match the UI
```

`run_all.sh` takes the build directory as its argument (default `build`). It builds the desktop checks
(`firmware/harness`), runs them and the emulator suites, and prints one line per suite and `ALL PASS` at the end.
Logs go to a temporary directory it names (set `LOGS` to choose one).

Some checks need files that are not in the repository: SORAN's update files, or flash backups of the maintainers'
pedals. Without them those checks say `skipped: private files missing`. That is expected; CI skips them too.

### What the suites cover

| Suite | What it checks |
|---|---|
| `chain_check`, `fx_check`, `od_check`, `eq_check`, `cab_check`, `ir_check`, `light_check`, `looper_check`, `drums_check`, `tuner_check` | The DSP code built for the desktop (`firmware/harness`): each block's sound, levels, switching, the tuner's readings |
| `sdk_check`, `sdk_cost`, `osfx_check` | The effect SDK: its rewrites of the firmware's effects sound the same and cost no more than 5 % more; `tools/osfx.py` works end to end |
| `modfx_check`, `fxdsp_check` | Loaded modules on QEMU's Cortex-M7, with the pedal's memory protection: the sandbox stops misbehaving modules; the chain sounds the same with every effect a module |
| `emu_flash` | The real ARM build in the emulator (Unicorn) with a model of the flash chip: presets, scenes, settings, slots, the UI and the USB commands |
| `emu_usb`, `emu_usb_audio`, `emu_overload`, `emu_mpu`, `emu_tuner`, `res_check` | USB enumeration and audio, overload handling, the memory protection setup, the tuner on the ARM build, no interrupt code reading the resource area |
| `test_gate`, `emu_solo`, `emu_solo_tiny`, `flash_parity` | The update file: the safety check refuses every kind of bad file it knows; the boot program's copy of the app works on both flash layouts; the Rust flasher agrees with the Python one |

To run one desktop check alone: `nix develop -c make -C harness`, then from `firmware/harness`, `./build/chain_check`
(or any other). Each emulator suite is a script, run from `firmware/` inside `nix develop`:

```sh
export OS_TEST_NAM=$(sh ../tests/test_nam.sh)        # the test model (emu_flash needs it)
python3 -I ../tests/emu_flash.py build/v7-ui.elf
```

The first lines of each file say what it does and how to run it.

The flasher crate has its own unit tests: `cargo test` in `flasher/` (it needs Rust and fetches open-stomp-lib).

### What CI runs

`.github/workflows/firmware.yml` runs on every push to main and on every pull request:

1. the build (`make OUT=build build/v7-ui.bin`);
2. `tests/run_all.sh build`;
3. `tools/guide_screens.py --check`;
4. the update file (`mkupdate.py solo`) and the safety check on it, against stand-ins for both flash layouts (the
   Dual Stomp / Lite and the Tiny Stomp).

Run steps 1 to 3 before you open a pull request.

### Other tools for checking a change

- **Hear it.** `firmware/harness/build/harness in.wav out.wav [key=value ...]` plays a recording through the DSP
  chain (the first lines of `harness/main.cpp` list the keys). For an SDK effect, `tools/osfx.py run`.
- **See it.** `tools/guide_screens.py` (without `--check`) draws the guide's pictures from the real firmware in the
  emulator. `firmware/harness/build/ui_preview <dir>` renders UI states with the desktop build of the UI.
- **Use it from the Manager without a pedal.** `tools/pedal_pty.py` runs the firmware in the emulator behind a
  serial port that the Manager connects to (its first lines say how).
- **Prove a refactor changes nothing.** `nix develop -c ../tests/dsp_exact.sh [REV]` (from `firmware/`) builds the
  DSP chain from a git revision (default `HEAD`) and from your working tree, runs the same session through both
  (mono and stereo, every effect type, a free chain with the Split) and compares the output byte for byte. For the
  app as a whole, the build is reproducible: `cmp` two `v7-ui.bin` files.
- **In a browser.** `firmware/sim/` builds the firmware for WebAssembly: the website's
  [Try it](https://open-stomp.dev/demo) page ([`firmware/sim/README.md`](firmware/sim/README.md)).

## Where things are

| Path | What |
|---|---|
| `firmware/apps/v7-ui/` | The app: `main.c` (parameters, settings, presets, scenes, USB commands, MIDI, the main loop), and headers for the block pages, the free chain, buttons, lights, MIDI CCs and the expression pedal |
| `firmware/ui/` | The screen: pages, drawing, themes, the tuner screen |
| `firmware/dsp/` | The sound: the chain, the effect engines, NAM, IR convolution, tuner, looper, drums |
| `firmware/drivers/` | Hardware and storage: audio, screen, flash, presets, model / IR slots, the module loader and sandbox, Bluetooth, power |
| `firmware/usb/` | USB (TinyUSB): serial, audio, MIDI |
| `firmware/sdk/` | The effect SDK |
| `firmware/harness/`, `tests/` | Desktop checks and emulator tests |
| `tools/` | Update files, the flasher, model and IR conversion, the USB console, the guide's pictures |
| `analysis/` | Notes on the hardware and on design decisions, one per topic |
| `docs/` | The user guide, versioning, other pedals, the development log |

More, file by file: [Firmware architecture](docs/dev/architecture.md).

## Conventions

These are the rules the code and its history follow. A pull request that keeps them is quicker to review.

- **Match the surrounding code.** C for the app, drivers and UI; C++17 without exceptions or RTTI for the DSP. Four
  spaces, lines up to about 120 columns. Don't reformat code you aren't otherwise changing.
- **Comments say why**, and name the build that changed something (`/* build 86: ... */`; older code says `v58`).
- **No allocation and no `double` in the audio path.** The DSP runs in an interrupt, on floats, with fixed memory.
  Code an interrupt can reach must not read the resource area: mark its tables `ITCM_RO` (`tests/res_check.py`
  checks).
- **Old presets and settings keep working.** Presets and settings are stored by key name. A new key gets a default
  that sounds or behaves as before; an existing key is never renamed or given a new meaning. A preset that lacks a
  key gets its default; a key the firmware doesn't know is ignored.
- **A change in how the pedal behaves gets a switch back.** When a feature changes something players already rely
  on, add a setting that brings back the old way. The guide lists them all in
  [Switches back to the old way](docs/guide/settings.md#switches-back-to-the-old-way).
- **Leave `BUILD` in `firmware/version.mk` to the maintainer.** Every change that is flashed or published gets its
  own build number, never reused ([Versions](docs/VERSIONING.md)), but two open pull requests would pick the same
  one, so it is set when yours is merged. For a test file on your own pedal, raise it locally.
- **The guide changes with the feature.** Update the page in `docs/guide/` that describes it. If the screen changed,
  run `tools/guide_screens.py` to draw the pictures again and commit them; add a step there for a new screen. CI
  fails when the pictures don't match the firmware.
- **Keep the Manager in step.** The Manager's `app/src/fwParams.ts` mirrors the firmware's blocks, keys, lists and
  Settings groups. A new or changed key, list entry or setting needs a matching change there, in a Manager pull
  request. If the release needs that Manager, raise `RECOMMENDED_MANAGER` in `version.mk`.
- **Never commit** SORAN's files, flash backups of a pedal, or logs and captures from one. They are the vendor's code
  or hold unit identifiers. `.gitignore` covers the usual places.

## Pull requests

1. Fork the repository and create a branch from `main`.
2. Make your change, with a test where it fits (`tests/emu_flash.py` covers most of what the app does; the harness
   checks cover the DSP), and the guide page and pictures.
3. Run the [checks](#what-ci-runs).
4. Open a pull request that says what changed and why. Link the issue ("Closes #12"). Say whether you tried it on a
   pedal (which model, which build) or only in the emulator.
5. If the Manager needs a change too, link its pull request.

One change per pull request is easier to review than several mixed together.

## Trying your build on a pedal

**This is the risky part.** A build that passes every test can still misbehave on real hardware. Read the
[warning in the README](README.md#warning-use-at-your-own-risk) and [Install](docs/guide/install.md) first. In short:

- **A pedal can be bricked.** The update file only replaces the app; the boot program and SORAN's update mode are
  never touched, so a bad build can normally be replaced by a good one. Normally is not always: a power cut during
  the install, a bug in the tools or a unit that differs from ours could need the pedal opened and a flash
  programmer.
- **Audio bugs can be loud.** Start at low volume. Never test with headphones on or through a PA.
- **Your warranty is probably void.**

How to do it safely:

1. Back up your pedal's flash while it runs SORAN's firmware, and keep the backup. The Manager's Install page makes
   it; on the command line, `tools/fwread` (see the README's [command-line install](README.md#from-the-command-line-linux-advanced)).
2. Raise `BUILD` locally (not in your pull request), so that Settings > Info tells your test file apart from a release.
3. Build, run every test, and make the update file with `mkupdate.py solo` (above).
4. Install it in one of two ways. Both run the safety check against your backup first and refuse a file that would
   touch anything but the app:
   - **Open Stomp Manager:** put the file in the Install page's Firmware folder (or choose it there) and install it
     as you would a release ([the Manager's guide](https://open-stomp.dev/manager/open-stomp#installing-it)).
   - **Command line (Linux):** `tools/stompflash.py --backup <backup> check <file>`, then `flash`, as in the README.
5. To go back, install a release the same way, or SORAN's firmware
   ([Going back to stock](docs/guide/install.md#going-back-to-stock)). If the pedal won't start, update mode
   (power off, hold both footswitches, power on) still works: see
   [If something goes wrong](docs/guide/install.md#if-something-goes-wrong).

Use `mkupdate.py solo` files only. Its `install` and `dev` modes are for the early boot-selector layout and embed
SORAN's image, so their files must never be shared. Never skip the safety check.

## Releases

Releases are made by the maintainer. In short ([Versions](docs/VERSIONING.md) has the details):

- `VERSION` (semantic versioning) and `BUILD` are set in `firmware/version.mk`, with `MIN_MANAGER` and
  `RECOMMENDED_MANAGER`.
- New features come out first as betas: a tag `v1.1.0-beta.1` on a commit whose `version.mk` says `1.1.0`. The
  stable release is tagged `v1.1.0` later, on its own build.
- Pushing a tag runs `.github/workflows/firmware.yml`, which builds and checks the file and makes a draft release
  with the file, its SHA-256 and a manifest the Manager reads. The maintainer checks the file on a pedal, writes the
  release notes and publishes it.

The website's docs follow the same split: [open-stomp.dev](https://open-stomp.dev) shows the guide from the newest
stable release, and [open-stomp.dev/beta/](https://open-stomp.dev/beta/) the guide from `main`. A guide change
appears in the beta docs once it is merged, and in the stable docs with the next stable release.

## Code of conduct and security

Everyone taking part follows the [Code of Conduct](CODE_OF_CONDUCT.md). Found a security problem? Please report it
privately, as [SECURITY.md](SECURITY.md) explains, not in an issue.

## Licence

Open Stomp is GPL-3.0-only (`LICENSE`). `flasher/` is MIT or Apache-2.0, at your option, like the Manager and
open-stomp-lib. Third-party code in `firmware/third_party/` keeps its own licence. By contributing, you agree that
your contribution is licensed under the licence of the part of the repository it changes.
