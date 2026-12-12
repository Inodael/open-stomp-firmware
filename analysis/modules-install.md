# Installable effect modules and stereo (build 77, in progress)

Decisions (owner, 2026-12-11): everything open source (the SDK stays GPL-3.0, like the firmware, so effects built on it
are open too); anyone can install any module, unsigned (a module still can't crash the pedal: the sandbox, build 75);
the firmware's own effects are modules like any other (removable, replaceable); stereo ships with this.

## Module file, format 2 (`firmware/sdk/os/osfx_abi.h`)

- Header 128 bytes: format 1's 80, then `id[24]`, `author[16]`, `u16 version`, reserved.
- **id**: `[a-z0-9]` then `[a-z0-9._-]`, at most 24 bytes, e.g. `jane.fuzz-face`. The firmware's own: `os.<name>`
  (`os.chorus`, `os.red-comp`, ...). One installed module per id: installing an id again replaces it.
- **number** `osfx_number(id)` = `0x800000 | (FNV-1a(id) & 0x7FFFFF)`: what a preset stores as a block's type value
  (exact in a float). The firmware's own types keep their old small numbers in presets (0..9 OD/FX, 0..8 Mod, 0..4
  Delay, 0..4 Reverb), so every existing preset keeps working.
- **flags**: `OSFX_FLAG_RING_OUT` (as before), `OSFX_FLAG_STEREO` (new: takes and makes left and right).
- ABI 2 call: `chans` and `y[64]` after `x[64]`. `chans` 1: a mono block, x in and out (y unset; a stereo module
  may skip its right side). `chans` 2: stereo, x left and y right, in place; only for `OSFX_FLAG_STEREO` (where the
  chain is still mono, the host copies x into y first). A mono module only touches x.

## Stereo in the chain

Like Helix: the chain starts mono (the instrument input). A stereo module makes it stereo from there on. A mono block
after that gets the sum ((L + R) / 2) and its output goes to both sides. The amp, the cab and the drives are mono by
nature; the gate detects on the sum and gates both sides alike. The EQs, the output level, the global EQ and the
limiter (linked) run on both sides.

- `Settings > Audio > Output`: **Mono** (default: both outputs get the sum, as before this build) / **Stereo**.
- USB recording "Processed" follows the output: stereo when stereo. The looper stays mono (it records the sum).
- Factory effects in stereo: Chorus, Rotary, Mod Delay and the five reverbs have a right side of their own; Tremolo
  and the other delays keep a stereo input's sides apart (their repeats, fed the mix, go to both). Each one's left
  is its mono sound, bit for bit. How each does it: `firmware/sdk/README.md` (the firmware's own effects).
- Mono (the default) is build 76's sound, bit for bit (`tests/fxdsp_check.py`).
- `dsp_process` keeps its signature: the right output and tap are `dsp_params` fields (`out_r`, `tap_r`), with
  `out_stereo`, appended (`firmware/dsp/os_dsp.h`).

## Installing (flash store)

- `0x00700000..0x00900000` (2 MB, in the stock app's old resources, unused by this firmware and the boot program):
  64 places of 32 KB, one module each (largest factory module: 9.4 KB).
- A place: `struct fxstore_rec` (magic, state, size, crc, number, id) in its first 64 bytes, then the file.
- Factory modules stay in the firmware (the resource-area pack). Deleting one hides it (a list of ids in place 0);
  `fxrestore` shows them again. An installed module with a factory module's id is used instead of it.

## USB commands (text; strings percent-encoded: any byte outside `A-Za-z0-9._-` as `%XX`)

| Command | Reply |
|---|---|
| `fxlist` | `fxlist n=<count> store=<used>/<places> max=<largest file> format=<n> abi=<n>` |
| `fxinfo <i>` (0..n-1) | `fxinfo i= num= val= kind= flags= ver= where=factory\|installed\|hidden size= cost= id= name= author= knobs=<n> k0=<name>,<lo>,<hi>,<def>,<unit>,<taper>,<labels joined by ;> k1=...` |
| `fxput <len> <crc32>` | `ready`, then the file's bytes (as `upload`), then `ok fxput num= id=` or `err fxput <why>` |
| `fxdel <num>` | `ok fxdel` (installed: erased; factory: hidden) |
| `fxrestore [<num>]` | `ok fxrestore` (that hidden factory module shown again; no number: every one) |

kind: 1 OD/FX, 5 Mod, 6 Delay, 7 Reverb (`dsp/fx_engine.h` K_*). unit: `"", %, dB, Hz, ms, cents, semitones, ratio,
list` as 0..8. taper: 0 linear, 1 log.

## Presets and knobs

- A block's type key (`od_type`, `mod_type`, `delay_type`, `rev_type`, `drive2_type`, ...) holds the factory index or
  an installed module's number.
- An installed module's knobs, in its own units: the main blocks `od_m0..7`, `mod_m0..7`, `dly_m0..7`, `rev_m0..7`;
  the copies their `k` (the first 8). Picking a module sets its defaults.
- A preset whose module isn't on the pedal: the block plays dry and the pedal says which one is missing.
