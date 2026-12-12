# MIDI, Bluetooth and USB audio

Connected to a computer over USB, the pedal is a MIDI device and a 2-in, 2-out audio interface. Over Bluetooth it is
a MIDI device and plays audio from a phone.

Over USB the computer lists it as **Open Stomp custom firmware**, with three parts: the audio interface, the MIDI port
**Open Stomp MIDI**, and a serial port (**Open Stomp status**) that Open Stomp Manager talks to. All three are
standard USB classes: there is no driver to install. (On Linux the Manager needs USB access to the serial port: see
[USB access on Linux](install.md#usb-access-on-linux).)

## MIDI

The pedal is a MIDI device over USB (the port is **Open Stomp MIDI**; no driver needed) and over Bluetooth. Both
work the same way.

**Settings > MIDI:**

- **Receive on**: **All channels** (default) or **Channel 1** to **Channel 16**.
- **Clock sets the tempo** (off by default): MIDI clock sets the tap tempo; each Delay on Sync: Tempo follows it
  by its Tap note. The pedal averages the last four beats; Start, Stop or a gap of a
  quarter of a second start the count over. The clock is ignored while this is off.
- **Delays at a load**: **Take the tempo** (default): a Delay on Sync: Tempo takes the tempo as soon as its preset or
  scene loads. **Keep saved time**: it plays the saved time until the next tap or clock change, as before.
- **Send the pedal's changes** (on by default): the pedal sends what you change on it (see below), on the receive
  channel (channel 1 when receiving on all).

**What the pedal understands:**

| Message | Does |
|---|---|
| Program change 0 to 99 | Loads preset 1 to 100 (an empty slot: nothing). |
| CC 60 / 61 (value 64 or more) | Looper left (rec / play / dub) / right (stop / play). |
| CC 62 / 63 (value 64 or more) | Looper undo / redo (62), clear (63). |
| CC 64 (value 64 or more) | Tap tempo. |
| CC 68 | Tuner: 64 or more on, below 64 off. |
| CC 69, value 0 to 3 | Scene 1 to 4. Sent right after a program change, it waits for the preset. |
| CC 71 / 72 (value 64 or more) | Previous / next saved preset. |
| CC 80 to 87 | Gate, OD/FX, Amp, Cab, EQ, Mod, Delay, Reverb: 64 or more on, below 64 off. |
| Clock, Start, Stop | Tempo, with **Clock sets the tempo** on. |

**What the pedal sends** (with **Send the pedal's changes** on): a program change when a preset loads, CC 80 to 87
when a block goes on (127) or off (0), CC 68 for the tuner, CC 69 for a scene, and the CC of any mapped control
(below). It does not echo back what MIDI itself changed.

### Your own CC map

In **Settings > MIDI CCs**, any CC can drive any control: a block's knob or on/off, the global EQ, the drums (on/off, pattern, tempo, level), the
loop level, Looper mode, or **volume** (a level after the chain, times the master knob). Not available: the chain
order, the amp model and the IR. One CC can drive several controls. A CC you assign no longer does its fixed job from
the table above; CCs you don't assign keep theirs.

There are two maps:

- **Global** (up to 32 entries): saved with the pedal's settings.
- **This preset** (up to 8): saved in the preset when you SAVE it. While that preset is loaded, its entries for a CC
  replace the global ones for that CC.

**MIDI learn:**

1. **Settings > MIDI CCs**: set **Learn into** to **Global** or **This preset**.
2. Press **MIDI learn**. It says **Select a control, move a knob**.
3. Go to the control: a row on a block page or its On / Off card, a row on the Looper or Drums page, or a Settings
   row. Select it (no need to start editing).
4. Move a knob or press a switch on your MIDI controller. The pedal shows **CC N > control**, and learning ends.

Learning stops by itself after a minute with no CC (**MIDI learn off (no CC came)**); pressing **MIDI learn** again
stops it too. **Learn into: This preset** needs a loaded preset; with none, the entry goes into the global map. If
nothing is selected when the CC comes, the pedal says **MIDI learn: select a control first**; a row that can't be
mapped says **...: not for MIDI**. A full map says **The CC map is full** (or **The preset's CC map is full**).

On the Looper and Drums pages, the card is Looper mode and the drums' start / stop. In Settings, only the Global EQ's
rows, the Drums rows (Pattern, Tempo, Level, Tempo follows tap) and the Looper's **Loop level** can be learned.

A learned entry uses the control's full range; a range can be set from Open Stomp Manager. Switches turn on from
value 64. Lists step through their entries. Frequencies, rates and times follow a log scale.

Below **Learn into**, **Settings > MIDI CCs** lists every entry, by its CC and control (for example **20 Delay mix**;
**ExpA** and **ExpB** are the expression pedal's slots). Set an entry to **Global** or **This preset** to move it, or
**Remove** to delete it. A preset's entries are saved when you SAVE the preset; until then the preset shows as edited.
A preset entry with no control (set from the Manager) silences the global entries for that CC while the preset is
loaded.

## Bluetooth

The pedal has Bluetooth for MIDI and for audio from a phone. It appears as **Open Stomp**.

**Settings > Bluetooth:**

- **Bluetooth** (on by default): off powers the Bluetooth module down.
- **Bluetooth audio** (on by default): plays audio streamed to the pedal (for example from a phone) through the
  outputs, mixed with your sound.

Bluetooth MIDI works like USB MIDI, in and out. The status bar shows a Bluetooth logo while a Bluetooth MIDI device is
connected. Open Stomp Manager can also edit the pedal over Bluetooth.

Bluetooth audio follows **USB > Playback level** and **Playback follows knob**. The pedal only receives Bluetooth
audio; it cannot send its sound to a phone. Bluetooth audio is not in USB recording or the looper. With **Bluetooth**
off, Bluetooth MIDI, Bluetooth audio and the Manager over Bluetooth are all off.

## USB audio interface

Connected to a computer, the pedal is a USB audio interface: 2 inputs and 2 outputs, 24-bit, 48 kHz only. What the
computer plays comes out of the pedal's outputs, mixed with your sound, after the chain (it doesn't go through the
effects).

**Settings > USB:**

| Row | Options |
|---|---|
| **Record** | **Processed** (default: your sound; left and right with **Settings > Audio > Output: Stereo**, else the same on both channels), **Dry (DI)** (your dry input), **Both (L/R)** (processed left, its two sides added together, dry right, for re-amping later) |
| **Record level** | -12 to +12 dB |
| **Playback level** | 0 to 100 %: the computer's audio in the pedal's outputs |
| **Playback follows knob** | On: the master knob also sets the playback volume |
| **Screen sharing** | Off (default). On: the Open Stomp Manager's **Screen** page shows the pedal's screen live, with its controls and screenshots (build 65 on) |

The recording is taken before the master volume and the global EQ, so the master knob only sets what you hear. The
drums are not in the recording; neither is the looper when its **Position** is **After the effects**.

To monitor only through the computer, turn off **Settings > Audio > Pedal sound to outputs**.
