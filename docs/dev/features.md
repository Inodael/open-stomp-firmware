# Firmware Features: How and Why

Every feature of the Open Stomp firmware, how it works and why it was built that way. [Architecture](architecture.md)
says where things live. This page says what each part does and the reasons behind the choices, so a change can keep
what matters. The cleanup cycle ([the cleanup cycle](https://open-stomp.dev/contribute/cleanup-cycle)) updates this
page as it reaches each area.

Paths are under `firmware/` unless they start with `tools/`, `tests/` or `docs/`.

## Start-up and updates

### The app runs from ITCM, copied by SORAN's boot program

SORAN's boot program copies the app from flash `0x60040000` into ITCM (the Cortex-M7's tightly coupled instruction
memory) and jumps to it. Open Stomp never changes the boot program.

**Why:** ITCM runs at the core's full speed with no cache misses, so the DSP's timing doesn't depend on what else
ran. Leaving the boot program alone means update mode (both footswitches held at power-on) always works, whatever an
app does. A pedal can always go back to stock firmware.

**The cost:** the app's code must fit in ITCM next to the effect modules' code pool. The linker script
(`apps/common/app.ld`) fails the build if less than 48 KB is left for modules. Code space is the tightest budget in
the firmware.

### The resource area

Fonts, `main.c`'s read-only data and the packed factory effect modules live in flash at `0x600C0000` and are read in
place (XIP), not copied to RAM. `res_ok()` (`drivers/lcd_text.c`) checks at start-up that the area belongs to this
build.

**Why:** they don't fit in ITCM, and reading them in place costs no RAM. **The rule this creates:** flash can't be
read while it is being written, so nothing an interrupt can reach may read the resource area. Tables that interrupt
code reads are marked `ITCM_RO`. `tests/res_check.py` checks every build for this.

### Updates

`tools/mkupdate.py solo` builds an update file that writes only `0x60040000..0x60100000`: the app, the Tiny Stomp's
second copy and the resource area. It never writes the boot program, the update loader, the unit config or the user's
data, so an update can't make a pedal unbootable or lose its presets.

## Storage

### One guard for every flash write

`flash_erase_4k` and `flash_program` (`drivers/flash.c`) refuse any range that isn't wholly inside one of three
writable ranges (`flash.h`). Refusals are counted (`flash_refused`).

**Why:** a bug that computes a wrong address could otherwise erase the boot program or the update loader and brick
the pedal. Checking in the lowest layer protects against every caller, including future ones.

### Every write is read back

Saving a preset, a NAM/IR slot or an effect module erases, programs, then reads the flash back and compares it with
what was meant (`flash_same`). A mismatch is reported as a failed save, not a silent corruption.

**Why:** NOR flash can fail to program a bit (a worn sector, a write interrupted by power loss). Finding out at save
time lets the user retry; finding out at load time loses the data. `flash_same` reads through a 256-byte stack
buffer so no caller needs a buffer the size of the image.

### Presets store parameters by name

A preset image is `"OSPR"`, a version, a count, a CRC32, the name, then `key[16], float` pairs (`drivers/presets.h`).
Loading looks up each key. A key the firmware doesn't know is ignored. A parameter the preset lacks keeps its default.

**Why:** the firmware adds and drops parameters between versions. A fixed struct would make every old preset wrong
after any change; names keep presets working across versions in both directions. The CRC catches a damaged image,
which then counts as empty instead of loading garbage.

Pedal settings use the same image format (`settings_read`/`settings_write`) for the same reason.

### The "last used" log

The last preset loaded is appended as a 4-byte record to one 4 KB sector, which is erased only when full
(`preset_set_last`).

**Why:** rewriting a whole sector on every preset change would wear the flash. Appending wears it about 1000 times
less, and the newest record is simply the last one written.

### NAM and IR slots

100 NAM slots (16 KB) and 100 IR slots (32 KB). Each holds a 72-byte header (name, length, CRC, loudness) then the
payload (`drivers/slots.h`). A slot whose header isn't valid counts as empty.

**Why:** the header is enough to list slots without reading payloads. The CRC catches a damaged slot before it
reaches the DSP. The loudness value lets the amp block match levels between models.

## Safety: crashes, hangs and overloads

### Crash and hang records

A fault (from `apps/common/startup.c`'s fault handler) or a hang is saved to one flash sector and drawn on the
screen. A hang means the main loop showed no sign of life for 2 s while the SAI interrupt kept running
(`hang_watch` in `crash.h`). The record holds:

- the registers;
- the fault status registers;
- the active interrupts;
- the DSP load at the time;
- a word-by-word comparison of the running code in ITCM against the app's copy in flash.

The next start shows a saved record until the edit knob is pressed, then erases it.

**Why:** a pedal has no debugger attached on stage. A photo of the screen is enough to find the cause later. The record
is shown again at the next start because the screen may not work at the moment of the fault (a fault on the LCD bus).
The code comparison tells a software bug from corrupted code.

Three counters count as a sign of life: `main_beat`, `ble_beat` and `flash_beat`.

**Why:** long Bluetooth replies and long flash work (`flashcrc` of 1 MB) keep the main loop busy for seconds without
being stuck. Without these counters the hang watch took them for hangs.

The record holds the DSP load (issue #34) because a hang at high DSP load is usually the main loop starved by the
audio, not stuck in a loop. For a hang it is the DSP's share of the last 0.5 s, measured by the hang watch itself
(`audio_busy_cycles`): the main loop's own figure is from before it starved (issue #49's record said 89 %).

### The overload guard

Before switching a block on, the audio interrupt (`ovl_guard` in `main.c`) adds the block's cost to the load the main
loop last measured. If the sum would pass 92 % (`OVL_LIMIT`), the block stays off and the screen says why. Factory
blocks' costs are measured constants. An installed effect module is costed from its own header's `cost` field
(`ovl_mcost`, filled by `tv_sync` in `fxtypes.h`).

**Why:** the DSP interrupt has a lower priority than the audio and a higher one than the main loop. A chain that needs
more than 100 % of the CPU starves the main loop: the screen, buttons and USB stop. Refusing the block keeps the
pedal usable. Costing installed modules by their own header fixed issue #34: they had been costed as factory type 0,
so heavy modules passed the guard.

The guard can be switched off in Settings > DSP and Overloads > Overload Guard. Its limit (`OVL_LIMIT`, 92 %) is
Settings > DSP and Overloads > Guard Limit (`ovl_limit`, an index into `ovl_lim_tab`: 80 to 95 %; the table is
`ITCM_RO`, since the guard runs in the audio interrupt).

### Overload shedding in the audio driver

If the DSP falls more than 4 blocks behind anyway, `drivers/audio.c` drops the backlog, outputs 50 ms of silence
without calling the processor, then fades the next block in. The main loop then switches off the heaviest block that
is on (`overload_relief`), at most every 250 ms. With Settings > DSP and Overloads > Overload Protection on
**Lighten first** (the default, `s_ovl` 1) it first tries `overload_lighten`: the Amp to Light (Fitted Filter, when the model has Light
data) and a Cab longer than 21 ms to 21 ms, one step per overload; **Switch blocks off** (2) skips that, **Off** (0)
only shows the message. The saved value 1 was "On" before, so everyone who had it on gets Lighten first. The Amp's
switch to Light is a jump (`dsp_amp_light_jump`), not the usual 20 ms crossfade: during a crossfade both engines run,
which right after an overload overloaded again; the overload's silence and fade-in cover the jump. Within 1.5 s of a preset change the first overload is taken for the
switch itself and only shown ("DSP overload (preset change)"); a second one means the preset is too heavy and is
acted on at once (Settings > DSP and Overloads > Wait After Switch; off: every overload is acted on; its 1.5 s is
Wait Length, `ovl_grace_t`). Settings > DSP and Overloads > Act After (`ovl_delay`, 0 to 3 s, default at once) holds
Overload Protection back until overloads have gone on that long: `ovl_run_ms` is the first overload of a run (a gap
of more than 1 s starts a new one); until then each overload only shows "DSP overload".

**Why:** this is the second line of defence, for loads the guard didn't predict. Silence for 50 ms frees the CPU for
the main loop so the pedal stays controllable. The fade-in avoids a click when the processor resumes. Before issue
#49 the pedal excused every overload in the 1.5 s and then waited 1 s between switch-offs: a preset far too heavy
stuttered for seconds. Every overload after a switch-off comes from a chain still too heavy, so 250 ms is enough.

**Why Lighten first:** switching the Amp off changes the sound completely, while its Fitted Filter keeps it close at
about a third of the cost; the Cab's cost follows its length, and 21 ms keeps most of a cab's character.

### The DSP limit warning

`near_limit` (in `crash.h`, every 100 ms after the load is measured): a load above 92 % for 2 s shows "DSP near its
limit" once; it can warn again after the load went below 85 % or another preset loaded. Settings > DSP and
Overloads > DSP Limit Warning switches it off; Warn After (`ovl_warn_t`, 1 to 10 s) sets the 2 s. The 92 % stays fixed whatever the
guard's limit: it is about the pedal's real headroom.

**Why:** 92 % is the guard's default limit. Above it, a busier passage or one more block and the pedal drops out or starves
its screen; saying so early lets the player lighten the preset before it matters.

### Shedding for a starved main loop

A chain at about 98–100 % keeps up, so it never falls 4 blocks behind and the driver never counts an overload. The
main loop gets what is left, almost nothing: one pass took 1.5 s, then more than 2 s, and the hang watch saved a HANG
(issue #49, reproduced on a Dual Stomp with USB audio running). So every 0.5 s without a main-loop pass, `hang_watch`
works out the DSP's share of that time. Above 90 % it calls `audio_shed()`: the driver rests as at an overload (50 ms
of silence, counted in `overloads` and in `ovl_starved` on the status line), the main loop runs, and
`overload_relief` switches the heaviest block off as above.

**Why:** the protection that switches blocks off runs in the main loop, so it can only act if the main loop gets
time; near 100 % only the interrupt side can make room. The DSP's share decides it, so a main loop that is really
stuck (the DSP not busy) is still reported as a hang, and a preset loading with the DSP paused sheds nothing.

The DSP load (`dsp_cycles`, the status line's `dsp=` and `max=`) is measured per block. Measured per interrupt, as
before issue #49, a load near 100 % read as thousands of %: the interrupt then runs many blocks back to back.

## Audio engine

`drivers/audio.c`. Two codecs on SAI1 (clock master) and SAI3 (slave), I2S, 48 kHz, 32-bit samples.

- **Rings and priorities.** The SAI interrupts (priority 0x40) only move samples between hardware FIFOs and rings.
  Every block (32 frames by default, 0.67 ms) they raise a low-priority software interrupt (0xC0) that runs the DSP
  chain. **Why:** sample movement must never wait for DSP work, or the codecs under/overrun and click. Keeping the
  SAI interrupts tiny bounds their latency. The DSP's lower priority lets USB and the Bluetooth UART (0x80)
  interrupt it.
- **Output pre-roll.** The transmit side starts `block + 16` frames behind the DSP, so it never drains between
  blocks. Latency is about two blocks plus 16 frames plus the FIFO.
- **One clock for both codecs.** SAI3 is a slave on SAI1's clock, so its input (the Bluetooth module's audio, read
  with `audio_aux`) never drifts against the guitar input. Its reader is kept a fixed distance behind and put back if
  it strays, with no resampler.
- **Statistics.** Peaks, errors, starved frames, the DSP's cycles and overloads are counted (`audio_take`) for the
  status line and the Manager's diagnostics.

## The sound: the DSP chain

`dsp/os_dsp.cpp` (the chain), `dsp/fx_types.h` and `dsp/od_fx.h` (the effect types), `dsp/fx_engine.h` (a type as
an engine), `dsp/nam_a2.cpp`, `dsp/nam_light.cpp`, `dsp/ir_conv.cpp`. Everything under `dsp/` is
hardware-independent: the same code runs on the pedal, in the desktop harness and in the browser demo.

- **One block every 0.67 ms.** The chain runs on 32 samples at a time, in floats, with no allocation. **Why:** small
  blocks keep latency low; floats keep the algorithms readable; no allocation means nothing can fail at run time.
- **Every control glides.** Knobs, on/off switches and levels are read once a block and smoothed inside it, so the
  UI, MIDI or USB may change any parameter at any moment without a click. On/off switches are floats (0 or 1) so
  every control goes through the same path.
- **Order changes duck.** A new block order (or a new free chain, or the Mono/Stereo output switch) fades the chain's
  input and output out over 8 ms, switches while silent, then fades back. **Why:** moving a block while sound is
  inside it would click; ducking costs 16 ms of near-silence only when the order changes.
- **The free chain.** Up to 12 instances in any order, including copies of OD/FX, EQ, Mod, Delay and Reverb, a Wah
  and a Split. A block that leaves the chain gives its engine up and comes back from silence.
- **Split and Merge.** After a Split, the next blocks are marked row A or row B. Both rows start from the same
  signal; the Merge mixes them with a level and a balance-style pan each. **Why balance-style pans:** with A hard
  left and B hard right, each side hears its row exactly as it is.
- **Stereo output.** The chain starts mono. A stereo effect makes it stereo from there; a mono block after it plays
  the mix of the two sides. Where a block changes between mono and stereo, the width glides over 10 ms. With the
  Mono output setting the chain runs exactly as it did before stereo existed, sample for sample. **Why:** stereo was
  added without changing anyone's mono sound.
- **Type changes fade.** Changing an effect's type fades the old engine out over 8 ms, then asks for the new one,
  which comes in from silence (Mod, Delay, Reverb) or from the clean signal (OD/FX). **Why:** a new engine starts
  with empty lines and filters; jumping to it would click.
- **Every effect type is an engine.** `fx_engine.h` wraps each type in the same small interface (`start`, `process`).
  On the pedal each engine is a module (see [Effect modules](#effect-modules)); on the desktop the same code is
  compiled in (`fx_host_builtin.cpp`). **Why:** one source, so the pedal and the desktop sound the same, and the
  `ONLY` template parameter builds just one type's code into each module.
- **Tails at a preset change.** Delay and reverb tails ring out into the new preset by default; Settings > Sound >
  Tails Across Presets can cut them or keep the older behaviour (issue #1).
- **Off blocks cost nothing.** A block that is off and has faded out (or whose tail is below -100 dB) skips its
  processing. **Why:** the DSP budget is shared by the whole chain; an idle delay or EQ still cost about 0.5–0.7 % of
  it each, every block.
- **The safety limiter.** The last stage, after the output level and the global EQ, is a peak limiter at -1 dBFS,
  linked across the two sides. It is transparent below that level and only catches mistakes (a runaway feedback
  loop, a very loud model).
- **The NAM amp.** `nam_a2.cpp` runs the A2-Lite part of a NAM model: one WaveNet layer array. The weights and the
  layer history share one fixed arena; four samples share each tap's weights in registers. It is checked against
  NeuralAmpModelerCore's output (`harness/nam_check`). **Why A2-Lite:** it is what fits in about half of the CPU.
- **The Light amp.** `nam_light.cpp` is a cheap stand-in fitted to the loaded model on a computer
  (`tools/namlight.py`): a 512-tap filter, a curve, another 512-tap filter, at about a quarter of the model's cost.
  It lives in the memory the model leaves free. Native and Light crossfade over 20 ms.
- **The cab.** `ir_conv.cpp` convolves with the IR by uniformly partitioned overlap-save: 32-sample partitions, a
  64-point FFT, no latency beyond the block. Leading silence in an IR is trimmed at load. The Length setting uses
  only the first part of the IR and fades its last 32 samples with a half cosine.
- **Bit-exact refactors.** `tests/dsp_exact.sh` builds the chain from a git revision and from the working tree and
  compares their output byte for byte, so a cleanup can prove it changed nothing (see the cleanup cycle).

### The tuner

`dsp/tuner.cpp`. The audio interrupt only filters and stores the dry input; the main loop analyses the newest 85 ms
about every 10 ms, in three stages:

1. the level, and a new attack (which restarts the history);
2. the coarse period at 12 kHz, by McLeod's normalised square difference function: the first strong peak, so a
   period twice too long is never taken (no octave errors);
3. the fine period at 48 kHz on the fundamental alone (low-passed at 1.3 x the pitch), refined at several multiples
   of the period to well under 0.1 cent.

The reading changes note only past ±60 cents (twice in a row) or after a new attack; the cents glide; the note is
held for 1.5 s after it stops. **Why the fine stage filters:** stiff strings (a bass's especially) have sharp upper
partials that pull the measured period sharp by several cents and drift as they die away.

### The looper and the drums

- **Looper** (`dsp/looper.c`): one mono loop in two 16-bit buffers in SDRAM, with one level of undo / redo. An overdub
  writes the loop plus the input into the other buffer for one lap, then the buffers swap: undo swaps back. A press
  that starts an overdub and is then held (undo) keeps what the overdub's start wrote over, so it can be put back.
- **Drums** (`dsp/drums.c`): five synthesised voices (kick, snare, two hi-hats, rim) of a few operations a sample,
  playing patterns written as text (`X` accent, `x` hit, `o` ghost, `.` rest). **Why synthesised:** samples would
  take flash and RAM; a few oscillators and noise take neither.

## The screen

`drivers/lcd.c`, `drivers/lcd_text.c`. ST7789V 320 x 240 on the SEMC bus.

- **Framebuffer and changed bands.** Drawing goes into a copy of the screen in SDRAM. Only 8-line bands that changed
  are sent. With "diff" on, a pixel that is written with its own colour doesn't mark its band. **Why:** sending the
  whole screen takes long enough to see; sending only what changed makes updates invisible and cheap.
- **DMA.** Changed bands go to the panel by DMA, one run per main-loop pass (`lcd_flush`), so the main loop doesn't
  wait for the bus. Drawing waits only if a transfer is reading the part it draws to ("whole frames"). The DMA is
  checked at start-up; if it fails it is dropped and the CPU sends instead. **Why:** a stuck DMA must not freeze the
  screen, so every wait is bounded.
- **Anti-aliased fonts.** Fonts are made by `tools/mkfont.py` as 4-bit coverage, run-length coded, and kept in the
  resource area. `lcd_text_aa` blends each pixel between the text and background colours. **Why:** smooth text at
  small sizes, with no RAM cost.
- **Crash-safe flush.** `lcd_flush_sync` sends everything with the CPU, and is safe from an interrupt, so the crash
  screen works even when the main loop is stuck.

### The pedal's UI

`ui/ui.c`, `ui/tuner_ui.c`, `ui/ui.h`.

- **The app describes, the UI draws.** The app gives the UI tables: the blocks (`struct ui_block` in
  `apps/v7-ui/blocks.h`), their rows (`struct ui_param`: a name, a pointer to the value, its range, step and format)
  and the Settings groups. The UI changes values through those pointers and knows nothing else about them. A block
  whose rows depend on its type gets them from a function (`variant`), so a type change shows a new page. **Why:** one
  set of variables is the truth for the DSP, presets, USB and the screen, so nothing has to be copied or kept in step.
- **Redraw only what changed.** Each part of the screen (the status bar, the preset name, each tile, each row, the
  footswitch bar, a page's panel, each meter) keeps a hash (FNV-1a) of what it last showed. `ui_refresh` runs every
  50 ms; it works out each part's hash again and draws the part only if the hash moved (`changed()`). A layout change
  sets `need_full` and everything is drawn again. **Why:** together with the framebuffer's changed bands, this keeps a
  refresh cheap and the screen free of flicker.
- **One handler per screen.** `ui_input(turn, press, back)` passes the knob to the handler of what is showing:
  Settings, the picker, moving a block, the Name page, the preset lists, Home, a scene being picked, the Split view,
  a value being edited, or a block page. **Why:** each screen's rules stay in one place and can be read on their own.
- **Knob only.** The Tiny Stomp has no HOME, SYS or SAVE buttons, so the app sets `knob_only`: a hold of the knob is
  Back, pages get an on-screen Back stop, and Home gets a menu icon. The other pedals can use the same mode.
- **Fast turning.** While a value is edited, a fast turn moves 3 or 5 steps at a time (Settings > Knob and Buttons >
  Fast Turning).
  Frequencies, Q and the cuts move in proportion, not in fixed steps, so the whole range is reachable.
- **Units.** `fmt_value` formats every value by its format (dB, Hz / kHz, ms, %, pan, cents, semitones, lists).
- **The tuner screen.** `tuner_ui.c` draws the note, the arrows, the cents meter, the strobe and the readout. Each is
  hashed and drawn on its own like the main UI. The strobe drifts at 8 px/s per cent, so even 0.2 cent shows as
  movement; it is anti-aliased per pixel so slow drift looks smooth.

## The app: controls, presets and settings

`apps/v7-ui/main.c` and the headers it includes (`blocks.h`, `chain.h`, `fxtypes.h`, `ccmap.h`, `buttons.h`,
`lights.h`, `expr.h`, `commands.h`, `crash.h`, `info.h`, `settings.h`, `icons.h`). The headers are included into `main.c`, not compiled on
their own: everything stays one compilation unit, so the compiler can inline across them and splitting a feature out
costs no code space.

- **One table of parameters.** Every preset parameter is an entry in `keys[]` (its name, a pointer to its value and
  its range); every setting is one in `skeys[]`. Presets, USB (`<key> <value>`), MIDI CC targets and the status line
  all work from these tables, and `ctl_set` clamps every value that comes in. **Why:** adding a parameter to the table
  makes it saveable, settable over USB and mappable to a CC at once. Presets store the names, so older presets load
  in newer firmware (see Storage).
- **Settings are saved 1 s after the last change.** **Why:** a turn of the knob is many changes; saving each would
  wear the flash and stall the main loop.
- **The Settings menu** (build 104; `groups_def[]` in `main.c`, `settings.h`, `ui.c`). A home of cards (a group with
  an icon from `icons.h`, made by `tools/mkicons.py`; 3 a row, scrolling by a row; a turn redraws only the cards
  that changed, a page's help bar only when the row changes), each a page of rows under section headings (`UI_HEAD`), with a
  help line per row (the `h_*` table beside each `g_*` table; a `_Static_assert` keeps them the same length). Rows
  that open another page are `UI_GO`; a row marked `UI_DEP` is indented and dimmed while the row above is off.
  `settings_defaults` keeps every setting's default (`set_default[]`), so the UI can put a dot by a changed row and
  say "Default" in a list (`set_isdef`). `groups_order` makes the shown copy (`groups[]`): no Expression Pedal card
  without a pedal, and on the Tiny Stomp no lights and a Menu section instead of the buttons. Looper, Drums and
  Tuner have no card: their settings are on their own pages (the tuner's as two chips). Settings Home: List (as
  before) shows the cards as a list. **Why:** 21 groups in one long list made settings hard to find; cards with a
  few named sections, and a line saying what a row does, make a setting findable without the manual.
  The tables are `const` and their functions `UI_COLD`, so the new menu costs flash, not RAM or ITCM (that code runs
  from flash through the CPU's caches: see architecture.md, "Memory"). Rows, lists, Info lines and the help bar share
  one set of margins (`SR_BX`, `SR_TX`, `SR_VR` in `ui.c`, from the mockup).
- **Developer tools** (`settings.h`). Pages of lines (`LINES`, a function per page) for testers: the pin monitor (every
  GPIO pad, its use if known, its mux mode or ADC reading), Find a Port (the pins that change between unplugged,
  plugged in and moved), a controls test, audio and battery readings, the MIDI monitor and the crash record. Save a
  Report keeps the pins and Find a Port's result for the USB command `report`. **Why:** porting to more pedals (the
  Tiny Stomp's exp / ctrl jack) needs pin data from units the developers don't have; a tester can now collect it on
  the pedal and send it with a bug report.
- **The main loop.** No RTOS: one loop polls everything. In order, it runs USB, effect-module loading, the link
  (`link_poll`: an upload's bytes, else a command line; MIDI in), the inputs at 100 Hz (`inputs_poll`: volume knob,
  expression pedal, footswitches and their lights, module lights, the edit knob, buttons, battery), settings saving,
  the chain, the pickers and Type rows, the tuner or the UI, and the screen flush. **Why:** the audio interrupt does
  everything time-critical, and every poller is cheap when nothing changed, so a plain loop is enough and easy to
  follow.
- **The audio interrupt's parameters.** `proc()` fills one `dsp_params` (by field name) from the variables for each
  audio block. Around the chain it does the tuner's crossfade, the looper before or after the chain, the Mixer's
  Guitar level, the drums, USB recording and playback and Bluetooth audio. **Why:** the DSP gets one consistent snapshot
  per block, and the main loop can change any variable at any time.
- **The free chain** (`chain.h`). A fixed chain is the eight blocks in order, each on or off. A free chain holds up to
  12 blocks in any order: the eight blocks' own instances and their copies (up to three OD/FX, EQ, Mod and Delay, two
  Reverbs), the Wah and the Split. A copy keeps only its type's knobs (`xk`), mapped from the main block's by `xslot`.
  **Why:** copies share the main block's rows and DSP code, so a new type works in every copy without extra code.
- **Type rows** (`fxtypes.h`). An OD/FX, Mod, Delay or Reverb's Type row lists the factory types that are installed,
  then the installed modules of that kind. A type that isn't on the pedal shows as "Missing" until another is picked.
  **Why:** the row is a view of the type value that presets hold, so presets keep working when modules come and go.
- **MIDI CCs** (`ccmap.h`). A global map and the preset's own map, the preset's replacing the global entries for
  the same CC. A CC drives any key over a range, linear, logarithmic (frequencies, rates, times), rounded (lists) or
  as a switch. Changes made on the pedal go out as the same CC. MIDI learn takes the next CC for the selected control.
  Since build 104 an entry can have its own channel (`ch`, 0: the receive channel), and MIDI > Incoming lists the
  fixed jobs and the entries; its editor (`cced_*` in `settings.h`) edits a copy of an entry, CC, channel, target and
  range, and `cced_poll` applies it.
- **MIDI out and the ports** (build 104, `main.c`). What goes out is a mask (`midi_mo`, key `midi_send`: preset,
  scene, blocks, tuner, tap, clock, mapped CCs) and the ports another (`midi_pm`, key `midi_ports`: USB, Bluetooth,
  thru); `midi_masks` keeps them in step with their switches. Send On (`midi_tx`) picks the channel, PC Offset
  (`pc_off`) shifts program changes both ways, `midi_clock_out` sends 24 clocks a beat at the tap tempo, and MIDI
  Thru passes a message from one port to the other. Every message in and out goes into a 32-entry ring for the MIDI
  monitor. The old key `midi_out` still works: off clears every message but the clock. **Why:** a switch per message
  lets the pedal fit a rig that only wants some of them; keeping `midi_out` keeps older Manager versions and scripts
  working.
- **Buttons** (`buttons.h`). Every action (Back, Settings, Save, Tuner, the module buttons...) has a set of buttons. A
  button that is part of a set of two waits briefly for the rest of the set, so pairs work without slowing single
  presses. Back and Settings always keep buttons, so the pedal can't be locked out.
- **Footswitch lights** (`lights.h`). Two-colour LEDs, mixed and dimmed by switching each colour on for part of every
  8 audio-interrupt ticks (187 Hz, no visible flicker). The colour follows the footswitch mode, the looper's state or
  the tuner.
- **Expression pedal** (`expr.h`). Read at 100 Hz, smoothed, calibrated heel to toe with a 3 % dead zone at each end.
  Two slots, A (volume) and B (the Wah's position), or any control through the CC maps.
- **USB commands** (`command`, `commands.h`). One line in, one line out. Long replies go out in pieces (`out_room`) so they never
  overflow the stack. A feature's commands live in its header (`cc_usb`, `chain_usb`, `btn_usb`, `fsl_usb`), next to
  the code they drive.

## Bluetooth

`drivers/ble.c`. A BLE-MIDI module on LPUART5 at 115200 baud, powered by a GPIO.

- **MIDI bridge.** In MIDI mode the module turns BLE-MIDI into a plain MIDI byte stream. `ble_midi` parses it into
  USB-MIDI packets, so the rest of the firmware handles Bluetooth MIDI and USB MIDI the same way.
- **Name.** The module is renamed "Open Stomp" at power-on. **Why:** the Manager tells the custom firmware from the
  stock one by this name.
- **The tunnel.** The Manager can use the USB serial command channel over Bluetooth: bytes go both ways in SysEx
  frames (`F0 7D 'O' 'S' ...`). Text from the pedal is numbered and the last 64 frames are kept, so the host can ask
  for a lost frame again. The pedal sends credits so an upload never overruns the module. **Why:** the module
  silently drops data it can't pass on, about 1–3 % of lines over BlueZ. Numbering and resending make the channel
  reliable. Credits keep the module's buffer from overflowing during uploads.
- **Paced sending.** The interrupt sends only bytes it has been allowed, at 3000 bytes a second with a small burst
  (`pump`, also called from the audio tick). **Why:** the module accepts 11.5 KB/s from the UART but delivers about
  1.8 KB/s over BLE and drops the rest.
- **Bounded waits.** Each wait for room is at most 300 ms, and once one has run out the rest of that main-loop pass
  doesn't wait. **Why:** a stalled link once made the main loop wait 9 s, which the hang watch took for a hang.

## USB

`usb/usb_board.c`, `usb/usb_audio.c`, TinyUSB.

- **Serial (CDC): the command channel.** The Manager, `tools/` scripts and the tests talk to the pedal through text
  commands (`command()` in `apps/v7-ui/commands.h`). `usb_write` sends long replies in pieces for at most 100 ms. **Why:** a reply
  longer than the 2 KB FIFO used to be cut off, and a host that stopped reading must not stall the pedal.
- **MIDI.** USB-MIDI packets, handled like Bluetooth MIDI.
- **Audio (UAC2).** The chain's output goes to the computer and the computer's playback is mixed into the output, as
  on the stock firmware. FIFOs connect TinyUSB's interrupt and the DSP interrupt, each with a single producer and a
  single consumer, so no locks are needed.
- **Host detection.** `usb_host_present` uses the port's connect status as well as "configured". **Why:** a charger
  never resets the bus, and the charging logic must tell a charger from a computer.

## Effect modules

`drivers/fxstore.c`, `drivers/fxmods.c`, `drivers/modfx.c`, `sdk/`. See also
[effect modules](../guide/effect-modules.md) and [the SDK](../../firmware/sdk/README.md).

- **Every effect is a module.** Factory effects are modules packed into the resource area; installed ones are `.osfx`
  files in flash (63 places of 32 KB). One registry (`fxreg_*`) lists both. An installed module with a factory
  module's id replaces it. **Why:** one code path for built-in and user effects, so user effects get the same
  treatment, and every pedal exercises the loader with the built-ins.
- **Install is two writes.** The file is written first, then its 64-byte record. The record is the commit. **Why:** a
  power loss mid-install leaves a file with no record, which is simply an empty place.
- **The sandbox.** A module runs unprivileged on its own stack, with the MPU allowing writes only to its own RAM. A
  fault, running too long (`modfx_tick` from the SAI1 interrupt), or NaN/infinite output ends the call, switches the
  module off and passes its block dry. **Why:** anyone can write and install modules. A bad one must cost its own
  block, never the pedal.
- **Relocation.** A module is linked at address 0. The loader patches its relocations (`relocate`) for where its code
  and data were placed. **Why:** modules load into whatever room is free in the code pool and module RAM.
- **Cost.** A module's header states its cost in instructions per block, which the overload guard uses (see above).
  `tools/osfx.py` measures it.
