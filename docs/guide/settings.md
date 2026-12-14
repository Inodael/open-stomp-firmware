# Settings

Press SYS to open Settings (on the Tiny Stomp: **Settings** in the menu). Turn to a group and press to open it. HOME goes back up one level (and closes Settings from
the group list); SYS closes Settings from anywhere. In a group:

- On / Off rows: a press switches them.
- List rows: a press opens the list (a hold edits in place, or the other way round: **Knob and lists > List settings**).
- Number rows: press, turn, press again.
- Action rows (like **Reset the buttons**): a press runs them.

Settings are saved on the pedal by themselves, about a second after a change, apart from the presets: loading a
preset doesn't change them, and a firmware update keeps them. If saving fails, the pedal says **Could not save the
settings**. Below, defaults are in brackets. The groups are
listed in their default order (**Display > Settings order: Most used first**).

## Footswitches

- **Mode** [Presets]: Presets, Scenes, Stomp, Looper.
- **Tap both** [Next mode]: what tapping both footswitches does: Next mode, Tuner, Nothing.
- **Hold both** [Tuner]: what holding both does: Next mode, Tuner, Nothing. With Nothing, tapping both acts at once.
- **Hold time** [0.8 s]: 0.5 / 0.8 / 1.2 s, for Hold both and the looper's holds.
- **Cycle: Presets**, **Cycle: Scenes**, **Cycle: Stomp** [On]: which modes the tap-both cycle visits.
- **Looper** [EQ + Mod buttons]: how you reach Looper mode: EQ + Mod buttons, Footswitch cycle, Both.
- **After a preset: Scenes** [Off]: picking a preset in Presets mode switches to Scenes mode (when Scenes is in the
  cycle).
- **Stomp: left** [Tap tempo] and **Stomp: right** [Delay on/off]: the Stomp mode jobs (the list:
  [Stomp jobs](footswitches.md)).
- **Wrap around** [On]: preset steps wrap from the last preset to the first. Off: they stop there (**Last preset**,
  **First preset**). This goes for the footswitches, the button actions and MIDI CC 71 / 72.
- **At power-on** [Last used]: Last used (the last preset loaded or saved), First saved (the lowest saved slot), None
  (no preset loaded: the defaults play until you load one).

## Mixer

Opens the Mixer page: the levels that are not the master knob's, in one place. Each fader row has a level meter under
it while **Level meters** is on.

![The Mixer page](images/mixer.png)

- **This preset** [0 dB]: the preset's own volume, -24 to +12 dB in half dB steps. It is saved with the preset (not
  per scene; older presets are at 0 dB) and acts on the outputs and on USB's processed sound, before the master knob.
  Use it to even out presets. Home shows it by the preset name when it is not 0 dB. Also on the Preset page as
  **Volume**.
- **Guitar** [0 dB]: the pedal's sound at the outputs, -39 to +6 dB, or **Off** at the bottom. The looper still
  records it and USB still gets it: turn it down to hear only a backing track or a loop.
- **Playback** [100%]: the USB and Bluetooth playback (the same as **USB > Playback level**).
- **Looper** [0 dB]: the loop's level (the same as **Looper > Loop level**).
- **Drums** [0 dB]: the drum machine's level (the same as **Drums > Level**).
- **Level meters** [Off]: the same switch as in **Display**.

The **Mixer** button action opens the page from anywhere (no button by default: **Settings > Buttons**); on the Tiny
Stomp it is in the menu.

## Footswitch lights

Not on the Tiny Stomp.

- **Lights** [On]: off leaves the footswitch lights dark (the tuner still uses them).
- **Colours** [By mode]: By mode, or Yellow (as before).
- **Presets colour** [Yellow], **Scenes colour** [Blue], **Stomp colour** [White], **Looper colour** [Light blue]:
  Yellow, Blue, White, Light blue, Warm white.
