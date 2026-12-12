# Open Stomp effect SDK

A small C++ library for writing pedal effects: one struct per effect, knobs as members, building blocks for the
DSP. Header-only, no heap, no libm. The same source is meant to build into the firmware, into a loadable module
for the pedal, into a desktop tool and into the browser demo. So far it builds into the firmware's test harness, into
the desktop tool (`tools/osfx.py`) and for the pedal's processor (status below). Loading effects onto the pedal comes
next.

```cpp
#include "os/osfx.h"

struct Tremolo : os::Effect<Tremolo> {
    static constexpr os::Info info = os::Info{"Tremolo", os::Kind::Mod}.id("jane.tremolo").author("Jane");
    os::Knob rate{"Rate", 0.5f, 15, 5, os::Unit::Hz, os::Taper::Log};
    os::Knob depth{"Depth", 0, 1, 0.6f, os::Unit::Percent};
    os::Lfo lfo;

    void block() { lfo.block(rate, n(), fs()); }
    float sample(float x) { return x * (1 - depth * (0.5f + 0.5f * lfo.next())); }
};
OS_EFFECT(Tremolo)
```

## Trying it on a computer

`tools/osfx.py` builds an effect from its header and plays recordings through it, as the pedal would. It needs
`g++`, Python with numpy and soundfile, and for `bench` the firmware's toolchain (`nix develop` in `firmware/`).

```sh
tools/osfx.py new "Fuzz Box" --kind drive --author Jane   # fuzz_box.h, a starting point (drive, mod, delay or
                                                   # reverb; its id: jane.fuzz-box)
tools/osfx.py info fuzz_box.h                      # its knobs, size and memory
tools/osfx.py run fuzz_box.h di.wav out.wav gain=0.8 tone=30%
tools/osfx.py run fuzz_box.h di.wav out.wav gain=0:1    # sweeps Gain across the file
tools/osfx.py compare fuzz_box.h di.wav pedal.wav --fit gain tone
tools/osfx.py bench fuzz_box.h gain=0.8
tools/osfx.py build fuzz_box.h                     # fuzz_box.osfx: the module file the pedal loads
```

- **run** plays a 48 kHz recording through the effect, switched on and settled, with the pedal's knob glide.
  `--tail 3` adds three seconds of silence to hear a delay or reverb ring out. A stereo effect writes a stereo
  file (the recording on both sides); `--mono` plays it as a mono block instead.
- **compare** plays the same recording and measures how far the result is from `REF`: say, a real pedal recorded
  playing that recording. It lines up the timing and level first, then gives what's left in dB and the difference
  by octave. `--fit` searches the named knobs for the settings that come closest.
- **bench** builds the effect with the firmware's flags and runs it in the emulator of the pedal's processor. It
  gives instructions per block, code size and memory, with a rough share of the pedal's DSP. That share is only a
  guide: the firmware's own effects, measured on the pedal, take between 1,650 and 3,750 instructions per 1 %, so
  the true figure can be up to twice or half of it. A stereo effect is measured both ways: as a mono block, and
  stereo.

- **build** compiles the effect for the pedal and writes the module file (below). It then loads the finished file
  in the emulator, with only the module's own code and memory present. If the effect touches anything else, runs
  away or produces NaN, the build fails (a stereo effect: as a mono block and stereo). The same run measures its
  cost (as a mono block) and stack, which go into the file, with its id, author and version.

Knobs go by name, ignoring case and spaces. Percent knobs take `30%` or `0.3`; list knobs take a label
(`mode=vibrato`).

## Writing an effect

