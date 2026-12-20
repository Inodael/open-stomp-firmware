# FAQ and Troubleshooting

Short answers to the questions people ask most, with links to the pages that tell the whole story.

## Sound

### There is no sound

Check, in this order:

- The master knob.
- **Settings > Sound > Pedal Sound to Outputs** is On. Off mutes the pedal's own sound (the drums, USB and Bluetooth
  audio still play).
- The tuner isn't open. In the tuner the outputs play your dry signal, or nothing when the top right says
  **MUTED**: press the knob to unmute, or leave the tuner with a footswitch.
- On a full Dual Stomp, **VOL** in the status bar means the expression pedal is a volume pedal: silent at the heel.
  Rock it forward. If it never gets loud, calibrate it (**Settings > Expression Pedal > Built-in Pedal > Calibrate**,
  see [The full Dual Stomp's pedal](controls.md#the-full-dual-stomp-s-pedal)).
- A block that turns the sound down: a Gate with a high **Threshold**, or a low **Output** or **Level** on the Amp,
  Cab, EQ, Wah or an OD/FX.
- A MIDI CC mapped to **volume** that was sent a low value: it turns the sound down on top of the master knob, until
  it is sent again or the pedal is powered off and on.
- One cable from a Dual Stomp Lite or Dual Stomp with **Settings > Sound > Output: Stereo**: the other side is missing
  (a Split row or a stereo effect panned there). Set **Output** to **Mono**
  ([Stereo output](blocks.md#stereo-output)). On the Tiny Stomp into one amp, set **Output** to **Mono** too.
- **Settings > Info and Reset > Info > Input peak** shows whether anything comes in at all (**silent**: nothing).

### A preset sounds different from before

- **Unsaved changes.** A **\*** after the name means the preset has changes you haven't saved. Load the preset again
  to hear it as saved (the changes are dropped), or SAVE to keep them.
- **Another scene.** The filled scene box on Home is the one playing ([Scenes](presets-and-scenes.md#scenes)).
- **Its amp or IR slot was replaced.** A preset remembers the slot, not the file: whatever is in the slot now plays
  ([Your own amp models and IRs](amp-models-and-irs.md)).
- **The Amp's Engine.** **Fitted Filter** sounds close to the model but not the same. If the slot got another model,
  its old fitted filter no longer applies and the Amp plays Native.
- **The Cab's Length.** Shorter than Full changes the sound a little ([Cab](blocks.md#cab-irs)).
- **An effect that isn't installed.** Its Type shows **Missing** and the block plays dry
  ([Effect modules](effect-modules.md)).
- **A block switched off or lightened by overload protection.** The pedal said **DSP overload: switched off** and
  the block's name, or **Amp to Fitted Filter** or **Cab length 21 ms** (**Amp 2** and **Cab 2** for the second ones). Switch it on or set it back; see
  [DSP load and overloads](dsp-load.md).
- **The delay time.** A Delay on **Sync: Tempo** plays the current tempo, not the Time it was saved with
  ([Tap tempo](blocks.md#tap-tempo)).
- **Things outside the preset**: the Global EQ, **Settings > Sound > Input Trim** and **Output**, the master knob, the
  expression pedal's position. They stay the same whatever preset you load.

### The sound drops out for a moment

That is a DSP overload: the preset needs more of the processor than there is. See
[DSP load and overloads](dsp-load.md). The quickest fixes: the Amp's **Engine: Fitted Filter**, a shorter Cab
**Length**, or one block fewer.

### The input sounds distorted

**Settings > Info and Reset > Info > Input peak** is highlighted when the input comes within 1 dB of the top. Turn down what goes into
the pedal (your guitar's volume, a pedal before it). **Settings > Sound > Input Trim** sets the level going into the
chain, -12 to +12 dB.

### Some amp models are much quieter than others

The pedal levels each model by the loudness stored in its file, which is measured on NAM's test signal and can be a
few dB off with a real instrument. On the Amp page, turn **Normalize** by ear, or press **Learn Normalize** and play
normally for 8 seconds: the pedal sets that model's Normalize from your playing (see [Amp](blocks.md#amp-nam-models)).
It applies to the model in every preset. A double press on it goes back to the file's level.

### Delay or reverb tails stop when I change preset

By default they ring on only if the new preset's chain has that Delay or Reverb, on or off. A preset without a Delay
or Reverb in its chain cuts them. **Settings > Sound > Tails Across Presets** chooses. Scene changes never cut them.

## Connecting

### The pedal doesn't show up on the computer

- Use a USB cable that carries data: some only charge.
- While a computer is connected, the status bar shows a USB symbol, and **Settings > Info and Reset > Info > Computer** says
  **Connected**. The computer lists the pedal as **Open Stomp custom firmware**
  ([MIDI, Bluetooth and USB audio](midi-bluetooth-usb.md)).
- On Linux, the Manager needs USB access: see [USB access on Linux](install.md#usb-access-on-linux).
- On Windows, right after installing: see [If something goes wrong](install.md#if-something-goes-wrong).
- A pedal powered on with both footswitches held is in update mode: it is then a different device, for installing
  only. Power it off and on without holding them. Entering it needs the USB cable plugged in at power-on: see
  [Entering update mode](install.md#entering-update-mode).
- Open Stomp Manager can also connect over Bluetooth (installing firmware and effects needs USB).

### MIDI doesn't do anything

- **Settings > MIDI > Receive On**: the controller has to send on that channel (or set **All channels**). A mapping
  with its own **Channel** listens on that one.
- **Settings > MIDI > MIDI Monitor** shows what arrives, on which port and channel.
- **Settings > MIDI > USB MIDI** and **Bluetooth MIDI** must be on for the port you use.
- A CC you mapped no longer does its fixed job: **Settings > MIDI > Incoming** shows it as **overridden**
  ([MIDI](midi-bluetooth-usb.md#midi)).
- Program change 0 to 99 loads preset 1 to 100 (1 to 100 with **Settings > MIDI > PC Offset: PC 1 = Preset 1**); an
  empty slot does nothing.
- MIDI clock only sets the tempo with **Settings > MIDI > Clock Sets the Tempo** on.
- Bluetooth MIDI needs **Settings > USB and Bluetooth > Bluetooth** on.

## Versions and updates

### Which firmware version do I have?

**Settings > Info and Reset > Info > Firmware**, for example `1.2.0 build 159`. The start-up screen shows it too. A beta shows its
version without "beta", with its build number ([Betas](install.md#betas)).

### How do I update?

With Open Stomp Manager, the same way as the first install: [Updating](install.md#updating). An update keeps your
presets, settings, NAM models and IRs.

### Which Open Stomp Manager do I need?

Installing Open Stomp needs Open Stomp Manager 0.11 or newer. If a release needs a newer Manager, the Manager says so
before it installs anything. Effect modules and fitted filters need Manager 0.12 or newer. Each release also names
the Manager it was made for: an older one still installs it, but may not show all of its features. 1.2 is made for Manager 0.13.

### How do I go back to stock, or from a beta?

Back to SORAN's firmware: [Going back to stock](install.md#going-back-to-stock). From a beta to the stable release:
install the stable release the same way ([Betas](install.md#betas)).

## Presets and settings

### Where are my settings saved?

On the pedal, apart from the presets. Settings save themselves about a second after a change; presets only when you
SAVE them. Both survive power-off and firmware updates. The loop is never saved. Open Stomp Manager can back
everything up. See [Settings](settings.md) and [Presets and scenes](presets-and-scenes.md).

### My changes were gone after I loaded another preset

Loading a preset drops the unsaved changes of the one before: the **\*** after the name is the warning. Press SAVE
first ([Saving and renaming](presets-and-scenes.md#presets)). Scene changes don't lose anything: unsaved edits stay
with their scene until you load another preset.

### SAVE says "Not saved: the scenes change too many values"

Scenes 2 to 4 are stored as the values that differ from scene 1, and there is a limit. Bring some values in scenes
2 to 4 back to what scene 1 has, then SAVE again. The saved preset is left as it was.

### How do I reset the pedal?

- **Settings > Info and Reset > Reset All Settings** puts every setting back to its default ([Reset All Settings](settings.md#reset-all-settings)).
  Presets, models, IRs and installed effects stay.
- A preset: **Delete preset** on the Preset page (the gear on Home).
- The built-in effects you deleted: Open Stomp Manager's **Reinstall Built-in Effects**
  ([Effect modules](effect-modules.md)).
- Everything as it came from SORAN: [Going back to stock](install.md#going-back-to-stock).

### Settings changes aren't kept after Open Stomp Manager put back a data backup

After the Manager writes a backup back to the pedal, the pedal stops saving its settings, so it doesn't overwrite
what was just restored. Power it off and on.

## The pedal itself

### Where is Settings on the Tiny Stomp?

The Tiny Stomp has no buttons besides the footswitches: Settings, the Global EQ, the tuner, the looper, the drums and
the Mixer are in the menu (the three bars at the top left of Home). On the Performance Home the wrench opens Settings
and the floppy disk saves. See [Tiny Stomp: knob only](controls.md#tiny-stomp-knob-only).

### The expression pedal doesn't work

- A pedal does something only once it's on the list in **Settings > Expression Pedal** (the full Dual Stomp's
  built-in pedal always is). On the Tiny Stomp, plug it into the exp / ctrl jack, press **Add a Pedal** and move it;
  a MIDI pedal the same way. See [Expression pedals](controls.md#expression-pedals).
- Its page's **Position** shows what it reads. Calibrate the built-in pedal once (**Calibrate** on its page); the Tiny
  Stomp's jack learns its ends as you rock it.
- **Built-in Pedal** on its page should be **Auto** or **On**; **Exp / Ctrl Jack** **Auto**, **Expression** or **Footswitch**.
- A pedal moves only the controls of the state it's in: **Position** shows the state.

### How do I make the expression pedal control something other than volume or wah?

**Settings > Expression Pedal**, press the pedal, then **Add Control** under the state, go to the control (its block's
page, its row) and press the knob. Press the control's row to set its range or remove it ([Expression
pedals](controls.md#expression-pedals)). In Open Stomp Manager: **Pedal Settings > Expression pedal**.

### The footswitch lights are only yellow, or dark

**Settings > Footswitches > Footswitch Lights**: **Colours: Yellow (as before)** makes them yellow; **Lights: Off** keeps them dark
(except in the tuner); **Brightness** dims them. The Tiny Stomp has no footswitch lights
([Footswitch lights](footswitches.md#footswitch-lights)).

### A module button says "not in the chain"

The preset has a Free chain without that block. Add it with **+** in the chain view (press the chain strip on Home)
([Building a Free chain](home.md#building-a-free-chain)).

### The pedal doesn't charge from my computer

Check **Settings > Power > Charge from Computer**: when it's Off, **Settings > Info and Reset > Info > Charging** says
**Paused (computer)**. Switch it on, or use a USB charger. (It's On by default since 1.2.0; a pedal that had its
settings saved before keeps Off.) The battery level on the screen moves slowly and reads
high while charging ([Power](settings.md#power)).

### The pedal shows a CRASH or HANG screen

The firmware stopped (CRASH) or stopped responding (HANG). The screen says **Please photograph this screen.**: do,
then power the pedal off and on. The record is saved, so the next start shows it again with **(saved from the last
run)**: press the edit knob to go on (that clears it). Please
[open an issue](https://github.com/JackMechem/open-stomp-firmware/issues) with the photo and what you were doing.

If it happens at every start, install a known-good release from update mode
([If something goes wrong](install.md#if-something-goes-wrong)).

### The screen says "Audio clock did not lock"

The audio hardware didn't start, and the pedal stops there. Power it off and on. If it keeps happening, please
[open an issue](https://github.com/JackMechem/open-stomp-firmware/issues).

### Can I try Open Stomp before installing it?

Yes: the [Try it](https://open-stomp.dev/demo) page runs the pedal's screen and controls in a web browser, built from
the firmware itself.

### Is my pedal supported?

The SORAN Dual Stomp Lite, Dual Stomp and Tiny Stomp ([Supported pedals](README.md#supported-pedals)). Users also
run it on rebrands of the same hardware, such as the LEKATO ME-100 and the Strich Pipe Tones: see
[Compatibility](https://open-stomp.dev/compatibility).
