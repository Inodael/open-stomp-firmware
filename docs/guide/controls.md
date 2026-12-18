# The controls

The Dual Stomp Lite and the Dual Stomp have the same controls; the Dual Stomp adds an expression pedal. The Tiny Stomp
has only the footswitches and the two knobs: see [Tiny Stomp: knob only](#tiny-stomp-knob-only). Names in **bold** are
what the screen shows.

| Control | What it does |
|---|---|
| Master knob | Output volume: the pedal's sound, the looper and the drums (and USB playback, unless **Settings > USB and Bluetooth > Playback Follows Knob** is off). It is not part of presets. |
| Edit knob (turn) | Moves the selection, or changes the value being edited. On the Performance Home with no outline, steps through the presets. |
| Edit knob (press) | Opens or selects what is highlighted; on a value being edited, finishes the edit. Twice quickly on a block's dial or slider: back to its default (**Settings > Knob and Buttons > Double Press Resets**). |
| Edit knob (hold) | In the chain view: picks up a block to move it. On a list setting: edits it in place. |
| Left / right footswitches | Depend on the footswitch mode (Presets, Scenes, Stomp, Looper). See [Footswitch modes](footswitches.md). |
| Both footswitches | Tapped: the next footswitch mode. Held: the tuner. (Both can be changed: **Settings > Footswitches > Both Footswitches**.) |
| **HOME**, **SYS**, **SAVE**, **G-EQ** | Back, Settings, Save, Global EQ (by default). |
| Eight module buttons | **Gate**, **OD/FX**, **Amp**, **Cab**, **EQ**, **Mod**, **Delay**, **Reverb**: open that block's page. Each button is lit while its block is on (in a Free chain: while one of its kind in the chain is on; all are dark in the tuner). The Wah and the Split have no button. |
| Expression pedal (full Dual Stomp only) | Volume, or the Wah block (its button steps between them), or any controls you add. See [The full Dual Stomp's pedal](#the-full-dual-stomp-s-pedal). |
| Exp / Ctrl jack (Tiny Stomp only) | An expression pedal or a footswitch. See [The Tiny Stomp's Exp / Ctrl jack](#the-tiny-stomp-s-exp-ctrl-jack). |
| MIDI pedals and footswitches | Any that send MIDI (Bluetooth, USB, a MIDI interface), several at once. See [Expression pedals](#expression-pedals). |

## Tiny Stomp: knob only

The Tiny Stomp has the two footswitches, the master knob and the edit knob, and none of the other buttons. What those
buttons do is on the screen instead:

- **Holding the edit knob is Back**, everywhere: in lists, on pages, in Settings, in the tuner. Lists and pages also
  have a **<** Back button as their first knob stop.
- **The menu.** On the chain view Home, the menu icon (three bars, top left) is the first knob stop; on the
  Performance Home, press the knob, then turn left past the scenes, the gear, Save and Settings. Press it for **Settings**,
  **Global EQ**, **Tuner**, **Looper**, **Drums** and **Mixer**. Selected, it's underlined. Pressing the knob twice
  fast on Home opens the menu too, wherever the knob is (on a block page a double press resets a dial instead). Holding the knob on Home also opens it; on a block, a hold
  still picks the block up to move it. In the chain view (opened from Home's chain strip) the top-left button is
  **Back** instead, and a hold goes back to Home.
- **Settings and Save.** On the Performance Home, the wrench and the floppy disk (top left, under the menu icon) do
  what SYS and SAVE do on the other pedals: the wrench opens **Settings**, the floppy disk the save list. Turning left
  from the preset name, the knob goes to the scenes, the gear, Save, Settings, then the menu icon.
- **Saving.** On the Performance Home, the floppy disk opens the save list; the gear (the Preset page) also has
  **Save / rename**. (With the menu icon, the gear, the wrench or the floppy disk selected, the footswitch bar says
  what they hold: **Settings, Tuner, Looper, Drums**, **Preset Settings**, **Global Settings** and **Save Preset**.) On
  the Name page, hold the knob for **Store the preset**, **Delete letter** and **Back to the list**.
- **Blocks on and off.** Open the block's page and press its top card, or use a footswitch in Stomp mode.
- **Updating the firmware.** Update mode is the same as on the other pedals: hold both footswitches while switching the pedal
  on, with the USB cable plugged in (see [Entering update mode](install.md#entering-update-mode)).

![The Tiny Stomp's Home: the menu icon selected](images/tiny-home.png) ![The menu](images/tiny-menu.png)

The Tiny has no footswitch lights and no buttons to remap, so Settings doesn't show them. Instead,
**Settings > Knob and Buttons** has a **Menu** section:

- **Open the Menu** [Icon and hold]: Icon and hold, Icon on Home (a hold on Home does nothing), Hold on Home (no icon).
- **Double Press Opens It** [On]: two quick presses on Home open the menu. The first press does what it always does
  (opens a block, the preset list); the second, within 0.4 s, goes back to Home and opens the menu. Off, the second
  press is a press on what the first opened.
- **Footswitches in Menus** [As on Home]: As on Home, Left: back, right: Home, or Left: back, right: press. Away from
  Home, the footswitches can step back and select, so you can find your way with your feet.
- **Settings + Save Icons** [On]: the wrench and floppy disk on the Performance Home. Off, they're gone (as before
  1.2.1-beta.1).

Where this guide says to press HOME, SYS, SAVE or G-EQ, use Back (hold), the wrench, the floppy disk, the menu, or
the gear.

**The jacks.** The Tiny Stomp has three: **in**, **out / phones** (the output is also the headphones jack; see
[Stereo output](blocks.md#stereo-output)) and **exp / ctrl**: see [The Tiny Stomp's Exp / Ctrl
jack](#the-tiny-stomp-s-exp-ctrl-jack).

## Expression pedals

**Settings > Expression Pedal** lists your pedals: the full Dual Stomp's built-in pedal (always there), the Tiny
Stomp's Exp / Ctrl jack, and any pedal or footswitch that sends MIDI (over Bluetooth, USB or a MIDI interface). Up to
8, all playing at once, each moving its own controls. Each row shows where the pedal is now (and its state).

![Settings > Expression Pedal: a MIDI pedal and a MIDI footswitch](images/settings-expression.png)

**Adding one.** Press **Add a Pedal**. Its page says **Listening**: move the pedal, or press the footswitch. The
Tiny Stomp listens to everything that comes in, MIDI and the Exp / Ctrl jack alike:

- a CC moving through values, or the jack's pedal moved through about a quarter of its travel: a pedal (**MIDI Pedal
  1**, **Exp / Ctrl Pedal**);
- a CC that only jumps between 0 and 127, a note, a program change, or a footswitch in the jack: a footswitch
  (**MIDI Footswitch 1**, **Exp / Ctrl Footswitch**), with footswitches only.

A footswitch is added and its page opens. A pedal goes on to two more steps:

1. **Calibrate**: rock it fully back and fully forward. **Range** shows the lowest and highest readings it reached;
   press **Done** to keep them as its ends (**Cancel** leaves them as they were).
2. **Footswitch**: if the pedal has one (a toe switch, or a footswitch on its own cable), press **Add Its Footswitch**,
   then press it: it's tied to the pedal, on **Next State**. **No Footswitch** skips this.

Then its page opens, on **Add Control**. After a minute with nothing, or **Cancel**, or HOME, it stops listening.

![Calibrate: the range it has reached](images/pedal-calibrate.png)

**A pedal's page.** Press a pedal in the list:

![A MIDI pedal's page](images/pedal-page.png) ![Its controls](images/pedal-page-2.png)

- **Position**: where it is now. A MIDI pedal's page shows its **MIDI** CC; the built-in pedal and the jack have
  their own settings here (below).
- **Calibrate**: as when you added it: rock it fully back and forward, **Done**. **Reset the Calibration**: back to
  the ends it came with (a MIDI pedal: 0 to 127).
- **States** [1]: up to 4. Each state moves its own controls; a footswitch set to **Next State** steps through them, as
  the full Dual Stomp's button switches between volume and wah.
- Under **State 1** (or **Controls** with one state): a row per control, then **Add Control**. Press **Add Control**:
  the pedal goes to Home, and the bar at the bottom says **Select a control and press it**. Go to the control (open
  its block's page and select its row, or its On / Off, or a Settings row) and press the knob. It's added (heel 0 %,
  toe 100 %) and you're back on its row. A control that can't be mapped says so and stops; HOME on Home, or waiting
  a minute, cancels.
- A control's row shows its range (**0-100 %**). Press it to set **At Heel** and **At Toe** (in percent of the
  control's own range; heel above toe turns it round: one control up while another goes down), move it to another
  **State**, make it this preset's only (**Map**), or **Remove** it.
- **Footswitches**: **Add a Footswitch**, then press it: the pedal's toe switch, a MIDI one, the jack's, the built-in
  button. Two a pedal. Each has an **Action**: **Next State** (a pedal's default; it gives the pedal two states),
  **Toggle Controls** (a footswitch's default: its own controls, added with its **Add Control**, each with an **Off**
  and an **On** value, switch between them on each press), or a footswitch's job (a block on / off, Previous / Next
  preset or scene, a scene, Tap tempo, the looper), **Tuner**, **Footswitch mode**. **Remove Footswitch 1** takes it
  away.
- **Remove Pedal**: press twice. Its controls go too.

**A state that moves the Wah's Position switches the Wah.** On a pedal with states, stepping to that state turns the
Wah block on, any other state turns it off; and switching the Wah on or off elsewhere (a preset, a scene, MIDI)
picks that state. So any pedal with a footswitch can be a volume / wah pedal: state 1 **Volume pedal**, state 2 **Wah
pos** (the Wah's Position). Volume pedal is a control of its own: the master volume's curve, heel silent, toe full,
on top of the master knob.

**This preset's own.** The mappings here are the global ones. A preset can have its own: on its Preset page (the gear
by the preset name), under **Mappings**, turn **Follow Global** off. Each pedal is listed there with its **Position**,
the preset's controls per state and **Add Control**; they replace the global ones for that state while the preset is
loaded and are saved with it (SAVE). **Add a Pedal** works from there too, and brings you back. See [A preset's own
mappings](presets-and-scenes.md#a-preset-s-own-mappings).

MIDI learn works with the pedal you own: Settings > MIDI > **MIDI Learn**, select a control and rock the pedal through
a quarter of its travel; that maps the state it's in. Over USB, pedal *n*'s state *s* is "CC" 123 + 4 *n* + *s*
(the built-in pedal's states 1 and 2: 128 and 129, as its slots A and B were), its footswitch *b*'s toggle controls
157 + 2 *n* + *b*.

### The full Dual Stomp's pedal

The built-in pedal is always on the list, as **Built-in Pedal**, set up as the stock firmware's: two states (state 1
**Volume pedal**, state 2 the Wah's Position), and its button on **Next State**: Wah on, the pedal is a wah; Wah off,
a volume pedal. Mappings made before build 124 for slot A and B are its states 1 and 2; the old **Pedal Button**
setting becomes the button's Action. Change any of it on its page. It can't be removed; **Built-in Pedal** [Auto]
turns it off.

The pedal does not use the full range of its sensor, so calibrate it once: on its page, **Calibrate**, rock it fully
back and fully forward, then **Done**. **Position** shows where it reads now. The ends have a small dead zone,
so fully back and fully forward reach 0 % and 100 %.

The status bar shows what the built-in pedal (or the Tiny Stomp's jack pedal) does now, left of the DSP load: **VOL**,
**WAH**, **EXP**, or **EXP 1** to **EXP 4** (its state) when it has states.

## The Tiny Stomp's Exp / Ctrl jack

The Tiny Stomp's third jack takes an expression pedal or a footswitch. Plug it in and **Add a Pedal** (move the
pedal, or press the footswitch): it's added as **Exp / Ctrl Pedal** or **Exp / Ctrl Footswitch**. The pedal tells
which is plugged in after half a second (**Exp / Ctrl Jack** on its page: Auto; or set **Expression**, **Footswitch** or
**Off** yourself), and that nothing is the moment you unplug it.

**An expression pedal** (a TRS cable: tip, ring, sleeve) has the settings of any pedal (states, controls, a MIDI
button), and:

- **Wiring** [Auto]: most pedals (Roland, Boss, M-Audio) have the pot's wiper on the tip; Yamaha and Korg pedals have
  tip and ring the other way round. Auto tells them apart once you move the pedal. **Tip** uses the tip only: set it
  for a pot on a mono (TS) cable, such as a passive guitar's or bass's volume knob.
- **It calibrates itself**: rock it once from heel to toe and back; the ends it reaches are kept (also after you
  switch off). Adding it, and **Calibrate**, set them too, and **Reset the Calibration** starts again.
- A pedal with tip and ring swapped has most of its reading at the heel end; the pedal straightens that, so it
  moves evenly, if a little less finely near the toe.

**A footswitch** (a mono cable: tip and sleeve): Toggle Controls, a footswitch's job, Tuner, Footswitch mode. A dual
footswitch on a TRS cable (set Exp / Ctrl Jack to **Footswitch**): **Add a Footswitch** on its page and press the
other switch for its second one. A footswitch held down while you plug it in does nothing until you let go.

On a Dual Stomp Lite the list starts with **No pedals configured**: add MIDI pedals and footswitches. The Wah block is
there all the same: drive its **Position** with a MIDI pedal or turn it with the knob.

## Default button layout

| Button(s) | Action |
|---|---|
| HOME | **Back**: one step back (a value being edited, a page, a list). On Home: switches between the Performance Home and the chain view. |
| SYS | **Settings**: opens and closes Settings. On the Name page it deletes a letter. |
| SAVE | **Save**: opens the save list. |
| G-EQ | **Global EQ**: opens the Global EQ page. Pressed on that page: switches the global EQ on or off. |
| A module button | Opens its block's page. Pressed again on that page: switches the block on or off. With more than one of that kind in a Free chain, each press opens the next one instead (switch them with the card). With none in the chain, it says **Delay: not in the chain** (and so on). |
| EQ + Mod together | **Looper**: opens the Looper page. |
| Delay + Reverb together | **Drums**: opens the Drums page. |

When a button is part of a combination (like EQ + Mod), a press on it alone waits up to 80 ms for the other
button, or acts as soon as you let go. You should not notice the wait.

## Remapping the buttons

In **Settings > Knob and Buttons > Button Shortcuts**, every action below can go on any of HOME, SYS, SAVE, G-EQ and the eight module buttons, alone or as a combination
of buttons pressed together. The knob and the footswitches are not remapped here (the footswitches are set on the
**Footswitches** card).

The page groups the actions. **Pages**: **Settings**, **Global EQ**, **Mixer** (the [Mixer](settings.md#mixer)
page), **Home Page** (straight to Home), **Looper**, **Drums**. **Tools**: **Tuner**, **Tap Tempo**, **Back**,
**Save**. **Presets and Scenes**: **Previous Preset**, **Next Preset**, **Previous Scene**, **Next Scene**,
**Footswitch Mode** (the next mode in the cycle). **Blocks**: **Block Pages** opens a page of the eight blocks' page
actions (**Gate** ... **Reverb**), **Block On/Off** one of their on/off actions.
**Home Page**, **Tuner**, **Tap Tempo**, the preset and scene steps, **Footswitch Mode**, **Mixer** and the on/off
actions have no buttons until you give them some.

To set one:

1. Press its row. It shows **Press buttons...**.
2. Press the button, or the buttons for a combination (all at once, or one after another before you let go of the
   last). When all are up, they belong to that action.
3. If another action had exactly those buttons, the two actions swap.

Turning the knob cancels (**Buttons: not changed**). Pressing the knob leaves the action with no buttons (not allowed
for **Back** and **Settings**: they always keep a button). After 15 s with no press, it cancels. **Reset the Buttons**
(on the Knob and Buttons card, below **Button Shortcuts**) puts everything back as the pedal came (**Buttons: as they
came**).

Each row shows its buttons (**EQ + Mod**, **None**). A row that ends in **(off)** has buttons that do nothing now: the
**Looper** pair while **Footswitches > Looper Mode** is **Footswitch cycle**, the **Drums** pair while **Knob and
Buttons > Delay + Reverb Buttons** is **Blocks only**. Giving that action buttons again switches those settings back (to **Both**
and **Drums**).

**Block Buttons** (Knob and Buttons): **Open the page** (default) or **Switch on/off**. With **Switch on/off**, a module button switches its
block on or off without leaving the screen you are on, and G-EQ only switches the global EQ.

In the tuner, only **Back** and **Tuner** do anything (they close it).