| You write | When it runs |
|---|---|
| `void init(os::Host &h)` | Once. Take memory here (`os::Ring line; line.init(h, 2048);`), set fixed filters |
| `void knobs_changed()` | At a block's start, when a knob has moved more than 0.2 % of its range (and before the first block). Work out coefficients here |
| `void block()` | At every block's start (LFOs, per-block values) |
| `float sample(float x)` | Per sample. Or instead: |
| `void run(const float *x, float *y, int n)` | The whole block (n ≤ 64, `y` may be `x`). Use it for oversampling or hand-tuned loops |
| `void sample(float &l, float &r)` | A stereo effect (below), per sample: both sides in place. Or instead: |
| `void run(const float *xl, const float *xr, float *yl, float *yr, int n)` | A stereo effect, the whole block |
| `void reset()` | When switched on again: back to silence, keeping what `init()` worked out. Without it the host makes the effect afresh, `init()` included. Write it when `init()` does heavy work, such as a diode table |

- **Knobs.** Declare them in the order the pedal shows them, up to 8. Each has a name, range, default and unit, a
  taper, and optionally `os::Glide::None` (a time knob the effect glides itself). For a switch, give a list of
  labels instead.
  - A knob reads as a float: the value glided once per block toward where the knob is.
  - `ramp(knob)` slides from the last block's value to this one's across the samples, for gains that must not
    step.
- **Info.** The name and kind (Drive, Mod, Delay, Reverb), plus options chained on
  (`os::Info{"Fuzz Box", os::Kind::Drive}.id("jane.fuzz-box").author("Jane")`):
  - `.id("jane.fuzz-box")`: what the pedal and presets know the effect by. `[a-z0-9]` then `[a-z0-9._-]`, at most
    24 bytes; start it with your name. Keep it once the effect is out: installing the same id again replaces it.
    `build` refuses an effect without one. A preset stores the id's number (`osfx_number`, `os/osfx_abi.h`).
  - `.author("Jane")`: at most 15 characters, plain ASCII.
  - `.version(2)`: 1 unless given; a newer version replaces an older one.
  - `.ring_out()`: the effect returns only its wet part. When switched off it stops being fed, and what it holds
    rings out (delays, reverbs).
  - `.warm(ms)`: after a restart, run this long silently before fading in, while the delay lines fill.
  - `.stereo()`: the effect plays left and right (below).
- **The host does the rest** (`os/slot.h`): On / Off fades, the restart, a tail ringing out, skipping an effect
  that is off. It does these the same way the firmware's own blocks do, folded into the effect's loop.
- **Rules.**
  - Floats only, with no `double` and no libm: use `os::` maths.
  - No heap, exceptions, RTTI or standard containers.
  - Memory beyond the struct comes from `Host::alloc`.
- **Speed.** Inside `sample()`, take ramps and other per-sample values before writing a delay line: after a write,
  the compiler re-reads the effect's members from memory.

### Stereo

The pedal's chain starts mono (the guitar). With Settings > Audio > Output on Stereo (the default since build 81), a stereo effect makes it
stereo from there on, and a mono block after it plays the two sides' mix, `(L + R) / 2`, to both sides. With
Output on Mono, every effect runs as a mono block.

A stereo effect says `.stereo()` in its Info and writes `sample(float &l, float &r)` (or the stereo `run`). It gets:

- both sides alike where the chain is still mono there (the host copies the left into the right);
- the two sides as they are after another stereo effect.

It may also write the mono `sample(float x)` or `run`: a mono block uses that and the right side's work is skipped.
Without one, a mono block runs the stereo one with `r = l` and keeps the left.

Make the left side the effect's mono sound and the right its partner, so that the mix still sounds right. The
firmware's stereo effects keep their left side bit for bit what they play as a mono block. Feed a delay or reverb
the mix of what comes in, and keep a stereo input's two sides apart in the dry path. `effects/chorus.h` (a second
LFO a quarter turn on) and `effects/hall.h` (a second orthogonal mix of the same lines) are examples; `tools/osfx.py
new --kind reverb` starts from one.

The module call (`os/osfx_abi.h`, ABI 2): `chans` 1 is a mono block (`x` in and out; a stereo effect may leave the
right side alone), `chans` 2 stereo (`x` left, `y` right, in place). Only a module flagged `OSFX_FLAG_STEREO` gets
`chans` 2.

## Building blocks

