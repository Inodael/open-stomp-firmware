# Presets and scenes

A preset is a whole sound: its chain, every block's settings, and four scenes. There are 100 of them.

## Presets

There are 100 preset slots. At power-on the pedal loads the last preset you used (**Settings > Footswitches > Preset at Power-On**).

**Loading.** On Home, turn the knob: with its outline hidden (as Home starts), it steps through the presets and loads
the one you stop on (after about 0.3 s, or at once if you press). Or press to show the outline (on the preset name) and press again for the list. The **Presets** list opens on the current preset (a dot
marks it, with a **\*** after the name if it has unsaved changes). Turn to a preset and press: it loads and you are back on Home.
With **Settings > Knob and Buttons > Preset List Loads: As you turn**, each preset loads as you scroll to it. You can also step
through presets with the footswitches in Presets mode, and with MIDI.

![The Presets list](images/presets.png)

Unsaved changes are lost when you load another preset. The **\*** after the name warns you.

Loading a preset goes silent for a moment while it loads, then the new sound fades in. Delay repeats and reverb
tails from the last preset ring on after the gap when the new preset's chain has that Delay or Reverb, on or off
(**Settings > Sound > Tails Across Presets: Cut** drops them instead). See the trails in [Delay](blocks.md#delay)
and [Reverb](blocks.md#reverb) (under **More about**). Scenes switch without any gap.

**Saving and renaming.**

1. Press SAVE (or **Save / rename** on the Preset page; on the Tiny Stomp, the floppy disk on the Performance Home). The **Save to** list opens on the current slot.
2. Turn to a slot and press SAVE again (or press the knob). The Name page opens with the current name.
3. Edit the name (below), then press SAVE to store it. HOME goes back to the list.

The pedal says **Saved to NN: name**. To rename, save onto the same slot with a new name. Saving into a slot that
holds another preset replaces it.

![The save list](images/save-list.png) ![The Name page](images/name-page.png)

![The Preset page (the gear)](images/preset-page.png)

**Volume.** The Preset page's first row is the preset's own volume, -24 to +12 dB (the same as **Mixer > This
preset**): use it to even out presets. It is saved with the preset, the same in every scene; Home shows it after the
name when it is not 0 dB.

### A preset's own mappings

The MIDI CC and expression pedal mappings in Settings are global: every preset uses them. Under **Mappings** on the
Preset page, **Follow Global** [On] keeps it that way. Each pedal is listed under it either way, with its
**Position** (and state) and **Calibrate** (as on its page: a pedal's calibration is global, the same in every
preset), then **Add a Pedal**. Turn Follow Global off to give the preset mappings of its own, laid out as in
Settings > Expression Pedal:

- Each pedal, under its name: its **Position**, **Calibrate**, this preset's controls per state (**State 1: Delay
  mix**; press it to change it) and **Add Control** (**State 2: Add Control** with states): go to a control and press
  it, as in Settings; it's added to the preset. A footswitch set to Toggle Controls has its own (**Footswitch 1:
  Add Control**).
- **Pedals**: **Add a Pedal** (**No pedals configured** when there are none): the same as in Settings; the new pedal
  is added for every preset, and you're back here on it.
- **MIDI CCs**: the preset's MIDI CC mappings (**CC 20: Gain**) and **Add MIDI Mapping** (as on Settings > MIDI).

While the preset is loaded, its mappings take over from the global ones for the same pedal state or CC; the others still
follow the global ones. They are saved with the preset (SAVE). Turning Follow Global back on keeps them, unused.
Learning into **This preset** (Settings > MIDI > **Learn Into**) turns Follow Global off for you.
Presets that already had mappings of their own keep using them.

**Deleting.** On the Preset page (the gear on Home), press **Delete preset** (**Press again to delete it**), then
press it again within 3 seconds.
The preset in use is deleted and its slot becomes **Empty**; the sound stays as it is, with no preset loaded, until
you load or save one. Its own mappings (MIDI CCs, pedal controls) and its Per Preset footswitch mappings go with it.

The Name page has 23 letters. Turn the knob to change the letter, press it for the next letter, use the footswitches
to move the cursor, and SYS to delete a letter (on the Tiny Stomp, hold the knob for **Store the preset**, **Delete letter** and
**Back to the list**). Letters available: A-Z, a-z, 0-9, space and `- _ . ' & + / # ( ) !`.
An empty name saves as **Preset NN**.

**New preset from an empty slot.** In the **Presets** list, press an **Empty** slot. The pedal asks **New preset NN**:
pick **Free chain (empty)** or **Fixed chain (the eight blocks)**. It makes the preset from the defaults, saves it as
**Preset NN** and loads it. HOME instead goes back to the list. A new Fixed preset starts with Gate, OD/FX, Amp and Cab
on.

**What a preset holds:** its chain (Fixed or Free, the blocks, their order, a Split's rows, each block's Output row),
every block's settings, its four scenes, its volume, its own mappings (MIDI CCs
([This preset](midi-bluetooth-usb.md#your-own-cc-map)) and expression pedal controls), its Per Preset footswitch
mappings ([Per Preset](footswitches.md#per-preset)),
and which amp slot and IR slot it uses (not the model or IR itself: see
[Your own amp models and IRs](amp-models-and-irs.md)).

**Not part of presets:** the master volume, the Global EQ, all Settings, the expression pedal's position, the loop and
the drums.

**Messages.** **Saved to NN: name**; **Could not save to NN** (the flash failed); **Preset NN deleted**;
**No preset loaded** (Delete preset with none loaded). With no preset loaded the status bar says **No preset**. If the
pedal can't read its flash at all, the footswitches say **Presets unavailable (flash)** and **Settings > Info and Reset > Info > Flash**
says **Not available**.

## Scenes

Each preset has four scenes: four versions of its sound that switch instantly. Nothing is loaded when you change
scene, so there is no gap, delay and reverb tails ring on, and the amp model and IR stay as they are.

What a scene can change: blocks on and off, every knob, and effect types. What it cannot change (the same in all four):
the amp model, the IR, and the chain (its blocks and their order).

**Switching scenes:**

- On Home, turn to the scene boxes, press, turn to pick (it switches as you turn), press or HOME when done.
- Footswitches in Scenes mode (previous / next, wrapping), or a Stomp footswitch set to **Scene 1** ... **Scene 4**.
- Button actions **Previous Scene** / **Next Scene** (**Settings > Knob and Buttons > Button Shortcuts**), or MIDI CC 69.

![Scene 3 on Home](images/home-scene-3.png)

**Making a scene:**

1. Switch to scene 2. It starts as a copy of scene 1.
2. Change what you want: blocks on or off, gain, delay mix, types.
3. Press SAVE and save the preset. The message ends with **scene 2**.

SAVE always stores all four scenes. An edit in scene 1 to something no other scene changes applies to all four, so a
preset without scenes stays one sound. Edits in scenes 2 to 4, or to a value some scene changes, belong to that
scene. Unsaved scene edits stay with their scene until you load another preset.

If the scenes differ from scene 1 in too many values, SAVE refuses with **Not saved: the scenes change too many
values** and the saved preset is left as it was.
