# Effect modules

From build 77, every OD/FX, Mod, Delay and Reverb type is a **module**: a small, self-contained effect file. The
firmware comes with its own (the built-in effects), and you can install more, written by anyone with the
[effect SDK](https://github.com/JackMechem/open-stomp-firmware/tree/main/firmware/sdk). Installed effects appear in
their block's **Type** list after the built-in types and work like them: presets, scenes and copies in a Free chain.

Everything here is open source. The SDK is GPL-3.0, like the firmware, so an effect built with it is open source too.

## Installing

Open Stomp Manager's **Modules** page lists every effect on the pedal. **Install** takes an `.osfx` file. Installing
an effect with the same id as one already on the pedal replaces it.

From a terminal: `tools/oslink.py fx install EFFECT.osfx` (and `fx` to list them, `fx delete`, `fx restore`).

The pedal checks a file before it stores it and refuses one that is damaged, made for another firmware version, or
needs more memory than its block has. It doesn't ask who made an effect: anyone can install anything. A module runs
in a sandbox, so a faulty one can't crash the pedal. If one misbehaves (it crashes, takes too long or makes no
sense), the pedal switches it off, its block plays dry, and the screen says which effect stopped.

| Limit | |
|---|---|
| Installed effects | 63 |
| A module file | up to 32 KB |
| Memory, per block | OD/FX and Mod 32 KB, Delay 1 MB, Reverb 224 KB |
| Knobs | up to 8 |

## Deleting, and the built-in effects

The effects that come with the firmware (the built-in ones) are modules like the others. **Delete** removes any
effect from the pedal: from every Type list, and presets that use it play that block dry. A deleted built-in effect
stays on the Manager's Modules page as **Not installed**, and its **Install** puts it back with no file needed (it is
part of the firmware: deleting it frees no room, and a firmware update doesn't bring it back by itself).
**Reinstall Built-in Effects** puts back every one.

To replace a built-in effect, install one with its id (`os.chorus`, `os.hall`, ...): it takes the built-in one's
place, and presets that use it play the new one. It keeps the built-in effect's page and gets its knobs, so it must
take them in the same order and units (the SDK's own versions of the built-in effects do). Deleting it brings the
built-in one back.

## Presets with an effect that isn't there

A preset remembers an installed effect by a number made from its id. If a preset's effect isn't on the pedal (you
deleted it, or the preset came from someone else's pedal), its block plays dry, its Type row shows **Missing** (a deleted
built-in effect: its name and *(deleted)*), and the screen says *effect not installed*. Install the effect, or pick another type.

## Knobs

A built-in effect keeps its own page. An installed effect's page is its knobs, in its own units (%, dB, Hz, ms,
cents, semitones or a list), as its author made them. Picking an installed effect sets its knobs to their defaults.
