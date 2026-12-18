# Open Stomp firmware

Open Stomp is free, open-source firmware for the **SORAN Dual Stomp Lite, Dual Stomp and Tiny Stomp**, written from
scratch: a Neural Amp Modeler (NAM) amp, IR cab, effects, a looper, a tuner, a drum machine, MIDI over USB and
Bluetooth, a USB audio interface, and a new screen.

![Home on Open Stomp: the preset, its chain of blocks and the footswitch bar](images/home.png)

It is an unofficial project, not made or supported by SORAN. Installing it replaces the software that came with your
pedal: read [Install](install.md) first, risks included.

## What it does

| Area | Features |
|---|---|
| Sound | NAM amp (or a lighter fitted filter of it), IR cab with low and high cut, 10 OD/FX types, gate, parametric / 6-band / 10-band EQ, 9 modulation types, 5 delays, 5 reverbs, wah, global EQ |
| Chain | The 8 classic blocks in a fixed chain, or a **free chain** per preset: up to 12 blocks in any order, with copies, and a Split into two parallel rows |
| Effects | Install effects anyone can write ([effect modules](effect-modules.md)), or delete the built-in ones you don't use |
| Presets | 100 presets with 4 scenes each, switched without a gap: delay and reverb tails ring on |
| Live | Footswitch modes (Presets, Scenes, Stomp), tap tempo, a tuner on both footswitches, coloured footswitch lights |
| Extras | A looper (about 135 s, overdub, undo), a drum machine (15 patterns) |
| Control | MIDI over USB and Bluetooth, assignable CCs with MIDI learn, MIDI clock, expression pedals (the Dual Stomp's own, the Tiny Stomp's Exp / Ctrl jack, MIDI pedals and footswitches) |
| Audio | Stereo or mono output, a USB audio interface (record the processed or dry sound), Bluetooth audio from a phone, a Mixer page with level meters |
| Setup | Any action on any button, eight screen themes, and a switch back to the old way for every changed behaviour |

Up to 100 NAM models and 100 IRs live on the pedal. You load them with
[Open Stomp Manager](https://open-stomp.dev/manager/), the desktop app for Linux, macOS and Windows, which also
installs the firmware, edits every preset and setting, and backs up the pedal.

![The Amp page](images/amp-page.png) ![The Parametric EQ](images/eq-parametric.png)

## Supported pedals

| Pedal | Status |
|---|---|
| SORAN Dual Stomp Lite | Works. Developed on it. |
| SORAN Dual Stomp | Works. The expression pedal is a volume or wah pedal, or mapped to any control. |
| SORAN Tiny Stomp | Works. It has no buttons besides the footswitches, so they are on the screen: see [Tiny Stomp: knob only](controls.md#tiny-stomp-knob-only). Its Exp / Ctrl jack takes an expression pedal or a footswitch. |

The maintainer tests each release on one unit of each; users run it on theirs, and on rebrands of the same hardware
(LEKATO ME-100, Strich Pipe Tones: see [Compatibility](https://open-stomp.dev/compatibility)). One update file fits all three. Have a different unit or hardware revision? Please
[open an issue](https://github.com/JackMechem/open-stomp-firmware/issues).

## The user guide

1. [Install](install.md): with Open Stomp Manager, and the way back to stock
2. [The controls](controls.md): knobs, footswitches, buttons, expression pedals, the Tiny Stomp
3. [The Home screen](home.md): the chain, block pages, Fixed and Free chains
4. [Presets and scenes](presets-and-scenes.md)
5. [Footswitch modes and lights](footswitches.md)
6. [The blocks](blocks.md): every effect and its controls, and stereo output
7. [Tuner, Looper and Drums](tuner-looper-drums.md)
8. [MIDI, Bluetooth and USB audio](midi-bluetooth-usb.md)
9. [Settings](settings.md): every setting, and the switches back to the old way
10. [DSP load and overloads](dsp-load.md)
11. [Your own amp models and IRs](amp-models-and-irs.md)
12. [Effect modules](effect-modules.md): installing effects anyone can write, deleting and putting back the built-in ones
13. [FAQ and Troubleshooting](faq.md): no sound, a pedal the computer doesn't find, versions, resets, error screens
14. [Writing effects](https://open-stomp.dev/firmware/sdk): the effect SDK, for programmers

The pictures of the screen are drawn by the firmware's own screen code (`tools/guide_screens.py`), so they match the
current release. The presets, models and IRs in them are examples.