| Header | What's in it |
|---|---|
| `os/math.h` | `exp2 log2 sin cos tan pow10 sqrt`, `db_to_gain`, `lin`, `exp_map`, `table` (a curve over 0..1), pot tapers, `rc_hz(R, C)`, `note_ms(bpm, Note)`; shapers `sat soft_clip hard_clip knee_clip asym_clip`; `Noise` |
| `os/filters.h` | `LowPass1` (with `hp()` for the high part of the split), `HighPass1`, `Biquad` (low/high/band-pass, notch, all-pass, peak, shelves), `Svf`, `Allpass1`, `DcBlock` |
| `os/delay.h` | `Ring` (power of two, linear and cubic reads), `DelayLine` (fixed length with taps), `Comb`, `allpass()` |
| `os/mod.h` | `Lfo` (sine, triangle, square, saw; phase offset), `Envelope`, `Smooth` |
| `os/dynamics.h` | `Compressor` (peak follower, soft knee, make-up; `prime()` starts it at the playing level), `Gate` |
| `os/pitch.h` | `Heads` (two crossfading read heads: reverse delays), `Shifter` (pitch by a ratio: detune and small intervals; at an octave its pitch wavers, see the header) |
| `os/reverb.h` | `Fdn<N>` (feedback delay network: Hadamard mixing, damping, decay time, wobbling lines), `hadamard<N>`, `decay_gain` |
| `os/oversample.h` | `Oversample4`: 4x around a shaper, with the firmware's anti-alias filter |
| `os/circuit.h` | Parts for effects written from a schematic, in volts: `DiodeClipper` (a resistor into a diode pair, solved exactly from the diode equation into a table), diode models (`diode::Si`, `Ge`, `LedRed`, or your own), `Curve<N>` (any curve, tabulated), `Slew` (an op-amp's slew rate) |
| `os/slot.h` | The host's side (the firmware uses it; effects don't) |

### DaisySP

