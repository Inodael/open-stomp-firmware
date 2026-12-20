# Settings

Press SYS to open Settings (on the Tiny Stomp: **Settings** in the menu, or the wrench on the Performance Home). It opens on a home of cards in rows of
three, each with an icon; the grid scrolls as you turn past the third row, and the selected card's one-line
description shows under it. Turn to choose a card and
press to open it. HOME goes back one level (and closes Settings from the home); SYS closes Settings from anywhere. The
status bar shows where you are, for example **Settings > MIDI > Incoming**.

The cards: **Footswitches**, **Knob and Buttons**, **Sound**, **Mixer**, **DSP and Overloads**, **Appearance**,
**MIDI**, **USB and Bluetooth**, **Power**, **Expression Pedal**, **Info and Reset** and
**Developer**. **Developer > Advanced Settings > Settings Home: List (as before)** shows them as a plain list instead.

Each card is a page of rows, grouped under small section headings. The bottom of the page shows a help line for the
selected row; an open list shows one for each option that has it. On a page:

- On / Off rows: a press switches them.
- List rows: a press opens the list (a hold edits in place, or the other way round: **Knob and Buttons > List
  Settings**).
- Number rows: press, turn, press again.
- Action rows (like **Reset the Buttons**): a press runs them.
- Rows with a **>** open another page. HOME comes back.

A small dot by a row's name means the setting is not at its default; in an open list, the default option says
**Default**. A row that depends on the row above it is indented, and dimmed while that one is off.

Settings are saved on the pedal by themselves, about a second after a change, apart from the presets: loading a
preset doesn't change them, and a firmware update keeps them. If saving fails, the pedal says **Could not save the
settings**. Below, defaults are in brackets. A few settings are on two cards (for example **Preset at Power-On** on
Footswitches and Power): it is the same setting, so changing it on one changes it on the other.

## Footswitches

**Modes**

- **Mode** [Presets]: Presets, Scenes, Stomp, Looper.
- **Mode Cycle** [All three]: opens a page with a switch for each of **Presets**, **Scenes** and
  **Stomp** [On]: which modes the tap-both cycle visits. The row shows the ones that are on.
- **Looper Mode** [EQ + Mod buttons]: how you reach Looper mode: EQ + Mod buttons, Footswitch cycle, Both.

**Stomp Mode**

- **Left Footswitch** [Tap tempo] and **Right Footswitch** [Per Preset]: the Stomp mode jobs (the list:
  [Stomp jobs](footswitches.md)).

**Both Footswitches**

- **Tap Both** [Next mode]: what tapping both footswitches does: Next mode, Tuner, Nothing.
- **Hold Both** [Tuner]: what holding both does: Next mode, Tuner, Nothing. With Nothing, tapping both acts at once.
- **Hold Time** [0.8 s]: 0.5 / 0.8 / 1.2 s, for Hold Both and the looper's holds.

**Presets**

- **Wrap Around** [On]: preset steps wrap from the last preset to the first. Off: they stop there (**Last preset**,
  **First preset**). This goes for the footswitches, the button actions and MIDI CC 71 / 72.
- **After a Preset: Scenes** [Off]: picking a preset in Presets mode switches to Scenes mode (when Scenes is in the
  cycle).
- **Preset at Power-On** [Last used]: Last used (the last preset loaded or saved), First saved (the lowest saved slot),
  None (no preset loaded: the defaults play until you load one). Also on the Power card.

**Lights** (not on the Tiny Stomp)

- **Footswitch Lights**: opens the Footswitch Lights page. The row shows **On, by mode**, **On, yellow** or **Off**.

### Footswitch Lights

Not on the Tiny Stomp.

**Lights**

- **Lights** [On]: off leaves the footswitch lights dark (the tuner still uses them).
- **Brightness** [Full]: Full, Half, Low.
- **Unlit Lights** [Off]: Off, or Dim.

**Colours**

- **Colours** [By mode]: By mode, or Yellow (as before).
- **Presets** [Yellow], **Scenes** [Blue], **Stomp** [White], **Looper** [Light blue]: each mode's colour: Yellow,
  Blue, White, Light blue, Warm white. Dimmed while **Colours** is **Yellow (as before)**.

**Looper and Tuner**

