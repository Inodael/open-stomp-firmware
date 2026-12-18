# Footswitch modes and lights

The two footswitches change job with the mode, which the footswitch bar at the bottom of Home shows in the middle.
The footswitches have four modes:

| Mode | Left | Right |
|---|---|---|
| **Presets** | Previous saved preset | Next saved preset |
| **Scenes** | Previous scene | Next scene |
| **Stomp** | **Left Footswitch** job (default **Tap tempo**) | **Right Footswitch** job (default **Per Preset**) |
| **Looper** | Record / play / overdub | Stop / play |

Presets mode skips empty slots and wraps from the last preset to the first. With **Wrap Around** off it stops there:
the bar shows **-** on that side and a press says **Last preset** (or **First preset**). Scenes always wrap. The
footswitch bar shows the mode and where each switch goes; with no saved presets it says **No presets saved yet: SAVE
stores one** (on the Tiny Stomp: **No presets yet: the gear > Save / rename**).

![Presets mode: the previous and next presets](images/mode-presets.png) ![Stomp mode: Tap tempo and Per Preset](images/mode-stomp.png)

**Both footswitches:**

- **Tapped** (pressed together, let go before the hold time): the next mode in the cycle. If no other mode is in the
  cycle, it says **Footswitches: no other mode in the cycle**.
- **Held** for the hold time (0.8 s by default): the tuner opens while you still hold them.

"Together" means within 80 ms of each other, so a single footswitch waits that long (or until you let go) before it
acts. With **Hold Both: Nothing**, tapping both acts as soon as both are down.

**Settings > Footswitches** sets what tap and hold do, the hold time, which modes are in the cycle (**Mode Cycle**),
and the Stomp jobs ([Settings > Footswitches](settings.md#footswitches)). On the Tiny Stomp, **Settings > Knob and
Buttons > Footswitches in Menus** can make them Back and Home (or Back and a press) away from Home. Looper mode is in the cycle only when
**Looper Mode** there is **Footswitch cycle** or **Both**; by default you reach it with EQ + Mod (on the Tiny Stomp: the menu's **Looper**) ([Looper](tuner-looper-drums.md#looper)).

**Stomp jobs** (each side can be any one of): **Previous preset**, **Next preset**, **Gate on/off** ... **Reverb
on/off**, **Tap tempo**, **Previous scene**, **Next scene**, **Scene 1** ... **Scene 4**, **Looper: rec / play / dub**,
**Looper: stop / play**, then the second and third blocks of a kind: **OD/FX 2 on/off**, **OD/FX 3 on/off**, **EQ 2**
and **3**, **Mod 2** and **3**, **Delay 2** and **3**, **Reverb 2**, **Wah on/off**, and **Per Preset**.

With more than one block of a kind in a Free chain, Home names them **OD/FX 1**, **OD/FX 2** and so on, and a job
switches the block with that name: **OD/FX 2 on/off** is the one Home calls OD/FX 2. **OD/FX on/off** switches the
first.

### Per Preset

A **Per Preset** footswitch does what the loaded preset says: it switches one setting between two values. It is the
right footswitch's default (settings saved before it came keep their job).

1. Hold the footswitch. The bar says **Select option, then FS**.
2. To switch a block on and off: just switch it (on Home, with its button, the other footswitch or MIDI). It is
   mapped at once. For any other setting: open a block's page, select a row and tap the footswitch, then go on.
3. **Select 1st**: set the first value with the knob and tap. **Select 2nd**: set the second value and tap.

Any row works, including a block's **Type**, the Amp's **Model** / **Variant** and the Cab's **IR** (a new model or IR
takes a moment to load, as when you pick it on the page). A copy's Type (OD/FX 2, Delay 2, ...) starts from that
type's default knobs each time it switches, as it does when you turn the row.

A press now flips the setting between the two values; the footswitch bar shows the setting and its value, and the
light is lit on the 2nd value. Hold the footswitch while mapping to cancel, or after to map something else. A preset
that has no mapping says **Hold to map**. The mapping is part of the preset: mapping marks the preset edited, and you
save it as usual. Each footswitch has its own.

**After a Preset: Scenes** (off by default): when on, loading a preset while the footswitches are in Presets mode
(with them, from the list or by MIDI) switches them to Scenes mode, so you can go straight to the scenes of the preset you picked. (Scenes must be in the cycle.)

## Footswitch lights

The Tiny Stomp has no footswitch lights; this is for the Dual Stomp Lite and the Dual Stomp.

Each footswitch light can be blue, yellow, white, light blue or warm white. By default the colour shows the mode:

| Mode | Default colour |
|---|---|
| Presets | Yellow |
| Scenes | Blue |
| Stomp | White |
| Looper | Light blue (and by state, below) |

What a light means:

- Presets and Scenes: lit; it blinks off briefly when pressed.
- Stomp: lit while its block is on (dark if a Free chain doesn't have that block), lit while its scene is the
  current one, or flashing on the beat for **Tap tempo**.
- Looper (**Looper Lights: By state**, the default): each switch is lit in the colour of what it is doing and dim in
  the colour of what a press will do (record blue, play yellow, overdub white). Left: empty dim blue, recording (or armed)
  flashing blue, playing dim white, overdubbing white, stopped dim yellow. Right: playing or overdubbing yellow,
  stopped dim yellow, empty off.
- Tuner: left lit when flat (blue), right lit when sharp (yellow), both white when in tune (within 2 cents).

The mode tag in the middle of the footswitch bar sits on a box of the lights' colour. Brightness, dim unlit lights,
and the colours are in **Settings > Footswitches > Footswitch Lights**. The looper's colours by state and the tuner's colours need
**Colours: By mode**; with **Yellow (as before)** every light is yellow. With **Lights** off, the lights stay dark
except in the tuner.

The module button lights show which blocks are on. They are off in the tuner.