[DaisySP](https://github.com/electro-smith/DaisySP) (Electrosmith's DSP library, MIT, in `third_party/DaisySP`)
works in an effect too: include `os/daisy.h` and use its parts as members, next to `os::` ones.
`effects/auto_wah.h` is an example:

```cpp
#include "os/osfx.h"
#include "os/daisy.h"

struct AutoWah : os::Effect<AutoWah> {
    static constexpr os::Info info = os::Info{"Auto Wah", os::Kind::Drive}.id("sdk.auto-wah").author("Open Stomp");
    os::Knob wah_amount{"Wah", 0.0f, 1.0f, 0.6f};
    daisysp::Autowah wah;

    void init(os::Host &) { wah.Init(fs()); }               // DaisySP's Init(sample rate)
    void knobs_changed() { wah.SetWah(wah_amount); }         // its setters, when a knob moves
    float sample(float x) { return wah.Process(x); }
};
OS_EFFECT(AutoWah)
```

`tools/osfx.py` compiles DaisySP once (for the computer and for the pedal) and links in only the parts an effect
uses. What's different from the `os::` parts:

- DaisySP calls the C maths library (`sinf`, `powf`, `expf`, ...). A module carries the functions it uses: the
  auto wah is 6 KB, about 4 KB of it maths library. Those calls are also slower than `os/math.h`, so keep them
  out of per-sample code where you can.
- Its `DelayLine<float, N>` holds its buffer inside the effect: N floats of the module's memory, used or not.
  `os::Ring` takes only what `init()` asks for.
- Its parts don't glide: set them from `knobs_changed()` (an `os::Knob` glides by itself).

Porting an effect written for a Daisy pedal (Petal, Terrarium, ...): the body of its audio callback's loop becomes
`sample()` or `run()`, its knobs become `os::Knob` members, and its `Init(sample_rate)` calls go in `init()`. Leave
out its footswitch and LED code: the pedal switches the block on and off, with fades and tails, itself.

## Modules: effects the pedal loads

A module file (`.osfx`, laid out in `os/osfx_abi.h`) holds an effect's compiled code, its knob list, its data and
a list of the words to adjust for where it is loaded. It also records the memory, stack and cost it needs, its id,
author and version, and whether it is stereo, with a CRC over the whole file. Format 2 (build 77: a 128-byte header,
ABI 2's `chans` and right side); the pedal refuses any other format or ABI. `os::Slot` is built into the module (`module/entry.cpp`), so a module does On / Off,
tails and restarts the way built-in blocks do.

On the pedal (`drivers/modfx.c`), the loader checks a file (format, CRC, every relocation) before writing
anything. It puts the code in a module area of ITCM and the effect's memory in module RAM. Every call into a
module runs it **unprivileged**: the MPU lets it read and run code, and write only its own RAM. The firmware
itself runs privileged as before, so interrupts that arrive while a module runs aren't affected. A module that
goes wrong is switched off and its block passes the dry signal; the pedal carries on. "Wrong" means any of:

- a write or read outside its RAM, an undefined instruction, a jump into firmware code: caught by the fault
  handler;
- running too long: 1 ms a block, or 1 s to start, checked from the 6 kHz audio interrupt;
- NaN or infinity in its output.

A module starts from the main loop, still unprivileged, and the DSP can interrupt it: a slow `init()` doesn't
drop the audio.

`tests/modfx_check.py` tests this on QEMU's Cortex-M7 board, with the pedal's MPU layout and interrupt
priorities:

- **Same output:** three effects give bit-for-bit the output of the same file in the desktop emulator, one of
  them started while the DSP kept interrupting, and one (the DaisySP auto wah) using the C maths library.
- **Misbehaving modules:** a test module (`tests/data/modfx/crimes.h`) tries eleven things that would hurt a
  pedal. These include writing the firmware's memory, looping forever with interrupts "masked", putting its stack
  in the firmware's memory, calling firmware code and writing its own code. Each one switches that module off
  for the right reason, and the firmware's memory stays untouched.
- **Starting:** an `init()` that never returns is stopped at its limit while the DSP keeps running, and one that
  writes the firmware's memory is stopped too.
- **Damaged files** are refused.

### The firmware's own effects are modules (build 75)

Since build 75, every OD/FX, Mod, Delay and Reverb type is a module that the pedal loads when a block needs it. An
effect not in the chain takes no RAM, no code space and no CPU time.

- **Engines** (`dsp/fx_engine.h`): each type is the firmware's own code, fixed to that one type at compile time
  (`ModT<T>`, `DelayT<T>`, `RevT<T>`, `OdFxT<T>`), so a module carries only its own type's code.
- **Host** (`dsp/fx_host.h`): what `dsp/os_dsp.cpp` asks for, in each of its 11 effect slots (three OD/FX, three Mod,
  three Delay, two Reverb). On the pedal the host is `drivers/fxmods.c`: the main loop loads, and the DSP runs the
  module in the sandbox. On a computer (harness, the browser demo) it is `dsp/fx_host_builtin.cpp`: the same
  engines compiled in.
- **Type changes**: the old engine fades out over 8 ms, then the new one is loaded. On the pedal that takes a few
  milliseconds, so a block plays dry for that long after a type change or a preset load. A new OD/FX engine first
  settles for 25 ms, unheard, so it comes in without a click.
- **Build** (`tools/fxmods.py`, run by `make`): 29 modules from `dsp/modules/engine.cpp`, each checked in the
  desktop emulator. They go in one pack (159 KB) in the resource area. Each module is 2 to 9.3 KB. Their ids are
  `os.<name>` (`os.chorus`, `os.red-comp`, ...), their author Open Stomp.
- **Stereo** (build 77, Output on Stereo): the left side of each is its mono sound, bit for bit; the right:
  - Chorus: a second LFO a quarter turn on. Rotary: the horn and drum as heard from the other side (the horn's
    delay swing and its level swing turned over, the drum's too).
  - Mod Delay: the right's repeats modulated the other way.
  - Room: Freeverb's right side (allpasses 23 samples longer, the combs' mix turned over in alternate lines).
    Hall: a second orthogonal mix of its eight lines. Plate and Shimmer: the difference of the plate's two outputs
    (the left: their sum). Spring: its two springs mixed the other way round.
  - Tremolo, Digital, Analog, Tape and Reverse Delay: their repeats (the delays, fed the mix) or their swing (the
    tremolo) go to both sides; a stereo input's two sides pass through apart.
  - The rest (every OD/FX type, Vibrato, Flanger, Phaser, Uni-Vibe, Env Filter, Detune) are mono blocks.
- **Memory**: the code pool is the ITCM after the firmware (77 KB; all 11 slots at their largest need about 60 KB).
  The modules' RAM is 4 MB of SDRAM from 0x80300000 (MPU region 15), which pushes the looper to 0x80700000.
- **When one fails**: the block plays dry and the screen names the effect and why. The `mods` USB command lists
  each slot's module, its size and how many times it has loaded, plus where a failed one stopped.
- **Tested** by `tests/fxdsp_check.py`. It runs the pedal's DSP chain on QEMU's Cortex-M7 twice, with the pedal's
  MPU and interrupt layout: once with every engine a module from the pack, once with them compiled in. The session
  covers every type of every block, On / Off, moving knobs, a free chain's extra instances, a preset change and
  instances leaving the chain. The two runs match sample for sample, both sides, with the output Mono and Stereo;
  Mono gives what build 76 gave, bit for bit.

## Status

The library covers every effect block: eight of the firmware's effects are rewritten on it in `effects/`, at least
one per block. Two checks compare them with the firmware's own code, and both are in `tests/run_all.sh`:

- **Sound** (`harness/sdk_check`): the same plucks and noise, with the knobs moved at random for 12 s.
  - Every effect but Red Drive matches the firmware's own bit for bit; Chorus and Analog Delay also when switched on
    and off through `os::Slot`.
  - Red Drive matches to -143 dB: the same maths, with a few roundings in a different order.
- **Cost on the pedal's processor** (`tests/sdk_cost.py`): built with the firmware's flags and run in the
  emulator. Instructions per 32-sample block, knobs still, including the host's side:

  | Block | Effect | Firmware's own | SDK |
  |---|---|---|---|
  | OD/FX | Red Drive | 31,668 | 30,566 (-3.5 %) |
  | OD/FX | Red Comp | 3,963 | 3,857 (-2.7 %) |
  | Mod | Chorus | 3,072 | 2,855 (-7.1 %) |
  | Mod | Phaser | 3,612 | 3,644 (+0.9 %) |
  | Mod | Detune | 5,353 | 5,535 (+3.4 %) |
  | Delay | Analog Delay | 3,451 | 3,614 (+4.7 %) |
  | Delay | Reverse Delay | 3,864 | 3,914 (+1.3 %) |
  | Reverb | Hall | 23,710 | 24,092 (+1.6 %) |

  The check fails above +5 %. Since build 77 the Analog Delay with its knobs moving is over: +5.3 % (it was +4.9 %),
  as the firmware's own got 20 instructions cheaper (the same code; the compiler lays it out differently now that
  it has a stereo loop beside it). Each effect compiles to 1.2 to 4.5 KB of code.

Besides the rewrites, `effects/rodent.h` is an example written from a circuit instead: the classic LM308
op-amp distortion, built part by part. That means a gain stage whose two RC legs and gain-bandwidth set the tone,
the op-amp's slew, silicon diodes to ground, and the passive filter. It costs about 34,000 instructions a block. It
isn't a measured model of any real pedal; `osfx compare --fit` is how to bring it closer to one.

`tests/osfx_check.py` tests the desktop tool. It checks that every template builds and plays, and that `compare
--fit` finds the knob settings behind a known recording.

Next:
- modules in the pedal's firmware: the module area and RAM, modules as Types in their block, storing them;
- installing modules from the Manager.

Licence: for now the firmware's, GPL-3.0. Whether the SDK headers get a permissive licence, so that module authors
can choose their own, is still open.
