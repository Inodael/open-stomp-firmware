# Effect modules

From firmware 1.1.0, every OD/FX, Mod, Delay and Reverb type is a **module**: a small, self-contained effect file.
The firmware comes with its own (the built-in effects), and you can install more, written by anyone with the
[effect SDK](https://open-stomp.dev/firmware/sdk) and shared as `.osfx` files. Installed effects appear in their
block's **Type** list after the built-in types and work like them: presets, scenes and copies in a Free chain.

Everything here is open source. The SDK is GPL-3.0, like the firmware, so an effect built with it is open source too.

## Installing

You install and delete effects with [Open Stomp Manager](https://open-stomp.dev/manager/open-stomp#effect-modules)
0.12 or newer. Its **Modules** page lists every effect on the pedal by block: built in or installed, its author,
version and id, mono or stereo, its size and about how much of the processor it takes. It shows only when the pedal's
firmware has modules.

1. Connect the pedal with the USB cable (installing doesn't work over Bluetooth).
2. Press **Install Module…** and pick the `.osfx` file.
3. The Manager shows what the file is (name, block, id, author, version, knobs) and what installing it does. Press
   **Install**.

The new effect is then in its block's **Type** list on the pedal and in the Manager. Installing an effect with the
same id as one already on the pedal replaces it, and presets that use it keep their settings. The Manager warns
first when the pedal has a newer version than the file.

From a terminal: `tools/oslink.py fx install EFFECT.osfx` (and `fx` to list them, `fx delete`, `fx restore`).

### From the effects library

The [Open Stomp effects library](https://open-stomp.dev/firmware/effects-library) collects effects that don't come
with the firmware, written by anyone and checked before they're published. Open Stomp Manager 0.12.1 or newer lists
them on its **Modules** page under **Available**, every one the pedal doesn't have yet, each with **Install**:
one click downloads it, checks it and installs it as above. When the library has a newer version of an effect you
have, it shows **Update**.

The Manager's update channel (**Settings > About > Updates**) chooses what you see: **Stable** lists the library's
newest release, **Beta** also lists effects added since. The Manager carries a copy of the library from when it was
built, so this works without a network too. To add your own effect to the library, see
[Contribute](https://open-stomp.dev/contribute/effects).

The pedal checks a file before it stores it and refuses one that is damaged, made for another firmware version, or
needs more memory than its block has. It doesn't ask who made an effect: anyone can install anything. A module runs
in a sandbox, so a faulty one can't crash the pedal. If one misbehaves (it crashes, takes too long or makes no
sense), the pedal switches it off, its block plays dry, and the screen says which effect stopped and why: **NAME
stopped** with **it crashed**, **took too long**, **bad output** or **refused to start**, or **NAME can't load** with
**no room** or **damaged**.

| Limit | |
|---|---|
| Installed effects | 63 |
| A module file | up to 32 KB |
| Memory, per block | OD/FX and Mod 32 KB, Delay about 1 MB, Reverb 224 KB |
| Knobs | up to 8 |

## Deleting, and the built-in effects

The effects that come with the firmware (the built-in ones) are modules like the others. **Delete** removes any
effect from the pedal: from every Type list, and presets that use it play that block dry. A deleted built-in effect
stays on the Manager's Modules page as **Not installed**, and its **Install** puts it back with no file needed (it is
part of the firmware: deleting it frees no room, and a firmware update doesn't bring it back by itself).
**Reinstall Built-in Effects** puts back every one.

To replace a built-in effect, install one with its id (`os.chorus`, `os.hall`, ...): it takes the built-in one's
place, and presets that use it play the new one. The Modules page then shows the built-in one as **Replaced**. It keeps the built-in effect's page and gets its knobs, so it must
take them in the same order and units (the SDK's own versions of the built-in effects do). Deleting it brings the
built-in one back.

## Presets with an effect that isn't there

A preset remembers an installed effect by a number made from its id. If a preset's effect isn't on the pedal (you
deleted it, or the preset came from someone else's pedal), its block plays dry and its Type row shows **Missing** (a
deleted built-in effect: its name and *(deleted)*). The screen says *effect not installed*. The preset keeps the
effect: install it, and the block plays it again, or pick another type. The Manager shows **Missing** too, with the
effect's number.

## Knobs

A built-in effect keeps its own page. An installed effect's page is its knobs, in its own units (%, dB, Hz, ms,
cents, semitones or a list), as its author made them. Picking an installed effect sets its knobs to their defaults.

## Stereo

An effect can be mono or stereo (the Modules page says which). A stereo one plays left and right apart while
**Settings > Sound > Output** is **Stereo**. With a Stereo output, every Mod, Delay and Reverb block, and an OD/FX
block playing any installed effect, has the **Output** row (Stereo or Mono).
See [Stereo output](blocks.md#stereo-output).
