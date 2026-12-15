# The controls

The Dual Stomp Lite and the Dual Stomp have the same controls; the Dual Stomp adds an expression pedal. The Tiny Stomp
has only the footswitches and the two knobs: see [Tiny Stomp: knob only](#tiny-stomp-knob-only). Names in **bold** are
what the screen shows.

| Control | What it does |
|---|---|
| Master knob | Output volume: the pedal's sound, the looper and the drums (and USB playback, unless **Settings > USB and Bluetooth > Playback Follows Knob** is off). It is not part of presets. |
| Edit knob (turn) | Moves the selection, or changes the value being edited. |
| Edit knob (press) | Opens or selects what is highlighted; on a value being edited, finishes the edit. |
| Edit knob (hold) | On Home: picks up a block to move it. On a list setting: edits it in place. |
| Left / right footswitches | Depend on the footswitch mode (Presets, Scenes, Stomp, Looper). See [Footswitch modes](footswitches.md). |
| Both footswitches | Tapped: the next footswitch mode. Held: the tuner. (Both can be changed: **Settings > Footswitches > Both Footswitches**.) |
| **HOME**, **SYS**, **SAVE**, **G-EQ** | Back, Settings, Save, Global EQ (by default). |
| Eight module buttons | **Gate**, **OD/FX**, **Amp**, **Cab**, **EQ**, **Mod**, **Delay**, **Reverb**: open that block's page. Each button is lit while its block is on (in a Free chain: while one of its kind in the chain is on; all are dark in the tuner). The Wah and the Split have no button. |
| Expression pedal (full Dual Stomp only) | Volume, or the Wah block, or any control you map to it. Its button switches between slot A and slot B. See [Expression pedal](#expression-pedal-full-dual-stomp). |

## Tiny Stomp: knob only

The Tiny Stomp has the two footswitches, the master knob and the edit knob, and none of the other buttons. What those
buttons do is on the screen instead:

- **Holding the edit knob is Back**, everywhere: in lists, on pages, in Settings, in the tuner. Lists and pages also
  have a **<** Back button as their first knob stop.
- **The menu.** On Home, the menu icon (three bars, top left) is the first knob stop. Press it for **Settings**,
  **Global EQ**, **Tuner**, **Looper**, **Drums** and **Mixer**. Selected, it's underlined. Pressing the knob twice
  fast on Home opens the menu too, wherever the knob is. Holding the knob on Home also opens it; on a block, a hold
  still picks the block up to move it.
- **Saving.** The gear right of the preset name opens the Preset page; its **Save / rename** opens the save list.
  (With the menu icon or the gear selected, the footswitch bar says what they hold: **Settings, Tuner, Looper,
  Drums** and **This preset: save, chain**.) On
  the Name page, hold the knob for **Store the preset**, **Delete letter** and **Back to the list**.
- **Blocks on and off.** Open the block's page and press its top card, or use a footswitch in Stomp mode.
- **Updating the firmware.** Update mode is the same as on the other pedals: hold both footswitches while plugging in
  the USB cable (see [Entering update mode](install.md#entering-update-mode)).

![The Tiny Stomp's Home: the menu icon selected](images/tiny-home.png) ![The menu](images/tiny-menu.png)

The Tiny has no footswitch lights and no buttons to remap, so Settings doesn't show them. Instead,
**Settings > Knob and Buttons** has a **Menu** section:

- **Open the Menu** [Icon and hold]: Icon and hold, Icon on Home (a hold on Home does nothing), Hold on Home (no icon).
- **Double Press Opens It** [On]: two quick presses on Home open the menu. The first press does what it always does
  (opens a block, the preset list); the second, within 0.4 s, goes back to Home and opens the menu. Off, the second
  press is a press on what the first opened.
- **Footswitches in Menus** [As on Home]: As on Home, Left: back, right: Home, or Left: back, right: press. Away from
  Home, the footswitches can step back and select, so you can find your way with your feet.

Where this guide says to press HOME, SYS, SAVE or G-EQ, use Back (hold), the menu, or the gear.

**The jacks.** The Tiny Stomp has three: **in**, **out / phones** (the output is also the headphones jack; see
[Stereo output](blocks.md#stereo-output)) and **exp / ctrl**. Open Stomp doesn't use the exp / ctrl jack yet: an
expression pedal or footswitch plugged in there does nothing.

## Expression pedal (full Dual Stomp)

The full Dual Stomp has a built-in expression pedal with a button at its top. The pedal has two slots, and the button switches between them, as on the stock firmware:

- **Slot A** is a volume pedal (heel: silent, toe: full; on top of the master knob).
- **Slot B** is the Wah: the pedal moves the **Wah** block's Position (heel: dark, toe: bright). The button switches the
  Wah block on and off, and slot B goes with it: Wah on, the pedal is a wah; Wah off, it is a volume pedal again. If
  the chain has no Wah block, the button switches between the slots and slot B does nothing until you map it.

**Making a slot control something else.** Either slot can drive any control instead of the volume or the wah:

1. Open **Settings > Expression Pedal** and press **Slot A** (or **Slot B**). The row says **Select, move pedal**.
2. Go to the control: open its block's page and select its row (or a Settings row).
3. Rock the pedal through about a quarter of its travel. The pedal now drives that control, whichever slot is in use
   when you map it.

The **Slot A** and **Slot B** rows say what each slot drives: **Volume**, **Wah**, or the control's name ("+1" when a
slot drives more than one). While a slot is mapped, three more rows show under it:

- **A at Heel** and **A at Toe** (or **B at …**): the control's value at each end of the pedal's travel, in percent
  of the control's own range. Heel above toe turns the pedal round. They change every control the slot drives.
- **Clear Slot A** (or **B**): removes the mapping, so the slot is the volume pedal (or the wah) again.

**Learn Into** (also on Settings > MIDI) chooses whether a new mapping is global or for this preset only; a
preset's mapping replaces the global one while that preset is loaded, and is saved with it (SAVE). Pressing **Slot A**
again before you move the pedal cancels; so does waiting a minute. Mapping also works from MIDI learn
(Settings > MIDI > **MIDI Learn**, then select a control and rock the pedal): that maps the slot in use. Over USB
and in the Manager, slots A and B are CCs 128 and 129.

The pedal does not use the full range of its sensor, so calibrate it once: Settings > Expression Pedal > **Calibrate**, rock it fully back and press, then fully forward and press. **Position** shows where it reads now. The ends have a small dead zone, so fully back and fully forward reach 0 % and 100 %.

The status bar shows what the pedal does now, left of the DSP load: **VOL**, **WAH**, or **EXP A** / **EXP B** when that slot is mapped (or slot B with no Wah
in the chain).

On a Dual Stomp Lite the pedal settings are hidden. The Wah block is there all the same: drive its **Position** with a
MIDI expression pedal (map a CC to it with MIDI learn) or turn it with the knob.

## Default button layout

| Button(s) | Action |
|---|---|
| HOME | **Back**: one step back (a value being edited, a page, a list). |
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
