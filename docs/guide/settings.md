# Settings

Press SYS to open Settings (on the Tiny Stomp: **Settings** in the menu). Turn to a group and press to open it. HOME goes back up one level (and closes Settings from
the group list); SYS closes Settings from anywhere. In a group:

- On / Off rows: a press switches them.
- List rows: a press opens the list (a hold edits in place, or the other way round: **Knob and lists > List settings**).
- Number rows: press, turn, press again.
- Action rows (like **Reset the buttons**): a press runs them.

Settings are saved by themselves about a second after a change. Below, defaults are in brackets. The groups are
listed in their default order (**Display > Settings order: Most used first**).

## Footswitches

- **Mode** [Presets]: Presets, Scenes, Stomp, Looper.
- **Tap both** [Next mode]: what tapping both footswitches does: Next mode, Tuner, Nothing.
- **Hold both** [Tuner]: what holding both does: Next mode, Tuner, Nothing. With Nothing, tapping both acts at once.
- **Hold time** [0.8 s]: 0.5 / 0.8 / 1.2 s, for Hold both and the looper's holds.
- **Cycle: Presets**, **Cycle: Scenes**, **Cycle: Stomp** [On]: which modes the tap-both cycle visits.
- **Looper** [EQ + Mod buttons]: how you reach Looper mode: EQ + Mod buttons, Footswitch cycle, Both.
- **After a preset: Scenes** [Off]: picking a preset in Presets mode switches to Scenes mode.
- **Stomp: left** [Tap tempo] and **Stomp: right** [Delay on/off]: the Stomp mode jobs.
- **Wrap around** [On]: preset steps wrap from the last preset to the first.
- **At power-on** [Last used]: Last used, First saved, None.

## Footswitch lights

Not on the Tiny Stomp.

- **Lights** [On]: off leaves the footswitch lights dark (the tuner still uses them).
- **Colours** [By mode]: By mode, or Yellow (as before).
- **Presets colour** [Yellow], **Scenes colour** [Blue], **Stomp colour** [White], **Looper colour** [Light blue]:
  Yellow, Blue, White, Light blue, Warm white.
- **Looper lights** [By state]: Mode colour, or By state.
- **Tuner lights** [Colours]: Yellow, or Colours (flat blue, sharp yellow, in tune white).
- **Brightness** [Full]: Full, Half, Low.
- **Unlit lights** [Off]: Off, or Dim.

## Buttons

