# Changelog

What's new in each version of the Open Stomp firmware: new features, changes and fixes. Every release, with its
update file, is also on [GitHub Releases](https://github.com/JackMechem/open-stomp-firmware/releases). On the pedal,
**Settings > Info** shows the version you have and its build number.

New features come out first in betas: pre-releases like `1.1.0-beta.1`, for trying things early (see
[Betas](https://open-stomp.dev/firmware/install#betas)). This page lists what each stable version brings, and under
**Betas** what came in which beta.

## [1.2.2] - in beta

Not a stable release yet: these changes are in 1.2.2-beta.1 (build 168).

### Added

- **Normalize** (build 163): each NAM model's level, on the Amp page (and the second Amp's), -24 to +24 dB from the
  level stored in its file. **Learn Normalize** sets it from your playing: press it and play for 8 seconds, and the
  pedal measures how loud the model plays and levels it, so models whose stored loudness is off (clean, bass-heavy
  captures often play 3–4 dB quiet, line-out captures up to 6 dB loud) match the others. Turn it to adjust by ear; a
  double press goes back to 0 dB. It belongs to the model, not the preset: every preset and both Amps that play it use
  it. At 0 dB models play as before. **Settings > Sound > Normalize Level** sets how loud learning makes them and moves
  every normalized model together. USB: `normalize`. ([#98](https://github.com/JackMechem/open-stomp-firmware/issues/98))

### Fixed

- **Quiet models were capped** (build 163): a model's level match plus Output stopped at +12 dB, so models captured
  more than 30 dB below the -18 dB target stayed up to several dB too quiet. The sum now goes to +40 dB.
  ([#98](https://github.com/JackMechem/open-stomp-firmware/issues/98))

### Betas

- **1.2.2-beta.1** (build 168): Normalize, each NAM model's level, set by hand or learned from your playing, with
  Settings > Sound > Normalize Level; quiet models are no longer capped. Use it with Open Stomp Manager 0.13.2-beta.1,
  which shows Normalize on the Amp block.

## [1.2.1] - 2026-12-17

Build 161: 1.2.1-beta.1 as a stable release. Use it with Open Stomp Manager 0.13.1 (it doesn't show the new
settings yet: change them on the pedal).

### Added

- **Dials on block pages** (build 154): a block's controls you turn (gain, tone, mix, time...) are a line of dials,
  as in Open Stomp Manager, fixed under the block's card; the other rows (type, model, switches) scroll below them. The
  knob goes along the dials, then down the rows; a press edits a dial. A line under them shows the full name and
  value of the one the knob is on (build 155). Blocks with too many to fit in one line (the EQs) keep their sliders
  (build 155). ([#88](https://github.com/JackMechem/open-stomp-firmware/issues/88))
- **Double press for the default** (build 156): two quick presses on a block's dial or slider set it back to its
  default value (the type's default; an installed effect's own). **Settings > Knob and Buttons > Double Press
  Resets: Off** turns it off. **Settings > Appearance > Dial Position: Bottom** puts them at the
  bottom of the screen; **Block Controls: Sliders** keeps the rows with sliders (as before). ([#89](https://github.com/JackMechem/open-stomp-firmware/issues/89))
- **Settings and Save on the Tiny Stomp's Home** (builds 152, 153): the Performance Home shows a wrench and a floppy disk top
  left, on the row with the gear and the scenes. They do what SYS and SAVE do on the other pedals: the wrench opens
  Settings, the floppy disk the save list. **Settings > Knob and Buttons > Settings + Save Icons: Off** hides them. ([#87](https://github.com/JackMechem/open-stomp-firmware/issues/87))

### Fixed

- **The clean input was too bright** (build 157): the pedal's input circuit lifts the treble by about 8 dB (rising
  from about 1.3 kHz to 3.4 kHz), and the stock firmware takes that lift back out; Open Stomp didn't, so its clean
  signal, the USB dry recording and everything in the chain were brighter than on stock. The input now passes
  through the matching de-emphasis first, measured on all three pedals. **Settings > Sound > Input
  De-emphasis: Off** keeps the brighter sound of earlier builds. ([#90](https://github.com/JackMechem/open-stomp-firmware/issues/90))

### Betas

- **1.2.1-beta.1** (build 160): the input de-emphasis (the clean input as on stock), dials on block pages with
  the full name under them, a double press for a control's default, and Settings and Save on the Tiny Stomp's Home.
  Use it with Open Stomp Manager 0.13.0.

## [1.2.0] - 2026-12-17

Build 159: the 1.1.2 betas, as a stable release. Use it with Open Stomp Manager 0.13.0 to see all of it in the app.

### Added

- **The Performance Home** (#79, build 148): Home now shows the preset's number and its name as large as it fits, the scene, and
  the chain as a strip of small squares (in the block's colour while on, dark while off; a Split as two rows, dark with the signal going straight by while
  the Split is off). The
  knob starts hidden: turning it steps through the presets and loads the one it stops on (after about 0.3 s; Settings >
  Knob and Buttons > Turning on Home Loads: Each One loads every one it passes). A press shows it on the name; turning left moves
  it to the scenes and the gear, right to the chain strip, which opens the chain view (the Home before). HOME goes back one
  step; on the Performance Home with the knob hidden it opens the chain view, so HOME switches between the two;
  loading another preset hides the knob again. On the Tiny Stomp the chain
  view's top-left button is Back. **Settings > Appearance > Home Screen: Chain** keeps the chain as Home (as before).
- **Block icons** (#79, build 148): the chain's tiles show each block's icon in place of its name, a copy's number (Delay 2) in a
  small badge. **Settings > Appearance > Tile Labels: Names** shows the names (as before).
- **MIDI CC 70: Home view** (#79, build 150, missed from 1.1.2-beta.4): a value of 64 or more does what HOME does: on Home it switches between the
  Performance Home and the chain view, elsewhere it goes back to Home. MIDI > Incoming lists it with the other fixed jobs.

- **Looper** (build 140):
  - **A clean loop point**: a recording keeps the 20 ms before the press, and its end crossfades into what was played
    before that: no click where the loop goes round.
  - **Undo levels**: up to 8 (as many versions as fit: a 10 s loop holds 6 levels, the longest one); Looper page >
    **Undo: Last layer only** goes back to one. USB `loop redo`.
  - **Stop**: Immediate, Fade out (2 s) or End of loop.
  - **Record starts: When you play**: armed (state `arm`), it starts recording as the input passes -30 dBFS, with
    5 ms before it.
  - **Sync to drums**: starts and ends a recording on a bar; with the drums stopped, a bar's count-in; the drums stop
    and start with the loop.
  - **Overdub decay**: 1, 2, 3 or 6 dB quieter a lap while overdubbing.
  - **Half speed** and **Reverse** (Looper page; USB `loop half [on|off]`, `loop rev [on|off]`).
  - **The waveform** on the Looper page (USB `loop wave`: 240 peaks; status `loop_wave=` counts its updates).
  - **Loops over USB**: `loopread` (`looplen <samples> <most> <state>`), `loopread <sample> <count>` (base64
    int16), `loopload <samples>`, `loopwrite <sample> <bytes> <crc32>` + the bytes, `loopload done`: Open Stomp
    Manager's WAV save and load.
  - Status: `loop_levels=<undo>/<redo>`, `loop_play=` (reverse 1, half speed 2, stopping 4); `loop_undo=` keeps its
    meaning (bit 0 undo, bit 1 redo).
  - Settings keys `loop_stop`, `loop_sync`, `loop_auto`, `loop_decay`, `loop_undo`.
  - The loop is 0.09 s shorter at most (the ring takes its memory).
- **Two Amps and two Cabs** (build 139): a Free chain can hold a second Amp and a second Cab, each with its own model
  or IR (its own NAM and IR engine), Engine, levels, cuts and Length: **Amp 2**, **Cab 2** on Home; preset keys
  `amp2`, `amp2_model`, `amp2_in`, `amp2_out`, `amp2_mode`, `cab2`, `cab2_ir`, `cab2_level`, `cab2_lcut`, `cab2_hcut`,
  `cab2_len`, `pos_amp2`, `pos_cab2`; the status line's `nam2=` / `ir2=` while they are in the chain. The second Amp
  and Cab play exactly as the first with the same model and settings, and cost about a third more (their memory is
  slower), so the overload guard won't let two Native Amps on together; a Native and a Fitted Filter Amp, or two
  Fitted Filters, fit.
- **Amps and Cabs in the Split's rows** (build 139): any block but the Gate can go in row A or B now, so two amps can
  play side by side (`row_amp`, `row_cab`, `row_amp2`, `row_cab2`). A Per Preset footswitch can flip the second
  Amp's model or the second Cab's IR, as the first's.
- `slotname N [ir] <name>` (build 139): renames a NAM or IR slot in place. Only the slot's first 4 KB is rewritten,
  so the model, the IR and a model's fitted filter stay as they are, and nothing reloads. The Manager's Models & IRs
  page uses it.
- `upload <len> <crc32> keep` and `save N keep` (build 139): a model or IR is saved to a slot without the Amp or Cab
  switching to it, so importing doesn't change what you hear. Without `keep` they select it, as before.

- `preset_new N [free|fixed]` (build 138): a new preset in an empty one, as pressing it in the pedal's preset list
  (every value at its default; a free chain with no blocks, or the fixed chain), so the Manager can offer it when an
  empty preset is clicked.

- **Settings > Info > Battery and Power: Voltage**, to the millivolt. The battery is now also read at the ADC's full 12
  bits, so a load's small dip in voltage shows. Over USB, the status line has
  `bat_raw` and `bat_mvf`.
- **Expression pedals, several at once.** **Settings > Expression Pedal** lists your pedals (up to 8, all playing at
  once): the full Dual Stomp's built-in one, the Tiny Stomp's Exp / Ctrl jack, and any pedal or footswitch that sends
  MIDI over Bluetooth, USB or a MIDI interface. **Add a Pedal**, then move the pedal or press the footswitch: it
  listens to everything (MIDI and the jack) and adds what came. A pedal is then calibrated (**Calibrate**: rock it
  fully back and forward, **Done**) and asked for its footswitch (**Add Its Footswitch**: a toe switch, or one on its
  own cable; or **No Footswitch**). Each pedal has its own page: its position, **Calibrate**, its **States** (up to
  4, each moving its own controls), its controls with **Add Control** (go to the control, a block's row, its On / Off
  or a Settings row, and press it: you're taken back to its new row; each control has its own range, e.g. the delay
  mix up while the gain goes down), and up to two footswitches (**Add a Footswitch**, then press it: the pedal's toe
  switch, a MIDI one, the jack's): **Next State**, **Toggle Controls** (their own controls, each with an Off and an On
  value), or a footswitch's job, the Tuner, the footswitch mode. After **Add Control** the pedal goes to Home, its bar saying **Select a control and press it** until you do (HOME there cancels). The Preset page lists each pedal too, with its
  position and **Calibrate** (also while it follows the global mappings: the calibration is global), and this
  preset's controls. A state that moves the Wah's position switches
  the Wah on, the others off. The card now shows on every pedal (the Lite: **No pedals configured** until you add one).
  ([#64](https://github.com/JackMechem/open-stomp-firmware/issues/64),
  [#66](https://github.com/JackMechem/open-stomp-firmware/issues/66))
- **The full Dual Stomp's pedal** is **Built-in Pedal** on that list, always, set up as before: state 1 the volume,
  state 2 the Wah, its button stepping between them. Your slot A and B mappings are its states 1 and 2, and the old
  **Pedal Button** setting is its footswitch's Action. **Calibrate** is now: rock it fully back and forward, then
  **Done** (instead of a press at each end). ([#66](https://github.com/JackMechem/open-stomp-firmware/issues/66))
- **The Tiny Stomp's Exp / Ctrl jack works.** Plug in an expression pedal or a footswitch and **Add a Pedal**; the pedal
  tells which is plugged in (**Exp / Ctrl Jack**: Auto, Off, Expression, Footswitch), and notices at once when you
  unplug it. Both wirings work (Roland / Boss / M-Audio, and Yamaha / Korg with tip and ring swapped: **Wiring** Auto,
  Tip, Ring), and it calibrates itself: rock it once from heel to toe. A dual footswitch has two buttons.
  ([#63](https://github.com/JackMechem/open-stomp-firmware/issues/63))
- **A preset's own mappings, on the Preset page** (the gear): **Mappings > Follow Global** is on for every preset, so
  it uses the global MIDI CC and expression pedal mappings from Settings. Turn it off and add the preset's own: each
  pedal is listed with its position and this preset's controls per state (**Add Control**), then **Add a Pedal** and
  the MIDI CCs (**Add MIDI Mapping**). They take over from the global ones for the same pedal state or CC while the
  preset is loaded, and are saved with it. Presets that already had mappings of their own keep
  using them. ([#64](https://github.com/JackMechem/open-stomp-firmware/issues/64))

- **A footswitch that each preset sets for itself.** The new Stomp job **Per Preset** (the right footswitch's new
  default; saved settings keep theirs) flips one setting of the preset between two values: hold the footswitch,
  then switch a block on or off to map that block, or select a block's row and tap, then set the 1st and the 2nd
  value, tapping after each. A preset
  without one says **Hold to map**. The mapping is saved with the preset.
  ([#57](https://github.com/JackMechem/open-stomp-firmware/issues/57))
- **Stomp mode can switch any block**, not just the first of its kind: the footswitch jobs now include **OD/FX 2**
  and **3**, **EQ 2** and **3**, **Mod 2** and **3**, **Delay 2** and **3**, **Reverb 2** and the **Wah**. A job
  switches the block Home shows by that name, and the footswitch bar and light follow it. If the preset's chain
  doesn't have that block, the footswitch says so and changes nothing.
  ([#48](https://github.com/JackMechem/open-stomp-firmware/issues/48))
- **A new Settings menu.** Settings opens on cards: Footswitches, Knob and Buttons, Sound, Mixer, DSP and
  Overloads, Appearance, MIDI, USB and Bluetooth, Power, Expression Pedal, Info and Reset, and
  Developer. Each card's page has sections, and a help line at the bottom says what the selected row (or a list's
  option) does. A dot marks a setting that isn't at its default, and lists mark the default option. Rows that only
  matter when the row above is on are indented, and dimmed while it is off. The top bar shows where you are. The
  Looper and Drums settings are now on their own pages. The tuner shows its Output and A4 at the bottom. To get the
  plain list back, use **Developer > Advanced Settings > Settings Home: List**.
- Room for more settings: they can now take two flash sectors, where they had one with space for just two more. Your
  settings carry over as they are. The firmware also keeps more of its memory free for new features.
- Tiny Stomp: **press the knob twice fast** on Home to open the menu, from wherever the knob is
  (**Settings > Knob and Buttons > Double Press Opens It** switches this off). The menu icon at the top left is larger,
  and underlined when selected.
- **MIDI does more on the pedal itself.** **Send On**: a send channel of its own. **Outgoing**: switch each message
  the pedal sends on or off, including two new ones, Tap Tempo (CC 64) and MIDI Clock at the tap tempo.
  **Incoming**: everything the pedal responds to, built-in and mapped, with the built-ins a mapping replaces dimmed.
  A mapping's page edits its CC, its own **channel** (new), the parameter, its range (before: Manager only) and
  whether it is global or the preset's. **Add Mapping** maps a CC without a controller. **PC Offset** makes PC 1
  load preset 1. **USB MIDI** and **Bluetooth MIDI** can each be switched off, **MIDI Thru** passes messages from one
  port to the other, and the **MIDI Monitor** shows the last messages in and out.
- **Developer tools** (Settings > Developer), for bug reports and new hardware: **Pin Monitor** (every pin, live),
  **Find a Port** (which pins a jack uses, e.g. the Tiny Stomp's Exp / Ctrl port), **Controls Test**, **Audio and
  DSP**, **Battery and Power**, **Crash Log** and **Save a Report** (read over USB with `report`).
- **Overload protection** (Settings > Audio) has three choices. **Lighten first**, the new default, makes a preset
  that overloads lighter to run before anything is switched off: the Amp's Engine goes to Fitted Filter (if its
  model has one), then a long Cab is set to 21 ms, and only then are blocks switched off. **Switch blocks off** is
  the way before (the heaviest block goes off at once), and **Off** only shows the message.
  ([#49](https://github.com/JackMechem/open-stomp-firmware/issues/49))
- **DSP limit warning** (Settings > Audio, on): when a preset's load stays above 92 % for 2 s, the pedal says so
  ("DSP near its limit: 95 %"), before it starts dropping out. ([#49](https://github.com/JackMechem/open-stomp-firmware/issues/49))
- The overload timings and the guard's limit can be set, each defaulting to the way before: **Guard: limit**
  (Settings > Chain, 80 to 95 %, 92 %), **Wait: length** (how long after a preset change one overload is excused,
  0.5 to 3 s, 1.5 s), **Protection: act after** (Settings > Audio, how long overloads go on before Overload
  protection acts, at once to 3 s) and **Warning: after** (1 to 10 s, 2 s).
  ([#49](https://github.com/JackMechem/open-stomp-firmware/issues/49))

### Changed

- **The flasher's backup reads any stock firmware** (`open-stomp-flash`, for the Manager): on a version other than
  V1.1.1 (the Strich Master Tone's V1.1.0) it first searches for the read's buffer, with reads that stay inside the
  flash wherever the buffer is in RAM, and confirms it by the FlexSPI config block. If the firmware doesn't answer the
  read, it stops after the first request.

- **The Manager over Bluetooth is quicker and steadier.** The pedal's status takes much less of the Bluetooth link
  (which carries only about 2 KB/s): a change on the pedal (preset, blocks, the screen, the tuner) reaches the Manager
  within 0.2 s instead of up to a second; the meters and DSP go once a second, and the diagnostics every 10 s. The
  status now counts preset-list and settings changes (`pgen=`, `sgen=`), and `fxlist` gives the effect list's checksum
  (`sum=`), so the Manager reads those again only when they change. Text now goes over Bluetooth in 60-byte frames
  (was 200): the link damages a frame now and then, more often the longer it is (about 1 in 7 at full length, 1 in
  100 at 60 bytes). The Manager now asks for just the damaged frame again, not it and everything after it; numbers
  go without trailing zeros (`1` for `1.000`, a third less to send on a preset change); and the whole status line
  goes every 5 minutes instead of every 30 s (it held up whatever came after it for 1-2 s). Text for the Manager now
  waits in a queue instead of the pedal waiting for room: before, a reply that found no room in 0.3 s was dropped
  (and so was everything else in that pass of the main loop), which the Manager showed as "the pedal didn't answer".
  Replies go ahead of status lines. Commands from the Manager are checked and answered, so a damaged one is sent
  again rather than run as something else, and a lost one is sent again. A Manager starting again on a connection
  that stayed up gets the whole status at once, and nothing meant for the one before. The pedal's short control messages
  (credits, sync answers, command answers) carry a check byte, so one spliced with another on the way is dropped
  instead of read wrong. What looked like radio damage was mostly the pedal's Bluetooth module: it sends about 1.5 KB/s
  over the air, and when the pedal gave it more than that, it overwrote packets it hadn't sent yet (a whole status
  line after a sync wiped out the sync's answer every time). A Manager that says so now confirms what it receives,
  and the pedal keeps no more than 6 frames unconfirmed, so the module never gets more than it can hold.
  ([#70](https://github.com/JackMechem/open-stomp-firmware/issues/70))
- **The battery level holds steady.** On battery it is now worked out from the full-resolution reading every 3 s
  and goes down about 1 % at a time. Before, the stock-style reading moved in steps of about 5 %, so near a step's
  edge the level went down and back up, and it read up to 5 % low. Settings > Power > **Exact Battery Level** (On)
  switches back to the stock way. Charging works as before.
- **Charge from Computer** (Settings > Power) is now On by default: the pedal charges while connected to a computer.
  Pedals that already have saved settings keep the setting they had (Off unless you changed it); switch it on there.
- A cleanup pass over the whole firmware (drivers, DSP, screen, app), with no change in what the pedal does: the sound
  is bit-for-bit the same and every screen pixel-for-pixel. The app is about 2.5 KB smaller, which leaves that much
  more room for installed effect modules' code, and the code is easier to follow and change. For contributors:
  [how each feature works and why](https://open-stomp.dev/contribute/firmware-features) is now written down.
  ([#43](https://github.com/JackMechem/open-stomp-firmware/issues/43),
  [#45](https://github.com/JackMechem/open-stomp-firmware/issues/45),
  [#46](https://github.com/JackMechem/open-stomp-firmware/issues/46))

### Fixed

- **HOME on the Performance Home** (#79, build 150): missed from 1.1.2-beta.4, whose notes describe it. HOME now
  switches between the Performance Home and the chain view; with the outline on the name, it hides the outline first.
- **Bluetooth status buffers too small.** The status line had grown past the buffers that track what was sent over
  Bluetooth, so its last ~60 fields were sent again every second, and a whole line ran past its buffer. The line is
  also no longer built on the stack, where a preset with many copies in the chain could overrun it.
  ([#70](https://github.com/JackMechem/open-stomp-firmware/issues/70))
- A MIDI CC or expression pedal mapped to an effect module's knob (Talker's Attack, say) now moves it across that
  knob's own range and taper. It went far past the knob's ends (up to 1,000,000 ms).
- The Tiny Stomp's Exp / Ctrl jack no longer learns a too-high toe from the plug going in (the tip read above the
  ring for a moment), which kept the pedal short of 100 %. A pedal that learnt one: **Calibrate** it once.
- Home: the preset's output meter (the thin bar under the preset name) no longer sits on top of the blocks; it has
  room of its own between the name and the chain. The Tiny Stomp's menu icon lines up with the preset number.
- A wall charger plugged in while the pedal is on no longer counts as a computer. The pedal took the USB port's
  connect signal alone as a computer, and some chargers set it, so with **Charge from computer** off it showed the
  USB symbol, **Computer: Connected** and **Charging: Paused (computer)**, and didn't charge. Now, like the stock
  firmware, it counts a computer only after the computer has started talking to the pedal.
  ([#51](https://github.com/JackMechem/open-stomp-firmware/issues/51))
- A chain using about 98-100 % of the DSP no longer makes the pedal hang. It kept up with the audio, so the
  overload protection never stepped in, while the screen, buttons and USB got almost no time: the pedal reacted only
  every second or two, then saved a HANG ("HANG in exception 0") and had to be switched off. Now, when the screen and
  buttons haven't had a turn for half a second while the DSP is busy, the pedal goes quiet for 50 ms and switches the
  heaviest block off, with the usual "DSP overload: switched off" message.
  ([#49](https://github.com/JackMechem/open-stomp-firmware/issues/49),
  [#34](https://github.com/JackMechem/open-stomp-firmware/issues/34))
- A preset too heavy for the DSP no longer stutters for seconds after it loads. The pedal ignored every overload in
  the first 1.5 s after a preset change (meant for the switch itself) and then switched off one block a second, so it
  kept dropping out until enough was off. Now only the first overload after a change is ignored, and the next check
  comes 250 ms after a switch-off: one or two short dropouts. ([#49](https://github.com/JackMechem/open-stomp-firmware/issues/49))
- The DSP load on the screen, in the Manager and on the HANG screen is now right near 100 %. It was measured per
  audio interrupt, which near 100 % runs many blocks in a row, so it jumped between 0 and thousands of %; the HANG
  screen showed the load from before the pedal got stuck.
- The overload guard (Settings > Chain) now knows what an installed effect module costs, from the cost measured when
  the module was built. Before, it counted any installed module as its kind's first factory type (a Chorus, a Room
  reverb), so a heavy module could be switched on with the DSP already near its limit. The DSP then took almost all
  of the processor and the screen stopped updating, which the pedal reported as a HANG. Probably what happened in
  [#34](https://github.com/JackMechem/open-stomp-firmware/issues/34).
- The HANG screen (and its saved record) now shows the DSP load, so a pedal that was overloaded can be told apart from
  one that was stuck.
- USB command `ui cw` / `ui ccw` without a count turns the knob one step again. It turned it by none, so the turn
  buttons on the Manager's Screen page did nothing ([Manager #56](https://github.com/JackMechem/open-stomp-manager/issues/56)).

### Betas

- **1.1.2-beta.1** (build 103): no hang at 98-100 % DSP, Overload protection choices (Lighten first), the DSP limit
  warning, the overload timing settings, no stutter after a heavy preset, the wall charger fix. Use it with Open
  Stomp Manager 0.13.0-beta.1.
- **1.1.2-beta.2** (build 121): the new Settings menu (cards, help line, MIDI and Developer pages), Per Preset
  footswitches, Stomp jobs for every block, room for more settings, the Tiny Stomp's menu button and double press,
  Charge from Computer on by default, and fixes for crashes on the Info pages. Use it with Open Stomp Manager
  0.13.0-beta.2.
- **1.1.2-beta.3** (build 141): the looper's undo levels, clean loop point, stop modes, armed and drum-synced starts,
  overdub decay, half speed, reverse, waveform and WAV save / load; two Amps and two Cabs, and Amps and Cabs in the
  Split's rows; several expression pedals (MIDI and Bluetooth too) and the Tiny Stomp's Exp / Ctrl jack; slot rename
  in place; New Preset from the Manager; quicker, more reliable Bluetooth; the exact battery voltage. Use it with
  Open Stomp Manager 0.13.0-beta.4.
- **1.1.2-beta.4** (build 149): the Performance Home (the preset big, the chain as a strip, the knob loading the
  preset it stops on), block icons on the chain's tiles, and HOME switching between the Performance Home and the
  chain view. Use it with Open Stomp Manager 0.13.0-beta.4.
- **1.1.2-beta.5** (build 151): what was missed from beta.4: HOME switching between the Performance Home and the
  chain view, and MIDI CC 70 doing the same. Use it with Open Stomp Manager 0.13.0-beta.5, which shows the Performance
  Home's settings.

## [1.1.1] - 2026-12-12

Build 95. A fix for the Tiny Stomp.

### Fixed

- Tiny Stomp: a saved CRASH or HANG screen shown at start can now be cleared with the edit knob. Before, the screen
  waited on a button the Tiny Stomp doesn't have, so the pedal never got past it (and didn't show up on USB);
  installing the firmware again from update mode was the only way out. ([#35](https://github.com/JackMechem/open-stomp-firmware/issues/35))
- Guide: entering update mode needs the USB cable plugged in at power-on. On the Dual Stomp and the Tiny Stomp,
  switching on from the battery with both footswitches held starts Open Stomp as usual (the pedal's own boot program
  allows update mode only with USB power): see [Entering update mode](https://open-stomp.dev/firmware/install#entering-update-mode).
  ([#33](https://github.com/JackMechem/open-stomp-firmware/issues/33))

### Added

- USB command `crashtest hang|fault`: shows the HANG or CRASH screen on purpose, to test it.

## [1.1.0] - 2026-12-12

Build 92. The biggest update yet. Use it with Open Stomp Manager 0.12.1 or newer to see all of it in the app.

### Added

- **Effect modules.** Every OD/FX, Mod, Delay and Reverb type is now a module: a small effect file the pedal loads
  only when a block uses it, so an effect that isn't in the chain uses no memory or processor.
  - **Install** more effects from Open Stomp Manager's **Modules** page: from the
    [effects library](https://github.com/JackMechem/open-stomp-effects) (Bit Crusher, Ring Modulator and Auto Swell
    to start), or a `.osfx` file anyone can write with the [effect SDK](https://open-stomp.dev/firmware/sdk).
  - **Delete** effects, built-in ones too, and put them back. Installing or deleting one only affects the blocks
    that play it.
  - See [Effect modules](https://open-stomp.dev/firmware/effect-modules).
- **Stereo output** (**Settings > Audio > Output**).
  - Chorus, Rotary, Mod Delay and every reverb play in real stereo; the delays and Tremolo pass stereo through.
  - The chain is mono until its first stereo effect.
  - Mod, Delay and Reverb (and OD/FX playing a stereo module) have their own **Output** row: Mono turns off that one
    effect's stereo spread.
- **Split**: a block for Free chains that opens two rows playing side by side, mixed back by its Merge with a **Level**
  and **Pan** for each row. With Stereo output you get one row per side. Up to four blocks per row.
- **Mixer** (**Settings > Mixer**, a button of your own, or the Tiny Stomp's menu). Faders:
  - **This preset**: a volume for each preset, -24 to +12 dB, saved with it and separate from the master knob.
  - **Guitar**: the chain's sound, down to Off. The looper and USB recording still get the full guitar.
  - **Playback**, **Looper** and **Drums**.
- **Level meters** (**Settings > Display > Level meters**, Off to start).
  - Each block's input and output show on its Home tile and its page.
  - Home shows the preset's output.
  - Each Mixer fader has a meter.
- **Fitted Filter amp engine**: a lighter version of a NAM model, made by Open Stomp Manager, that uses about a quarter
  of the processor. The Amp's **Engine** row switches between it and the full model, also per scene.
- **Cab Length**: play 43, 21, 11 or 5 ms of the IR instead of all of it, for less processor. **Settings > Amp and
  Cab** sets what a new Amp or Cab starts with.
- **Delay Sync**: each Delay follows the tempo (**Tempo**, the default) or keeps its own time (**Own**).
- **Tails across presets** (**Settings > Chain**): delay repeats and reverb tails ring on into the next preset
  (**Ring out**), stop (**Cut**), or behave as before.
- **Expression pedal mapping** (full Dual Stomp).
  - **Settings > Expression pedal** shows what each slot drives.
  - To map a slot to any control, press **Slot A** or **Slot B**, select the control and rock the pedal.
  - Each mapped slot gets **heel** and **toe** values and **Clear**.
- **The guide** covers every setting and screen, with an [FAQ](https://open-stomp.dev/firmware/faq).

### Changed

Each has a setting that brings back the old way (see
[Switches back to the old way](https://open-stomp.dev/firmware/settings#switches-back-to-the-old-way)).

- The output is **Stereo**. **Settings > Audio > Output: Mono** sends the same sound to both jacks, as before.
- Delay and reverb tails ring on across presets. **Settings > Chain > Tails across presets: As before** brings back
  the old way.
- A preset loaded after you've tapped a tempo takes that tempo instead of its saved delay time. **Settings > MIDI >
  Delays at a load: Keep saved time** keeps the saved time.

### Fixed

- A preset change had two short silences; now it has one.
- The drums were silent all the time while the tuner's output was set to **Mute**. Now they're muted only while the
  tuner is open.

### Betas

- **1.1.0-beta.1** (build 82): effect modules, stereo output, the Fitted Filter engine, Cab Length, one silence per
  preset change.
- **1.1.0-beta.2** (build 87): Split, Stereo/Mono per block, Delay Sync.
- **1.1.0-beta.3** (build 92): the Mixer, level meters, Tails across presets, expression pedal mapping, the drums fix.

## [1.0.1] - 2026-12-11

Build 72.

### Fixed

- Long replies to text commands over USB and Bluetooth (`help`, `settings`) ran past the end of their buffer. Asking
  for the settings right after a restore, while many were not yet saved, could crash the pedal.

## [1.0.0] - 2026-12-11

Build 71. The first public release, for the Dual Stomp Lite, Dual Stomp and Tiny Stomp, in one update file:

- **Sound**:
  - a Neural Amp Modeler (NAM) amp, with up to 100 models on the pedal;
  - an IR cab with low and high cut, with up to 100 IRs;
  - 10 OD/FX types, a gate, parametric, 6-band and 10-band EQ, 9 modulation types, 5 delays, 5 reverbs, a wah and a
    global EQ.
- **Chain**: the 8 classic blocks in a fixed order, or a free chain per preset of up to 12 blocks in any order.
- **Presets**: 100, with 4 scenes each, switched without a gap.
- **Playing live**: footswitch modes (Presets, Scenes, Stomp), tap tempo, a tuner, coloured footswitch lights.
- **Looper and drums**:
  - a looper with record, overdub, undo and redo, about 140 s;
  - a drum machine with 15 patterns.
- **Control**:
  - USB and Bluetooth MIDI: program change, assignable CCs, MIDI learn, MIDI clock;
  - the expression pedal on the full Dual Stomp;
  - any action on any button or combination of buttons.
- **Audio**: a USB audio interface (record the processed sound, play back from the computer) and Bluetooth audio
  playback.
- **Safety**: DSP load on screen, overload protection and a guard when adding blocks.

[1.1.0]: https://github.com/JackMechem/open-stomp-firmware/releases/tag/v1.1.0
[1.0.1]: https://github.com/JackMechem/open-stomp-firmware/releases/tag/v1.0.1
[1.0.0]: https://github.com/JackMechem/open-stomp-firmware/releases/tag/v1.0.0