- **Looper lights** [By state]: Mode colour, or By state (see [Footswitch lights](footswitches.md#footswitch-lights)).
- **Tuner lights** [Colours]: Yellow, or Colours (flat blue, sharp yellow, in tune white).
- **Brightness** [Full]: Full, Half, Low.
- **Unlit lights** [Off]: Off, or Dim.

**Looper lights: By state** and **Tuner lights: Colours** need **Colours: By mode**; with **Yellow (as before)** every
light is yellow.

## Buttons

Not on the Tiny Stomp. The button actions, **Block buttons** and **Reset the buttons**: see [Remapping the buttons](controls.md#remapping-the-buttons).

## Menu

The Tiny Stomp only, after Footswitches: **Open the menu** and **Footswitches in menus**. See
[Tiny Stomp: knob only](controls.md#tiny-stomp-knob-only).

## Chain

- **Overload guard** [On], **Guard: limit** [92 %], **Overload: wait after switch** [On] and **Wait: length**
  [1.5 s]: see [DSP load](dsp-load.md).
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

Shown on a full Dual Stomp only, not on the Dual Stomp Lite or the Tiny Stomp. See [Expression pedal](controls.md#expression-pedal-full-dual-stomp).

- **Expression pedal** [Auto]: Auto (on only on a full Dual Stomp), Off (the pedal and its button do nothing), On.
- **Now on** [A: Volume]: the slot the pedal drives; the button switches it (with a Wah in the chain: the Wah's on / off). Each choice says what that slot drives.
- **Slot A**, **Slot B** [Volume, Wah]: what each slot drives. Press one, select a control, then move the pedal to map
  that slot to it ([Expression pedal](controls.md#expression-pedal-full-dual-stomp)).
- **A at heel**, **A at toe**, **Clear slot A** (and the same for B): only while that slot is mapped: the control's
  value at the heel and at the toe (percent of its range), and removing the mapping.
- **Learn into** [Global]: Global or This preset, for a new mapping (the same setting as in MIDI CCs).
- **Position**: where the pedal is now, in %, and the raw reading (**Not in use** when the pedal is off).
- **Calibrate**: press, rock the pedal fully back (heel), press, fully forward (toe), press. The pedal says
  **Expression pedal calibrated**, or **Too little travel: not changed** if the two ends were too close. After a minute
  without the next press, it gives up.
- **Pedal button** [Switch A / B]: or Tuner, Tap tempo, Previous preset, Next preset, Previous scene, Next scene,
  Footswitch mode, Looper, Nothing.
- **Reset the calibration**: back to the ends the pedal came with (**Calibration: as it came**).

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

- **Output while tuning** [Dry signal (DI)]: Dry signal (DI), or Mute. Pressing the knob in the tuner switches this
  setting too.
- **Reference A4** [440 Hz]: 430 to 450 Hz. Turning the knob in the tuner changes it too.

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
- **Settings order** [Most used first]: Most used first, or As before (Display, Knob and lists, Buttons, Expression
  pedal, Footswitches, Footswitch lights, Tuner, Audio, Global EQ, USB, Bluetooth, MIDI, MIDI CCs, Looper, Drums,
  Power, Chain, Amp and Cab, Mixer, Info, Reset all settings). Groups a pedal doesn't have are left out either way.
- **Level meters** [Off]: level meters on the screen (and for Open Stomp Manager): see
  [Level meters](home.md#level-meters). Off, the screen is as before and the pedal measures nothing.

## Knob and lists

- **Knob direction** [Normal]: Normal, Reversed.
- **Fast turning** [Normal]: Off, Normal, High.
- **Hold to move a block** [0.5 s]: Off, 0.3 / 0.5 / 0.8 / 1.2 s.
- **Preset list loads** [On press]: On press, or As you turn.
- **List settings** [Press opens the list]: or Hold opens the list.

## Audio

- **Input trim** [0 dB]: -12 to +12 dB before the chain.
- **Overload protection** [Lighten first]: Lighten first, Switch blocks off or Off; see [DSP load](dsp-load.md).
- **Protection: act after** [At once]: how long overloads go on before Overload protection acts (0.5 to 3 s).
- **DSP limit warning** [On]: a message when the load stays above 92 %; see [DSP load](dsp-load.md).
- **Warning: after** [2 s]: how long the load stays above 92 % before the warning (1 to 10 s).
- **Pedal sound to outputs** [On]: off when you monitor through a computer. Off mutes the pedal's own sound (the
  chain and the looper) on the outputs; the drums, USB playback and Bluetooth audio still play, and USB recording
  goes on.
- **Output** [Stereo]: Stereo sends stereo effects and the [Split](home.md#split-two-rows-side-by-side)'s two sides
  to left and right; Mono sends the same mono signal to both. See [Stereo output](blocks.md#stereo-output).

## MIDI

More in [MIDI](midi-bluetooth-usb.md#midi).

- **Receive on** [All channels]: All channels, or Channel 1 to Channel 16. The pedal sends on this channel too
  (channel 1 when it receives on all).
- **Clock sets the tempo** [Off]: MIDI clock sets the tap tempo.
- **Delays at a load** [Take the tempo]: Take the tempo, or Keep saved time (as before).
- **Send the pedal's changes** [On]: the pedal sends program changes and CCs for what you change on it.

## MIDI CCs

More in [Your own CC map](midi-bluetooth-usb.md#your-own-cc-map).

- **MIDI learn** [Off]: press to start (**Select a control, move a knob**), press again to stop.
- **Learn into** [Global]: Global, or This preset (with no preset loaded, learning goes into the global map).
- Then one row per entry, named by its CC and control (for example **20 Delay mix**, or **ExpA ...** for the
  expression pedal): **Global**, **This preset** or **Remove**.

## Bluetooth

More in [Bluetooth](midi-bluetooth-usb.md#bluetooth).

- **Bluetooth** [On]: off powers the Bluetooth module down.
- **Bluetooth audio** [On]: audio streamed to the pedal plays through the outputs.

## USB

More in [USB audio interface](midi-bluetooth-usb.md#usb-audio-interface).

- **Record** [Processed]: Processed, Dry (DI), Both (L/R).
- **Record level** [0 dB]: -12 to +12 dB.
- **Playback level** [100 %]: 0 to 100 %, in 5 % steps.
- **Playback follows knob** [On]: the master knob sets the playback volume too.
- **Screen sharing** [Off]: lets Open Stomp Manager show the pedal's screen.

## Power

- **Charge from computer** [Off]: off pauses charging while a computer is connected (Info shows **Paused
  (computer)**); a plain USB charger always charges. Charging starts about 3 s after USB power comes.
- **Low battery warning** [10%]: Off, 5%, 10%, 20%. At that level (and not charging) the pedal shows **Battery low:
  N%**, and again every 5 minutes while the battery stays low.

The battery level on the screen moves slowly: 1 % at a time toward what the pedal measures. While charging the battery
reads high, so the level only goes up then, by at most 1 % a minute.

## Info

Read only. Turn to scroll.

| Row | Shows |
|---|---|
| **Firmware** | The version and build, for example `1.1.0 build 88`. |
| **Uptime** | Time since power-on (hours:minutes:seconds). |
| **Battery** | The level in % and the battery voltage (**measuring...** just after power-on). |
| **Charging** | **Yes**, **No**, or **Paused (computer)** (see **Charge from computer**). |
| **USB power** | Whether the USB port has power. |
| **Computer** | **Connected** while a computer is on the USB port. |
| **USB audio** | **Idle**, **Recording**, **Playing** or **Recording + playing**: what the computer is doing with the audio interface. |
| **DSP load** | Now and the highest since power-on ([DSP load](dsp-load.md)). |
| **Overloads** | How many since power-on. |
| **Input peak** | The loudest input lately, in dB (highlighted above -1 dB: lower the level going into the pedal). |
| **Presets saved** | How many of the 100 slots hold a preset. |
| **Amp model**, **Cab IR** | What is loaded now (**None**: nothing). |
| **Theme** | The screen theme. |
| **Flash** | **OK**, or **Not available** (presets and settings can't be read or saved). |
| **Audio errors** | Errors in the audio hardware since power-on; normally 0. |

## Reset all settings

Press **Reset all settings**, then again within 3 s (**Press again to confirm**). The pedal says **Settings reset to
defaults**. This puts every setting back to its default: the buttons, the footswitches and their lights, the theme
and its custom colours, the Global EQ, the looper, drums and tuner settings, the expression pedal's calibration and
the global MIDI CC map. Presets, NAM models, IRs and installed effects are not touched.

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
| Audio > **Overload protection: Switch blocks off** | After an overload, the heaviest block goes off at once, without the Fitted Filter and Cab Length steps first. |
| Chain > **Overload guard: Off**, **Overload: wait after switch: Off** | No guard; overloads after a preset change are handled like any other. |
| Preset page > **Chain: Fixed** | The eight blocks, each on or off. |
| Display > **Battery: Icon and % (as before)** | The percentage beside the battery icon. |
| Display > **Edited mark: The word (as before)** | "Edited" in the status bar instead of a \* after the name. |
| Chain > **Wah in fixed chains: Off** | Fixed chains of the eight blocks, no Wah. |
| Chain > **Tails across presets: As before** | An off Delay's repeats ring on after a preset change, an off Reverb's tail is dropped. |
| Expression pedal > **Expression pedal: Off** | The full Dual Stomp's pedal and its button do nothing (as before v60). |
| MIDI > **Delays at a load: Keep saved time** | A Delay on Sync: Tempo plays its saved time after a preset or scene load, until the next tap or clock change. |
| Audio > **Output: Mono** | Both outputs carry the same mono sound, as before 1.1.0. |