Not on the Tiny Stomp. The button actions, **Block buttons** and **Reset the buttons**: see [Remapping the buttons](controls.md#remapping-the-buttons).

## Menu

The Tiny Stomp only, after Footswitches: **Open the menu** and **Footswitches in menus**. See
[Tiny Stomp: knob only](controls.md#tiny-stomp-knob-only).

## Chain

- **Overload guard** [On] and **Overload: wait after switch** [On]: see [DSP load](dsp-load.md).
- **Wah in fixed chains** [On]: Fixed chains hold the Wah block (first, until you move it). Off: the eight only.
- **Tails across presets** [Ring out]: what delay repeats and reverb tails do when you load another preset.
  **Ring out**: they ring on after the load gap if the new preset's chain has that block, on or off. **Cut**: every
  preset change starts without them. **As before**: an off Delay's repeats ring on, an off Reverb's tail is dropped.

(The preset's own chain settings are on the Preset page: the gear on Home.)

## Amp and Cab

What a new Amp or Cab starts with: in a new preset, or when you add one to a Free chain. Saved presets keep their own.

- **New Amp: Engine** [Native]: Native (NAM A2 Lite) or Fitted Filter (see [Amp](blocks.md#amp-nam-models)); a
  model without a fitted filter plays Native either way.
- **New Cab: Length** [Full]: Full, 43 ms, 21 ms, 11 ms or 5 ms (see [Cab](blocks.md#cab-irs)).

## Expression pedal

Shown only on a full Dual Stomp (or with **Expression pedal: On**). See [Expression pedal](controls.md#expression-pedal-full-dual-stomp).

- **Expression pedal** [Auto]: Auto (on only on a full Dual Stomp), Off (the pedal and its button do nothing), On.
- **Now on** [A: Volume]: the slot the pedal drives; the button switches it (with a Wah in the chain: the Wah's on / off). Each choice says what that slot drives.
- **Slot A**, **Slot B** [Volume, Wah]: what each slot drives. Press one, select a control, then move the pedal to map
  that slot to it ([Expression pedal](controls.md#expression-pedal-full-dual-stomp)).
- **A at heel**, **A at toe**, **Clear slot A** (and the same for B): only while that slot is mapped: the control's
  value at the heel and at the toe (percent of its range), and removing the mapping.
- **Learn into** [Global]: Global or This preset, for a new mapping (the same setting as in MIDI CCs).
- **Position**: where the pedal is now, in %, and the raw reading.
- **Calibrate**: press, rock the pedal fully back (heel), press, fully forward (toe), press.
- **Pedal button** [Switch A / B]: or Tuner, Tap tempo, Previous / Next preset, Previous / Next scene, Footswitch mode, Looper, Nothing.
- **Reset the calibration**: back to the factory ends.

## Looper

- **Position** [After the effects]: After the effects, Before the effects.
- **After recording** [Play]: what the left switch does to end a recording: Play, or Overdub.
- **Loop level** [0 dB]: -12 to +6 dB.
- **Buttons open the page** [On]: off makes EQ + Mod switch Looper mode on and off directly, with no page.
- **Footswitches** [On its page only]: On its page only (leaving the page ends Looper mode), or Until switched off.
- **Start on opening** [Off]: on makes EQ + Mod switch Looper mode on as the page opens.

## Drums

- **Drums**: press to start or stop (shows Playing / Stopped).
- **Pattern** [Rock], **Tempo** [100 BPM], **Level** [-6 dB], **Tempo follows tap** [On].
- **Delay + Reverb buttons** [Start / stop drums]: or Their blocks only (no drums combination; the two buttons act at
  once).
- **Buttons open the page** [On]: off makes Delay + Reverb start and stop the drums directly.
- **Start on opening** [Off]: on starts the drums as the page opens.

## Tuner

- **Output while tuning** [Dry signal (DI)]: Dry signal (DI), or Mute.
- **Reference A4** [440 Hz]: 430 to 450 Hz.

## Global EQ

Opens the Global EQ page ([Global EQ](blocks.md#global-eq)). The list shows whether it is on.

## Display

- **Theme** [Midnight]: Midnight, Graphite, Ocean, Forest, Ember, Violet, Amber Terminal, Slate, Custom (colours set
  from a computer). All are dark.

  ![Midnight](images/theme-midnight.png) ![Graphite](images/theme-graphite.png) ![Ocean](images/theme-ocean.png) ![Forest](images/theme-forest.png)
  ![Ember](images/theme-ember.png) ![Violet](images/theme-violet.png) ![Amber Terminal](images/theme-amber-terminal.png) ![Slate](images/theme-slate.png)

- **Preset name size** [Auto]: Auto, Large, Medium.
- **Chain tiles show** [Setting]: Setting, On / Off, Name only.
- **Footswitch bar** [On]: the bar at the bottom of Home.
- **DSP load** [On]: the DSP percentage in the status bar.
- **Battery** [% in the icon]: % in the icon, Icon, %, Icon and % (as before).
- **Edited mark** [\* by the name]: or **The word (as before)**: "Edited" in the status bar, "edited" in the preset list.
- **Message time** [1.5 s]: 1 / 1.5 / 3 / 5 s.
- **Scenes on Home** [Always]: Always, or When the preset has them.
- **Screen updates** [Whole frames]: Whole frames, or Faster (may show lines across the screen on fast knob turns).
- **CPU data cache** [On]: leave on; it is there for troubleshooting.
- **Settings order** [Most used first]: Most used first, or As before (Display, Knob and lists, Buttons, Footswitches,
  Footswitch lights, Tuner, Audio, Global EQ, USB, Bluetooth, MIDI, MIDI CCs, Looper, Drums, Power, Chain, Info,
  Reset).

## Knob and lists

- **Knob direction** [Normal]: Normal, Reversed.
- **Fast turning** [Normal]: Off, Normal, High.
- **Hold to move a block** [0.5 s]: Off, 0.3 / 0.5 / 0.8 / 1.2 s.
- **Preset list loads** [On press]: On press, or As you turn.
- **List settings** [Press opens the list]: or Hold opens the list.

## Audio

- **Input trim** [0 dB]: -12 to +12 dB before the chain.
- **Overload protection** [On]: see [DSP load](dsp-load.md).
- **Pedal sound to outputs** [On]: off when you monitor through a computer.
- **Output** [Stereo]: Stereo sends stereo effects and the [Split](home.md#split-two-rows-side-by-side)'s two sides
  to left and right; Mono sends the same mono signal to both. See [Stereo output](blocks.md#stereo-output).

## MIDI, MIDI CCs, Bluetooth, USB

See [MIDI, Bluetooth and USB audio](midi-bluetooth-usb.md).

## Power

- **Charge from computer** [Off]: off pauses charging while a computer is connected (Info shows **Paused
  (computer)**); a plain USB charger always charges.
- **Low battery warning** [10%]: Off, 5%, 10%, 20%. The warning repeats every 5 minutes while the battery is low.

## Info

Read only: **Firmware**, **Uptime**, **Battery**, **Charging**, **USB power**, **Computer**, **USB audio**, **DSP load**
(now and highest), **Overloads**, **Input peak**, **Presets saved**, **Amp model**, **Cab IR**, **Theme**, **Flash**,
**Audio errors**. Turn to scroll.

## Reset all settings

Press **Reset all settings**, then again within 3 s (**Press again to confirm**). This puts every setting back to its
default, including the buttons, the lights, the theme and the global MIDI CC map. Presets are not touched.

## Switches back to the old way

Where a feature changed how the pedal behaves, a setting brings back the earlier behaviour:

| Setting | Old way |
|---|---|
| Footswitches > **Tap both: Tuner** and **Hold both: Nothing** | Both footswitches open the tuner at once. |
| Footswitches > **Looper: Footswitch cycle** | Looper mode in the tap-both cycle; EQ and Mod act alone. |
| Looper > **Buttons open the page: Off** | EQ + Mod switch Looper mode with no page. |
| Looper > **Footswitches: Until switched off** | Looper mode stays on after you leave the page. |
| Looper > **Start on opening: On** | Opening the page also switches Looper mode on. |
| Drums > **Delay + Reverb buttons: Their blocks only** | No drums combination. |
| Drums > **Buttons open the page: Off**, **Start on opening: On** | As for the looper. |
| Footswitch lights > **Colours: Yellow (as before)** | Yellow lights only. |
| Footswitch lights > **Looper lights: Mode colour**, **Tuner lights: Yellow** | One colour for the looper and tuner. |
| Display > **Scenes on Home: When the preset has them** | Scene boxes hidden on presets without scenes. |
| Display > **Screen updates: Faster** | Faster drawing, with possible lines on fast turns. |
| Display > **Settings order: As before** | The earlier group order. |
| Knob and lists > **List settings: Hold opens the list** | A press edits a list row in place. |
| Chain > **Overload guard: Off**, **Overload: wait after switch: Off** | No guard; overloads after a preset change are handled like any other. |
| Preset page > **Chain: Fixed** | The eight blocks, each on or off. |
| Display > **Battery: Icon and % (as before)** | The percentage beside the battery icon. |
| Display > **Edited mark: The word (as before)** | "Edited" in the status bar instead of a \* after the name. |
| Chain > **Wah in fixed chains: Off** | Fixed chains of the eight blocks, no Wah. |
| Chain > **Tails across presets: As before** | An off Delay's repeats ring on after a preset change, an off Reverb's tail is dropped. |
| Expression pedal > **Expression pedal: Off** | The full Dual Stomp's pedal and its button do nothing (as before v60). |