- **Looper Lights** [By state]: Mode colour, or By state (see [Footswitch lights](footswitches.md#footswitch-lights)).
- **Tuner Lights** [Colours]: Yellow, or Colours (flat blue, sharp yellow, in tune white).

**Looper Lights: By state** and **Tuner Lights: Colours** need **Colours: By mode**; with **Yellow (as before)** every
light is yellow.

## Knob and Buttons

**Knob**

- **Direction** [Normal]: Normal, Reversed.
- **Fast Turning** [Normal]: Off, Normal, High.
- **Hold to Move a Block** [0.5 s]: Off, 0.3 / 0.5 / 0.8 / 1.2 s.
- **Turning on Home Loads** [Where You Stop]: on the Performance Home, turning the hidden knob loads the preset it
  stops on (after about 0.3 s), or **Each One** it passes.
- **Double Press Resets** [On]: two quick presses on a block's dial or slider set it back to its default. Off: the
  presses only start and end editing, as before.

**Lists**

- **Preset List Loads** [On press]: On press, or As you turn.
- **List Settings** [Press opens the list]: or Hold opens the list.

**Buttons** (not on the Tiny Stomp)

- **Block Buttons** [Open the page]: or Switch on/off.
- **Button Shortcuts**: opens a page with a row for every button action: **Pages** (Settings, Global EQ, Mixer, Home
  Page, Looper, Drums), **Tools** (Tuner, Tap Tempo, Back, Save), **Presets and Scenes** (Previous Preset, Next Preset,
  Previous Scene, Next Scene, Footswitch Mode) and **Blocks**: **Block Pages** and **Block On/Off** open a page of the
  eight blocks' page and on/off actions. Each row shows its buttons; press it, then press the button or pair for it.
- **Reset the Buttons**: every action's buttons as the pedal came.

All of this is in [Remapping the buttons](controls.md#remapping-the-buttons).

**Looper and Drums Buttons** (not on the Tiny Stomp)

- **EQ + Mod: Looper Page** [On]: off makes EQ + Mod switch Looper mode on and off directly, with no page.
- **Delay + Reverb Buttons** [Drums]: or Blocks only (no drums combination; the two buttons act at
  once).
- **Delay + Reverb: Drums Page** [On]: off makes Delay + Reverb start and stop the drums directly.

**Menu** (the Tiny Stomp only, in place of the two button sections)

- **Open the Menu** [Icon and hold]: Icon and hold, Icon on Home, or Hold on Home.
- **Double Press Opens It** [On]: two quick presses of the knob on Home open the menu.
- **Footswitches in Menus** [As on Home]: As on Home, Left: back, right: Home, or Left: back, right: press.
- **Settings + Save Icons** [On]: the wrench and the floppy disk at the top left of the Performance Home.

All four are explained in [Tiny Stomp: knob only](controls.md#tiny-stomp-knob-only).

## Sound

**Input and Output**

- **Input Trim** [0 dB]: -12 to +12 dB before the chain.
- **Output** [Stereo]: Stereo sends stereo effects and the [Split](home.md#split-two-rows-side-by-side)'s two sides
  to left and right; Mono sends the same mono signal to both. See [Stereo output](blocks.md#stereo-output). On the
  Tiny Stomp (one jack, out / phones), choose Mono when it goes into one amp.
- **Pedal Sound to Outputs** [On]: off when you monitor through a computer. Off mutes the pedal's own sound (the
  chain and the looper) on the outputs; the drums, USB playback and Bluetooth audio still play, and USB recording
  goes on.
- **Input De-emphasis** [On]: removes the treble lift (pre-emphasis) the pedal's input circuit adds, about 8 dB
  above 3 kHz, as the stock firmware does, so a clean guitar sounds as it does on stock. Off keeps the brighter sound
  of earlier versions (before 1.2.1).

**Global EQ**

- **Global EQ**: opens the Global EQ page ([Global EQ](blocks.md#global-eq)). The row shows whether it is on. The
  G-EQ button opens the page too.

**Defaults**

What a new Amp or Cab starts with: in a new preset, or when you add one to a Free chain. Saved presets keep their own.

- **New Amp Engine** [Native]: Native (NAM A2 Lite) or Fitted Filter (see [Amp](blocks.md#amp-nam-models)); a
  model without a fitted filter plays Native either way.
- **New Cab Length** [Full]: Full, 43 ms, 21 ms, 11 ms or 5 ms (see [Cab](blocks.md#cab-irs)).

**Amp Models**

- **Normalize Level** [0 dB]: -12 to +12 dB. How loud **Learn Normalize** sets models (see
  [Amp](blocks.md#amp-nam-models)). Changing it moves every model that has a Normalize by the same amount, so they stay
  level with each other; models at 0 dB (the file's level) don't move.

**Presets and Chains**

- **Tails Across Presets** [Ring out]: what delay repeats and reverb tails do when you load another preset.
  **Ring out**: they ring on after the load gap if the new preset's chain has that block, on or off. **Cut**: every
  preset change starts without them. **As before**: an off Delay's repeats ring on, an off Reverb's tail is dropped.
- **Wah in Fixed Chains** [On]: Fixed chains hold the Wah block (first, until you move it). Off: the eight only.
- **Delays at a Load** [Take the tempo]: Take the tempo, or Keep saved time (as before). Also on the MIDI card.

(The preset's own chain settings are on the Preset page: the gear on Home.)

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
- **Playback** [100%]: the USB and Bluetooth playback (the same as **USB and Bluetooth > Playback Level**).
- **Looper** [0 dB]: the loop's level (the same as **Loop level** on the Looper page).
- **Drums** [-6 dB]: the drum machine's level, -24 to +6 dB (the same as **Level** on the Drums page).
- **Level meters** [Off]: the same switch as **Appearance > Level Meters**.

The **Mixer** button action opens the page from anywhere (no button by default: **Knob and Buttons > Button
Shortcuts**); on the Tiny Stomp it is in the menu.

## DSP and Overloads

What the pedal does when a preset needs more of the processor than there is. All of it is explained in
[DSP load](dsp-load.md).

**Protection**

- **Overload Protection** [Lighten first]: Off, Lighten first or Switch blocks off; each option has its own help line.
- **Act After** [At once]: how long overloads go on before Overload Protection acts: At once, 0.5, 1, 2 or 3 s.
- **Wait After Switch** [On]: the first overload just after a preset change only mutes briefly.
- **Wait Length** [1.5 s]: how long that wait is (0.5 to 3 s).

**Warning**

- **DSP Limit Warning** [On]: a message when the load stays above 92 %.
- **Warn After** [2 s]: how long the load stays above 92 % before the warning (1 to 10 s).

**Guard**

- **Overload Guard** [On]: a block that would take the load over the limit stays off.
- **Guard Limit** [92 %]: 80, 85, 88, 90, 92 or 95 %.

**Display**

- **DSP Load in Top Bar** [On]: the DSP percentage in the status bar (the same as **Appearance > DSP Load**).

## Appearance

**Look**

- **Theme** [Midnight]: Midnight, Graphite, Ocean, Forest, Ember, Violet, Amber Terminal, Slate, Custom (colours set
  from a computer). All are dark. The screen previews each one as you turn.

  ![Midnight](images/theme-midnight.png) ![Graphite](images/theme-graphite.png) ![Ocean](images/theme-ocean.png) ![Forest](images/theme-forest.png)
  ![Ember](images/theme-ember.png) ![Violet](images/theme-violet.png) ![Amber Terminal](images/theme-amber-terminal.png) ![Slate](images/theme-slate.png)

- **Preset Name Size** [Auto]: Auto, Large, Medium.
- **Edited Mark** [\* by the name]: or **The word (as before)**: "Edited" in the status bar, "edited" in the preset list.
- **Chain Tiles Show** [Setting]: Setting, On / Off, Name only.
- **Scenes on Home** [Always]: Always, or When the preset has them.
- **Level Meters** [Off]: level meters on the screen (and for Open Stomp Manager): see
  [Level meters](home.md#level-meters). Off, the screen is as before and the pedal measures nothing.
- **Home Screen** [Performance]: the preset's name big with the chain as a strip of squares, which opens the chain
  (see [The Home screen](home.md)); or **Chain** (as before): the chain is Home.
- **Tile Labels** [Icons]: the chain's blocks show icons (a copy's number in a small badge); or **Names** (as before).
- **Block Controls** [Dials]: a block page's controls you turn show as a line of dials, the other rows scrolling
  under them (see [A block's page](home.md#a-block-s-page)); or **Sliders** (as before): every control a row.
- **Dial Position** [Top]: the dials under the block's card, or at the **Bottom** of the screen.

**Top Bar**

- **DSP Load** [On]: the DSP percentage in the status bar.
- **Battery** [% in the icon]: % in the icon, Icon, %, Icon and % (as before).
- **Footswitch Bar** [On]: the bar at the bottom of Home.

**Messages**

- **Message Time** [1.5 s]: 1 / 1.5 / 3 / 5 s.

## MIDI

More in [MIDI](midi-bluetooth-usb.md#midi).

**Channels**

- **Receive On** [All channels]: All channels, or Channel 1 to Channel 16.
- **Send On** [Receive channel]: Receive channel (the one it receives on; channel 1 when it receives on all), or
  Channel 1 to Channel 16.

**Messages**

- **Incoming**: opens the page of everything the pedal responds to ([Incoming](#incoming)). The row shows how many
  mappings there are.
- **Outgoing**: opens the page of what the pedal sends ([Outgoing](#outgoing)). The row shows how many are on, for
  example **5 of 7 on**.
- **MIDI Monitor**: opens the page of the last messages in and out ([MIDI Monitor](#midi-monitor)).

**CC Mapping**

- **MIDI Learn** [Off]: press to start (**Select a control, move a knob**), press again to stop.
- **Learn Into** [Global]: Global, or This preset (with no preset loaded, learning goes into the global map).
- **Add Mapping**: maps a free CC (from 20 up, skipping the fixed jobs' CCs) to **volume**, in the map **Learn Into** chooses, and opens its
  editor.

**Program Change**

- **PC Offset** [PC 0 = Preset 1]: or PC 1 = Preset 1: which program change loads preset 1 (and which one the pedal
  sends for it).

**Clock**

- **Clock Sets the Tempo** [Off]: MIDI clock sets the tap tempo.
- **Send Clock** [Off]: the pedal sends MIDI clock at the tap tempo (the same switch as **Outgoing > MIDI Clock**).
- **Delays at a Load** [Take the tempo]: Take the tempo, or Keep saved time (as before). Also on the Sound card.

**Ports**

- **USB MIDI** [On], **Bluetooth MIDI** [On]: off, nothing goes in or out on that port.
- **MIDI Thru** [Off]: messages that come in on one port go out of the other.

### Incoming

Everything the pedal responds to. First the fixed jobs, read only: **PC 0-99** (presets 1 to 100), **CC 69** (scene),
**CC 71 / 72** (previous / next preset), **CC 80-87** (blocks on/off), **CC 60 / 61** (looper rec / stop), **CC 62 /
63** (looper undo / clear), **CC 64** (tap tempo), **CC 68** (tuner) and **CC 70** (Home view: HOME). A fixed job that a mapping takes over is
dimmed and says **overridden**.

Then, under **Mapped**, one row per mapping: its CC (and channel, if it has its own) and what it drives, for example
**CC 20**, **Delay mix, Global**. Press a mapping to open its editor:

- **Message**: **CC Number**, and **Channel** [Receive channel]: or Channel 1 to Channel 16, for this mapping alone.
- **Target**: **Parameter** (every control a CC can drive), **Min** [0 %] and **Max** [100 %]: the control's value at
  CC 0 and at CC 127, in percent of its range. Min above Max reverses it.
- **Mapping**: **Map** [Global]: Global or This preset; **Remove** deletes the mapping.

### Outgoing

What the pedal sends when you change something on it, each a switch: **Preset Change** [On] (program change),
**Scene Change** [On] (CC 69), **Block On/Off** [On] (CC 80-87), **Tuner On/Off** [On] (CC 68), **Tap Tempo** [Off]
(CC 64), **MIDI Clock** [Off] (clock at the tap tempo) and **Mapped Parameters** [On] (their CC).

### MIDI Monitor

The last 32 messages in and out, newest first, with the port and the channel. Press to pause (and again to go on);
SAVE clears it. **Developer > MIDI and USB Monitor** is the same page.

## USB and Bluetooth

More in [USB audio interface](midi-bluetooth-usb.md#usb-audio-interface) and
[Bluetooth](midi-bluetooth-usb.md#bluetooth).

**USB Audio**

- **Record** [Processed]: Processed, Dry (DI), Both (L/R).
- **Record Level** [0 dB]: -12 to +12 dB.
- **Playback Level** [100 %]: 0 to 100 %, in 5 % steps (the Mixer's **Playback**).
- **Playback Follows Knob** [On]: the master knob sets the playback volume too.

**USB**

- **Screen Sharing** [Off]: lets Open Stomp Manager show the pedal's screen.

**Bluetooth**

- **Bluetooth** [On]: off powers the Bluetooth module down.
- **Bluetooth Audio** [On]: audio streamed to the pedal plays through the outputs.

## Power

**Charging**

- **Charge from Computer** [On]: off pauses charging while a computer is connected (Info shows **Paused
  (computer)**); a plain USB charger always charges. Switch it off if a computer's USB port cuts out while the pedal
  charges from it (an older port or an unpowered hub may not give enough current). Charging starts about 3 s after USB power comes.
- **Low Battery Warning** [10%]: Off, 5%, 10%, 20%. At that level (and not charging) the pedal shows **Battery low:
  N%**, and again every 5 minutes while the battery stays low.
- **Exact Battery Level** [On]: on battery, the level is worked out from the battery's full-resolution reading every
  3 s, so it holds steady and goes down about 1 % at a time as the battery runs down. Off: as the stock firmware, whose
  coarser reading moves in steps of about 5 % (the level shown walks toward each one 1 % every 3 s, and near a step's
  edge it can go down and back up). Either way, while charging the level only creeps up (charging makes the battery
  read high), and for 2 minutes after charging it doesn't rise.

**Startup**

- **Preset at Power-On** [Last used]: the same setting as on the Footswitches card.

The battery level on the screen moves slowly: 1 % at a time toward what the pedal measures. While charging the battery
reads high, so the level only goes up then, by at most 1 % a minute.

## Expression Pedal

The pedals: the full Dual Stomp's built-in pedal, the Tiny Stomp's Exp / Ctrl jack, and pedals and footswitches that
send MIDI; up to 8, all at once. See [Expression pedals](controls.md#expression-pedals). The mappings here are the
global ones; a preset's own are on its Preset page.

- **Pedals**: a row per pedal (**Built-in Pedal**, **Exp / Ctrl Pedal**, **Exp / Ctrl Footswitch**, **MIDI Pedal 1**, **MIDI Footswitch 1** …)
  showing its state and position; press it for its page. **No pedals configured** when there are none.
- **Add a Pedal**: opens **Listening** (the seconds left; press to start again) and **Cancel**. Move the pedal or press
  the footswitch: MIDI, or the Exp / Ctrl jack. It's added; a pedal then goes through **Calibrate** and **Footswitch**
  (**Add Its Footswitch**, **No Footswitch**), and its page opens.

**A pedal's page**

- **Position**: where it is now, in % (the built-in pedal and the jack also show the raw reading; **Not in use** when
  off, **Waiting** for a MIDI pedal that hasn't sent anything yet).
- **Built-in Pedal** [Auto] (the full Dual Stomp's): Auto (on only on a full Dual Stomp), Off (the pedal and its
  button do nothing), On. **Exp / Ctrl Jack** [Auto] (the Tiny Stomp's): Auto (an expression pedal or a footswitch, as
  plugged in), Off, Expression, Footswitch (also a dual one).
- **Wiring** [Auto] (the Tiny Stomp's pedal): Auto, Tip (the tip is the wiper: Roland, Boss, M-Audio, or a pot on a
  mono cable), Ring (Yamaha, Korg).
- **MIDI** (a MIDI pedal's): the CC and channel it sends.
- **Calibrate** (every pedal): its page: **Position** (where it is, and the reading), **Range** (the lowest and highest
  readings since it opened: rock the pedal fully back and fully forward), **Done** (keeps them as its ends: **Too
  little travel** if they're too close), **Cancel**. The Tiny Stomp's jack also learns its ends by itself as you rock
  the pedal.
- **Reset the Calibration**: back to the ends the pedal came with (**Calibration: as it came**; a MIDI pedal: 0 - 127).
- **States** [1; the built-in pedal: 2]: 1 to 4.
- **Remove Pedal** (**Remove Footswitch**): press twice; its global controls go too. Not on the built-in pedal.
- **State 1** … (**Controls** with one state): a row per control (**Delay mix** [0-100 %]: press it to set **At
  Heel**, **At Toe**, its **State**, **Map** (global or this preset), or **Remove** it), then **Add Control**: go to a
  control and press it; it's added and you're back on its row.
- **Footswitches**: **Add a Footswitch**, then press it (up to 2).
- **Footswitch 1: CC 80, Ch 1** (or **Built-in button**, **Tip switch**, **Ring switch**): **Action** [Next State on
  a pedal, Toggle Controls on a footswitch]: Next State, Toggle Controls, a footswitch job, Tuner, Footswitch mode.
  With Toggle Controls, its controls (**Off** / **On** values) and **Add Control**. **Remove Footswitch 1**.

## Info and Reset

Two rows: **Info** (under **About**) opens the Info page, and **Reset All Settings** (under **Reset**) puts every
setting back to its default.

### Info

Read only. Turn to scroll.

| Row | Shows |
|---|---|
| **Firmware** | The version and build, for example `1.2.0 build 159`. |
| **Uptime** | Time since power-on (hours:minutes:seconds). |
| **Battery** | The level in % and the battery voltage (**measuring...** just after power-on). |
| **Charging** | **Yes**, **No**, or **Paused (computer)** (see **Charge from Computer**). |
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
| **Voltage** | The battery voltage to the millivolt (**measuring...** just after power-on). |

### Reset All Settings

Press **Reset All Settings**, then again within 3 s (**Press again to confirm**). The pedal says **Settings reset to
defaults**. This puts every setting back to its default: the buttons, the footswitches and their lights, the theme
and its custom colours, the Global EQ, the looper, drums and tuner settings, the expression pedals (added pedals are
removed) and their global controls, and the global MIDI CC map. Presets, NAM models, IRs and installed effects are not touched.

## Developer

Tools for testers: they show what the pedal's hardware is doing, so you can send pin data and crash details with a
bug report. Normal use doesn't need this card.

**Tools**

- **Pin Monitor**: every GPIO pin: its pad, what the pedal uses it for (when that is known) and its mode (**In**,
  **Out** or **Alt n**, or an ADC reading). Pins that change are highlighted. A press switches between all pins and
  the changing ones only; SAVE saves a report.
- **Find a Port**: finds the pins a jack uses, for a jack Open Stomp doesn't use yet (it is how the Tiny Stomp's
  Exp / Ctrl pins were found). Three steps, a press after each: unplugged, plugged in, then move what is plugged in. It then lists the
  pins that changed. SAVE saves a report.
- **Controls Test**: every button and footswitch, down or up, with a count of its presses; the knob's two pins; the
  volume knob; the expression pedal (when there is one).
- **Audio and DSP**: the DSP load, overloads and levels.
- **MIDI and USB Monitor**: the same page as **MIDI > MIDI Monitor**.
- **Battery and Power**: the battery (its level, and its **Voltage** to the millivolt: a load such as the amp or
  Bluetooth shows as a small dip), charging and USB power.
- **Crash Log**: the crash or hang the last start showed, if there was one (**No crash since the last start**).

**Settings**

- **Advanced Settings**: opens a page of settings normal use doesn't need:
  - **Screen Updates** [Whole frames]: Whole frames, or Faster (may show lines across the screen on fast knob turns).
  - **Settings Home** [Cards]: Cards, or List (as before): the cards as a plain list.
  - **CPU Data Cache** [On]: leave on; it is there for troubleshooting.

**Reports**

- **Save a Report**: saves the pins as they are now, Find a Port's result and the last crash, for a bug report. Open Stomp Manager
  reads it over USB (the USB command `report`).

## Looper, Drums and Tuner

These have no card: their settings are on their own pages.

- **The Looper page** (EQ + Mod): **Loop level** [0 dB] (-12 to +6 dB), **Position** [After the effects] (or Before
  the effects), **After recording** [Play] (what the left switch does to end a recording: Play, or Overdub),
  **Footswitches** [On its page only] (On its page only: leaving the page ends Looper mode; or Until switched off),
  **Start on opening** [Off] (on: opening the page switches Looper mode on), **Stop** [Immediate], **Record starts**
  [On press], **Sync to drums** [Off], **Overdub decay** [Off], **Undo** [Several levels], **Half speed** [Off] and
  **Reverse** [Off]: see [Tuner, Looper and Drums](tuner-looper-drums.md).
- **The Drums page** (Delay + Reverb): **Pattern** [Rock], **Tempo** [100 BPM], **Level** [-6 dB], **Tempo follows
  tap** [On], **Start on opening** [Off] (on: opening the page starts the drums). The page's On / Off starts and stops
  them.
- **The tuner**: the two chips at the bottom of its screen. **Output** [Dry (DI)]: Dry (DI), or Muted; pressing the
  knob switches it. **A4** [440 Hz]: 430 to 450 Hz; turning the knob changes it. Both are kept for next time.

What the button pairs do is on the Knob and Buttons card (**Looper and Drums Buttons**). See
[Tuner, Looper and Drums](tuner-looper-drums.md).

## Switches back to the old way

Where a feature changed how the pedal behaves, a setting brings back the earlier behaviour:

| Setting | Old way |
|---|---|
| Footswitches > **Tap Both: Tuner** and **Hold Both: Nothing** | Both footswitches open the tuner at once. |
| Footswitches > **Looper Mode: Footswitch cycle** | Looper mode in the tap-both cycle; EQ and Mod act alone. |
| Knob and Buttons > **EQ + Mod: Looper Page: Off** | EQ + Mod switch Looper mode with no page. |
| Looper page > **Footswitches: Until switched off** | Looper mode stays on after you leave the page. |
| Looper page > **Start on opening: On** | Opening the page also switches Looper mode on. |
| Knob and Buttons > **Delay + Reverb Buttons: Blocks only** | No drums combination. |
| Knob and Buttons > **Delay + Reverb: Drums Page: Off**, Drums page > **Start on opening: On** | As for the looper. |
| Footswitch Lights > **Colours: Yellow (as before)** | Yellow lights only. |
| Footswitch Lights > **Looper Lights: Mode colour**, **Tuner Lights: Yellow** | One colour for the looper and tuner. |
| Appearance > **Scenes on Home: When the preset has them** | Scene boxes hidden on presets without scenes. |
| Developer > Advanced Settings > **Screen Updates: Faster** | Faster drawing, with possible lines on fast turns. |
| Developer > Advanced Settings > **Settings Home: List (as before)** | Settings as a list instead of cards. |
| Knob and Buttons > **List Settings: Hold opens the list** | A press edits a list row in place. |
| DSP and Overloads > **Overload Protection: Switch blocks off** | After an overload, the heaviest block goes off at once, without the Fitted Filter and Cab Length steps first. |
| DSP and Overloads > **Overload Guard: Off**, **Wait After Switch: Off** | No guard; overloads after a preset change are handled like any other. |
| Preset page > **Chain: Fixed** | The eight blocks, each on or off. |
| Appearance > **Battery: Icon and % (as before)** | The percentage beside the battery icon. |
| Appearance > **Edited Mark: The word (as before)** | "Edited" in the status bar instead of a \* after the name. |
| Sound > **Wah in Fixed Chains: Off** | Fixed chains of the eight blocks, no Wah. |
| Sound > **Tails Across Presets: As before** | An off Delay's repeats ring on after a preset change, an off Reverb's tail is dropped. |
| Expression Pedal > Built-in Pedal > **Built-in Pedal: Off** | The full Dual Stomp's pedal and its button do nothing. |
| Expression Pedal > **Exp / Ctrl Jack: Off** | The Tiny Stomp's jack does nothing (as before build 122). |
| MIDI > **Delays at a Load: Keep saved time** | A Delay on Sync: Tempo plays its saved time after a preset or scene load, until the next tap or clock change. |
| Sound > **Output: Mono** | Both outputs carry the same mono sound, as before 1.1.0. |
| Sound > **Input De-emphasis: Off** | The brighter input of versions before 1.2.1. |
| Appearance > **Home Screen: Chain** | The chain view is Home, as before 1.2.0. |
| Appearance > **Tile Labels: Names** | Block names on the chain's tiles instead of icons. |
| Appearance > **Block Controls: Sliders** | Every control on a block page is a slider row, as before 1.2.1. |
| Knob and Buttons > **Double Press Resets: Off** | A double press on a block's control doesn't reset it. |
| Knob and Buttons > **Settings + Save Icons: Off** (Tiny Stomp) | No wrench or floppy disk on the Performance Home. |
| Looper page > **Undo: Last layer only** | Undo takes back only the last layer. |
| Footswitches > **Right Footswitch: Delay on/off** | The right footswitch's Stomp job before 1.2.0. |
