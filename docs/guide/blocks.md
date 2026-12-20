# The blocks

Every block's page has the same layout: a card with the block's name, type and an **On** / **Off** pill, then its
controls. Press the card to switch the block on or off. The controls you turn are a line of dials under the card; the
line under them shows the full name and value of the one the knob is on. Two quick presses on a dial or slider set it
back to its default (**Settings > Knob and Buttons > Double Press Resets**). **Settings > Appearance > Dial Position:
Bottom** moves the dials to the bottom, and **Block Controls: Sliders** shows every control as a row. The EQs have too
many bands for one line of dials, so they keep their sliders. See [A block's page](home.md#a-block-s-page).

Knob values: **0 to 10** for gain, tone and similar; percent for mix and depth; dB, Hz or ms where shown.

## What every block shares

- **On and off.** Press the block's card on its page, press its module button again while on its page, send its MIDI
  CC (80 to 87, in the order Gate, OD/FX, Amp, Cab, EQ, Mod, Delay, Reverb: 64 or more is on), or use a Stomp
  footswitch or a button set to switch it. Switching fades over a few milliseconds, so there are no clicks. (With
  more than one of a kind in a Free chain, the module button opens the next one instead; the CC and the on/off
  button actions reach only the first of a kind, for example **Delay 1**. A Stomp footswitch can switch any of them:
  its jobs include **Delay 2 on/off**, **OD/FX 3 on/off** and so on, and **Wah on/off**.)
- **Knobs glide.** A change, from the knob, MIDI or a scene, slides to its new value over a few milliseconds instead
  of jumping, so turning a knob doesn't crackle.
- **Types keep their settings.** OD/FX, EQ, Mod, Delay and Reverb remember each type's controls separately: switching
  from Tape to Digital and back brings your Tape settings back. (An extra copy in a Free chain keeps only its current
  type's settings: see [Copies](home.md#building-a-free-chain).)
- **Scenes** can change a block's on/off, every knob and its type, but not the amp model, the IR, the chain, a block's **Path** and **Output** rows, or the
  Wah's position ([Scenes](presets-and-scenes.md#scenes)).
- **Path.** While the chain has a Split, each block's page ends with **Path**: **Main**, **Row A** or **Row B**
  ([Split](home.md#split-two-rows-side-by-side)).
- **MIDI.** Any control on a block page except the Amp's **Model** and the Cab's **IR** can be driven by a MIDI CC ([Your own CC map](midi-bluetooth-usb.md#your-own-cc-map)).
- **DSP load.** Blocks that are off cost next to nothing. See [DSP load](dsp-load.md) for what each one costs.

Open **More about ...** under a block for all of its controls, their defaults and how it works.

## Stereo output

The Dual Stomp Lite and the Dual Stomp have two output jacks, left and right. **Settings > Sound > Output** sets what
they carry:

- **Stereo** (the default): stereo effects send their left side to the left jack and their right side to the right
  jack.
- **Mono**: both jacks carry the same sound, the two sides added together. This is how the pedal played before 1.1.0.

The Tiny Stomp has one output jack, **out / phones** (it is also the headphones jack). Open Stomp sends it the same
left and right as on the other pedals. How the Tiny Stomp carries the two sides on that jack hasn't been tested yet:
into one amp, set **Output** to **Mono**, so the whole sound is on both sides.

The input is mono, so the chain starts in mono. The first stereo effect makes it stereo from there on. These play in
stereo:

| Block | Stereo types |
|---|---|
| Mod | **Chorus**, **Tremolo**, **Rotary** |
| Delay | Every type |
| Reverb | Every type |
| OD/FX | None of the built-in types; an [installed effect](effect-modules.md#stereo) can be |

A mono block after a stereo one (the Amp, the Cab, the Wah, every OD/FX type and the other Mod types) plays the two
sides added together, and sends that to both sides: the chain is mono again from there. The Gate, the EQs, the
output level and the Global EQ work on both sides as they are. So stereo effects belong near the end of the chain,
after the Amp and Cab, as in a Fixed chain. A [Split](home.md#split-two-rows-side-by-side) can also make the chain
stereo: one row on each side.

With a Stereo output, each Mod, Delay and Reverb block has an **Output** row (Stereo or Mono) at the end of its page:
Mono plays that one block in mono ([Stereo or Mono, per block](home.md#split-two-rows-side-by-side)).

**Using one jack** (Dual Stomp Lite and Dual Stomp). Only the tip of each output jack carries sound: a stereo (TRS)
cable in one jack doesn't give you both sides. With one cable to one amp, set **Output** to **Mono**: then either jack carries the whole sound. On
Stereo, one jack carries only its own side, so a stereo chorus or reverb loses its other half, and a Split row panned
to the other side isn't heard.

The looper records the two sides added together and plays its loop on both. Over USB, **Record: Processed** records
both sides ([USB audio interface](midi-bluetooth-usb.md#usb-audio-interface)).

## Gate

| Control | Range |
|---|---|
| **Threshold** | -80 to -20 dB (default -60 dB). Signal below it is muted. |

<details class="more">
<summary>More about the Gate</summary>

| Control | Range | Default | What it does |
|---|---|---|---|
| **Threshold** | -80 to -20 dB, in 1 dB steps | -60 dB | The level the gate opens at. |

**How it works.** The gate follows the level of your signal (its peaks, letting go over 50 ms). When the level goes
above the threshold, the gate opens in about 1 ms. It closes only when the level falls **6 dB below** the
threshold, and then fades down over about 80 ms. The 6 dB gap stops it chattering open and shut on a note that hovers
around the threshold, and the slow fade lets notes die away naturally instead of being chopped off.

**Setting it.** Start at -60 dB and raise it until the hiss or hum between notes is gone with your volume and gain where
you play them. Too high and quiet notes, or the end of a long note, get cut.

**In the chain.** One Gate per chain. A Fixed chain starts with it right after the Wah, before the drives, which is
usually where you want it: it cleans up the noise before the gain makes it louder. In a Free chain you can put it anywhere,
for example after a fuzz.

**Defaults.** On, in a new Fixed preset. MIDI CC 80 switches it.

</details>

## OD/FX

Pick the **Type** first; the controls below change with it.

![The OD/FX page with Face Fuzz](images/odfx-page.png)

| Type | Kind | Controls |
|---|---|---|
| **Drive** | The original Open Stomp drive | **Gain**, **Tone**, **Blend** (dry / driven mix) |
| **Red Comp** | Compressor, strong | **Output**, **Sensitivity** |
| **RS Comp** | Compressor, softer | **Sustain**, **Level** |
| **Yellow Dist** | Distortion | **Output**, **Distortion** |
| **Boost RC** | Boost with bass and treble | **Gain**, **Volume**, **Bass**, **Treble** |
| **Boost AC** | Boost with bass and treble | **Gain**, **Volume**, **Bass**, **Treble** |
| **Red Drive** | Overdrive | **Drive**, **Tone**, **Level** |
| **Cruncher** | Distortion | **Volume**, **Tone**, **Gain** |
| **Face Fuzz** | Fuzz | **Gain**, **Tone**, **Output** |
| **ST Drive** | Drive that keeps the low end clean (good on bass) | **Volume**, **Gain**, **Filter** |

For the drive, distortion and fuzz types, the level control at noon is about as loud as the block switched off,
whatever the gain; the level control gives -15 to +15 dB around that.

<details class="more">
<summary>More about OD/FX</summary>

The OD/FX block is a drive, a boost or a compressor, depending on its **Type**. All knobs show 0 to 10 (5.0 is noon)
except **Blend**, which is a percentage. Every type except Drive starts with all its knobs at 5.0.

**Drive** (the original Open Stomp drive)

| Control | Range | Default | What it does |
|---|---|---|---|
| **Gain** | 0 to 10 | 3.0 | 0 to 40 dB of gain into a smooth, slightly asymmetric clipper. The output is turned down as the gain goes up, so it stays at a similar volume. |
| **Tone** | 0 to 10 | 7.0 | A low-pass filter after the clipping, from 800 Hz (0, dark) to 16 kHz (10, open). |
| **Blend** | 0 to 100 % | 100 % | Driven signal against your clean signal: below 100 % keeps some of the clean attack and low end under the drive. |

**Compressors**

| Type | Controls | How it works |
|---|---|---|
| **Red Comp** | **Output** (-18 to +12 dB), **Sensitivity** | A firm compressor: ratio 8:1, fast (3 ms attack, 250 ms release). Sensitivity sets how low the threshold goes (-8 to -42 dB): more sensitivity, more squash and sustain. Make-up gain follows the threshold. A little dark, like the pedals it's modelled on. |
| **RS Comp** | **Sustain**, **Level** (-18 to +12 dB) | Softer and smoother: ratio 5:1, a wide 12 dB knee, 9 ms attack, 400 ms release. Sustain sets the threshold (-8 to -38 dB). |

**Drives, distortions, fuzz and boosts.** These run at four times the sample rate inside (oversampled), so the clipping
stays smooth instead of turning harsh and fizzy. For Yellow Dist, Red Drive, Cruncher, Face Fuzz and ST Drive the
level knob at 5.0 is about as loud as the block switched off, whatever the gain; it gives -15 to +15 dB around that.

| Type | Controls | How it works |
|---|---|---|
| **Yellow Dist** | **Output**, **Distortion** | An op-amp distortion with diodes: 6 to 40 dB of gain, much of the low end trimmed before the clipping (it stays tight), a darker top. |
| **Red Drive** | **Drive**, **Tone**, **Level** | The mid-hump overdrive: lows cut before the clipping, 8 to 42 dB of gain, soft clipping. Tone is a low-pass from 700 Hz to 6.9 kHz. |
| **Cruncher** | **Volume**, **Tone**, **Gain** | High gain, asymmetric: 16 to 46 dB. Tone tilts the sound from dark to bright (-10 to +10 dB, bass down as treble goes up). |
| **Face Fuzz** | **Gain**, **Tone**, **Output** | A fuzz with full bass and lopsided clipping: 12 to 44 dB of gain. Tone is a low-pass from 1.5 kHz to 10 kHz. |
| **ST Drive** | **Volume**, **Gain**, **Filter** | An amp-like drive (0 to 38 dB of gain) that mixes the clean signal below about 120 Hz back in, so the low end stays solid: good on bass. Filter tilts dark to bright (-8 to +10 dB). |
| **Boost RC** | **Gain**, **Volume**, **Bass**, **Treble** | A clean boost with lots of headroom: 0 to 20 dB of gain. Bass and Treble are shelves at 100 Hz and 3.5 kHz, -15 to +15 dB. Volume is -18 to +12 dB, and turns itself down by half the gain you add. |
| **Boost AC** | **Gain**, **Volume**, **Bass**, **Treble** | A boost that pushes into soft clipping when you turn it up: 0 to 26 dB. Bass and Treble are -12 to +12 dB, at 100 Hz and 3.5 kHz. Volume is -18 to +12 dB. |

**Changing the type** fades the old one out and the new one in (8 ms each), so it doesn't click.

**In the chain.** In a Free chain you can have up to 3 OD/FX, for example a compressor, then a boost into a drive.
A Fixed chain starts with it after the Gate, before the Amp. MIDI CC 81 switches the first one.

**Cost.** The drive, distortion, fuzz and boost types cost a fair amount (the oversampling); the compressors very
little. Off, the
block costs nothing.

</details>

## Amp (NAM models)

The Amp block plays a Neural Amp Modeler (NAM) capture from one of the 100 amp slots. You load models into the
slots from a computer ([Your own amp models and IRs](amp-models-and-irs.md)).

| Control | What it does |
|---|---|
| **Model** | The amp model. Shows **None** when no model is saved. |
| **Variant** | Only when the model has more than one variant (for example several gain settings of one amp). |
| **Engine** | Only when the model has a fitted filter. **Native NAM A2 Lite** plays the model itself. **Fitted Filter** plays a lighter copy of it that uses much less of the processor. |
| **Input** | -24 to +24 dB into the model: more drives it harder. |
| **Output** | -36 to +12 dB after the model. |
| **Normalize** | This model's level, -24 to +24 dB from the level stored in its file. It belongs to the model: every preset that plays it uses it. |
| **Learn Normalize** | Press it and play for 8 seconds: the pedal sets Normalize from your playing. |

![The Amp page](images/amp-page.png)

The Amp is by far the heaviest block for the processor ([DSP load](dsp-load.md)).

<details class="more">
<summary>More about the Amp</summary>

| Control | Range | Default | What it does |
|---|---|---|---|
| **Model** | your saved models | the first | The amp model. The list shows each model once, in slot order. |
| **Variant** | the model's variants | the first | Shown only when the model has more than one (packs: [Your own amp models and IRs](amp-models-and-irs.md#packs)). |
| **Engine** | Native NAM A2 Lite, Fitted Filter | Native NAM A2 Lite (new blocks: Settings > Sound > New Amp Engine) | Shown only when the model has a fitted filter; without one the pedal plays Native NAM A2 Lite, whatever the preset stores. |
| **Input** | -24 to +24 dB | 0 dB | The level going into the model. Higher drives it harder, like turning up the gain on the real amp. |
| **Output** | -36 to +12 dB | 0 dB | The level after the model. |
| **Normalize** | -24 to +24 dB, in half dB | 0 dB (the file's level) | Kept per model, not per preset. A double press sets it back to 0 dB. |
| **Learn Normalize** | a button | | Shows **Learning** and how far along. Press again to stop. |

**How it works.** A NAM model is a neural network trained on a real amp: the pedal runs the model's A2-Lite version on
every sample. The model sets the amp's sound and how it reacts to how hard you play; Input is how hard it is hit.

**Fitted Filter.** A much simpler circuit (a filter, a distortion curve, a filter) fitted on a computer to sound
as close as it can to the model. It uses about 14 % of the processor instead of about half, which leaves room for
more effects. It is close on clean and lightly driven models and further off on high-gain ones, so compare the two
on your model. A model needs its fitted filter made first ([Fitted filters](amp-models-and-irs.md#fitted-filters)).
Switching Engine crossfades over 20 ms, so you can switch it in a scene.

**Levels.** Each model's loudness is stored with it, and the pedal turns every model to the same level (-18 dB) before
Output. Switching models, or presets with different models, stays at about the same volume. Use Output to balance
it against the rest of your presets.

That loudness is measured on NAM's test signal, not on your instrument, so some models still play a few dB quieter or
louder than others (clean, bass-heavy captures tend to be quiet, line-out captures loud). **Normalize** corrects that
for a model. Turn it by ear, or press **Learn Normalize** and play as you normally do: the pedal measures how loud the
model plays compared with what goes into it (as a loudness meter hears it; pauses don't count) until it has 8 seconds
of playing, then sets Normalize from that (**Normalize learned: +2 dB**). You can still turn it afterwards; a second
after you stop, it is saved to the model (**Normalize saved to the model**). If learned
models all play too soft or too loud for you, change **Settings > Sound > Normalize Level**: every normalized model
moves together. Normalize
belongs to the model, not the preset: every preset and both Amps that play it use it, it stays when the slot is
renamed, and presets and scenes don't change it (use Output for a preset's own level). At 0 dB the model plays at the
file's level, as before. Learning stops by itself if the model changes or nothing is played for 30 seconds. The tone
doesn't change: the level is set after the model, as Output is.

![The Amp page, the knob on Normalize: the line under the dials says it is saved to the model](images/amp-normalize.png)

**Changing the model** loads it from flash, and the sound is muted for a moment while it does. Switching between
presets or scenes that use the same model doesn't reload it. When you change Model, the pedal keeps the same variant
name if the new model has it; otherwise the same place in the list.

**Scenes** can change Input, Output, Engine and on/off, but not the model: it is the same in all four scenes.

**In the chain.** Up to two Amps per chain (Free chains), each with its own model, Engine and levels: **Amp 1** and
**Amp 2** on Home. They can go in a Split's rows. A Fixed chain has one, after OD/FX, before the Cab. MIDI CC 82
switches the first.

**Cost.** The Amp is by far the heaviest block: about half of the processor in Native NAM A2 Lite, about 14 % as a
Fitted Filter. The second Amp runs from slower memory and costs about a third more, so two Native Amps don't fit;
a Native Amp with a Fitted Filter one, or two Fitted Filters, do. The pedal won't switch on a block that would
overload it. The Amp is the first one the pedal lightens or switches off if the DSP overloads ([DSP load](dsp-load.md)).

</details>

## Cab (IRs)

The Cab block plays an impulse response (IR) from one of the 100 IR slots.

| Control | What it does |
|---|---|
| **IR** | The cab IR. |
| **Variant** | Only when the IR has more than one variant (for example mics or positions). |
| **Length** | How much of the IR plays: **Full** (shown with the IR's own length, up to 85 ms), then the shorter of 43, 21, 11 and 5 ms. Shorter uses less of the processor. |
| **Level** | -24 to +12 dB. |
| **Low cut** | 20 Hz (**Off**) to 1 kHz, 12 dB/octave, after the IR. |
| **High cut** | 1 kHz to 20 kHz (**Off**), 12 dB/octave, after the IR. |

When you change **Model** (or **IR**), the pedal keeps the same variant name if the new one has it (the same mic on
another cab); otherwise it keeps the same place in the list. Silence at the start of an IR is trimmed off when it
loads, so it adds no delay.

![The Cab page with an IR, its variant and the cuts](images/cab-page.png)

A preset remembers which slot its model and IR are in. If you replace a slot, every preset that uses it plays the new
one.

<details class="more">
<summary>More about the Cab</summary>

| Control | Range | Default | What it does |
|---|---|---|---|
| **IR** | your saved IRs | the first | The cab impulse response. |
| **Variant** | the IR's variants | the first | Shown only when the IR has more than one (for example several mics or positions). |
| **Length** | Full (NN ms), then 43, 21, 11, 5 ms | Full (new blocks: Settings > Sound > New Cab Length) | How much of the IR plays; the last 0.7 ms fades out. Only lengths shorter than the IR are listed. A preset that stores a length longer than its IR plays all of it and shows Full; it keeps its length for a longer IR. |
| **Level** | -24 to +12 dB | 0 dB | The level after the IR. |
| **Low cut** | Off (20 Hz) to 1 kHz | Off | Removes low end below the frequency, 12 dB per octave. |
| **High cut** | 1 kHz to 20 kHz (Off) | Off | Removes high end above the frequency, 12 dB per octave. |

**How it works.** An impulse response is a recording of how a speaker cabinet and a microphone colour sound. The pedal
applies it to your signal (convolution), up to 4096 samples long (85 ms at 48 kHz), which covers almost every cab IR.
Silence at the start of the IR is skipped when it loads, so it adds no delay.

**Length.** Most of a cab's sound is in its first few milliseconds; the rest is the room and the cabinet's ring.
Shorter lengths cost less: Full about 20 % of the processor, 43 ms about 13 %, 21 ms about 9 %, 11 ms about 8 %,
5 ms about 7 %. Stock firmware plays 8 ms. Try 21 ms first: on most cab IRs it is hard to tell from Full.

**The cuts** are there because most IRs have more low rumble and high fizz than you want in a mix: a low cut around
80 to 100 Hz tightens the low end, a high cut around 6 to 8 kHz takes off the fizz. They work on the Cab's output
only, apart from the EQ block.

**Changing the IR** loads it from flash (a moment of silence). Scenes can't change the IR, but they can change the
level, the cuts and the Length.

**In the chain.** Up to two Cabs per chain (Free chains), each with its own IR, Length, level and cuts, normally each
right after an Amp; they can go in a Split's rows. Turn a Cab off if you go into a real guitar cab. MIDI CC 83
switches the first. The second Cab's Length row lists every length, whatever its IR's.

**Cost.** About a fifth of the processor at Full; see Length above. The second Cab costs about a third more (slower
memory).

</details>

## EQ

The EQ page draws the response curve; the band you are editing is the highlighted dot. Rows: **Type**, then
**Preset**, then the type's bands.

**Type:**

- **Parametric**: **Low cut** (Off, 20 Hz to 1 kHz), **Bass** and **Bass Hz** (shelf, 40 to 500 Hz), **Low mid**
  (50 Hz to 1 kHz), **Mid** (150 Hz to 5 kHz) and **High mid** (800 Hz to 12 kHz), each with its own **Hz** and **Q** (**Low mid Hz**, **Low mid Q** and so on;
  Q 0.3 to 6), **Treble** and **Treble Hz** (shelf, 1 to 10 kHz), **High cut** (1 to 20 kHz, Off), **Level**. Gains are
  +/-15 dB, Level +/-12 dB.
- **Graphic 6**: **100 Hz**, **220 Hz**, **500 Hz**, **1.2 kHz**, **2.5 kHz**, **6.4 kHz** (+/-12 dB each), **Level**.
- **Graphic 10**: **31 Hz** to **16 kHz** in octaves (+/-12 dB each), **Level**.

**Preset** sets all bands to a starting curve as you turn, so you hear each one. **Flat** resets the EQ. The row
shows **Custom** once you have changed a band.

![The Parametric EQ](images/eq-parametric.png) ![The Graphic 10 EQ](images/eq-graphic10.png)

| Type | Presets |
|---|---|
| Parametric | Flat, Mid scoop, Mid boost, Bright, Warm, Tight lows, Clear lows, Bass growl, Slap, Presence, Air, Lo-fi |
| Graphic 6 | Flat, Mid scoop, Mid boost, Bright, Warm, Bass boost, Presence, Lo-fi |
| Graphic 10 | Flat, Mid scoop, Mid boost, Bright, Warm, Bass boost, Rumble cut, Presence, Lo-fi |

<details class="more">
<summary>More about the EQ</summary>

**Parametric** (default: flat, both cuts off)

| Control | Range | Default | What it does |
|---|---|---|---|
| **Low cut** | Off (20 Hz) to 1 kHz | Off | High-pass, 12 dB per octave. |
| **Bass** / **Bass Hz** | -15 to +15 dB / 40 to 500 Hz | 0 dB / 100 Hz | A low shelf: everything below the frequency up or down. |
| **Low mid** / **Low mid Hz** / **Low mid Q** | -15 to +15 dB / 50 Hz to 1 kHz / 0.3 to 6 | 0 dB / 250 Hz / 1.0 | A peak (bell). Q is its width: low Q is wide and gentle, high Q narrow. |
| **Mid** / **Mid Hz** / **Mid Q** | -15 to +15 dB / 150 Hz to 5 kHz / 0.3 to 6 | 0 dB / 800 Hz / 0.9 | A peak. |
| **High mid** / **High mid Hz** / **High mid Q** | -15 to +15 dB / 800 Hz to 12 kHz / 0.3 to 6 | 0 dB / 2.5 kHz / 1.0 | A peak. |
| **Treble** / **Treble Hz** | -15 to +15 dB / 1 to 10 kHz | 0 dB / 3 kHz | A high shelf: everything above the frequency up or down. |
| **High cut** | 1 kHz to 20 kHz (Off) | Off | Low-pass, 12 dB per octave. |
| **Level** | -12 to +12 dB | 0 dB | The level after the EQ. |

**Graphic 6** has bands at 100 Hz, 220 Hz, 500 Hz, 1.2 kHz, 2.5 kHz and 6.4 kHz, and **Graphic 10** in octaves from
31 Hz to 16 kHz. Each band is -12 to +12 dB (default 0), and the bands are as wide as they need to be to meet their
neighbours, so a row of equal settings gives a smooth curve. Both have a **Level** (-12 to +12 dB).

**The curve** on the page is worked out by the same code as the sound, so what you see is what you hear. The band
you're editing is the highlighted dot.

**Preset** isn't a saved setting: it applies a curve when you turn it, and otherwise shows which preset your bands
match, or **Custom**. The presets are listed above. Extra EQ copies in a Free chain don't have the Preset row.

**In the chain.** Up to 3 EQ in a Free chain: for example one before the amp to shape what hits it, one after the cab.
A Fixed chain starts with it after the Cab. Off in a new preset. MIDI CC 84 switches the first one.

**Cost.** Small, whichever type.

</details>

## Mod

| Type | Controls |
|---|---|
| **Chorus** | **Rate** (0.1 to 5 Hz), **Depth**, **Mix** |
| **Vibrato** | **Rate** (0.2 to 10 Hz), **Depth** (pitch only, fully wet) |
| **Flanger** | **Rate** (0.05 to 5 Hz), **Depth**, **Feedback** (to 95 %), **Mix** |
| **Phaser** | **Rate** (0.05 to 5 Hz), **Depth**, **Feedback** (to 90 %), **Mix** |
| **Uni-Vibe** | **Rate** (0.2 to 8 Hz), **Intensity**, **Mode** (**Chorus** / **Vibrato**) |
| **Tremolo** | **Rate** (0.5 to 15 Hz), **Depth**, **Shape** (sine to square) |
| **Rotary** | **Speed** (**Slow** / **Fast**; the speakers speed up and slow down gradually), **Depth**, **Mix** |
| **Envelope filter** | **Sensitivity**, **Range**, **Resonance**, **Mode** (**Low-pass** / **Band-pass**), **Mix**: an auto-wah that follows how hard you play |
| **Detune** | **Detune** (0 to 30 cents), **Mix**: a doubler, one voice up and one down |

![The Mod page with Detune](images/mod-detune.png)

<details class="more">
<summary>More about Mod</summary>

Every type's **Depth**, **Mix**, **Feedback**, **Intensity**, **Shape**, **Sensitivity**, **Range** and **Resonance**
are percentages.

| Type | Defaults | How it works |
|---|---|---|
| **Chorus** | Rate 0.8 Hz, Depth 50 %, Mix 50 % | Two slightly delayed copies of your signal (around 8 ms) swept in opposite directions, added to the dry signal. Mix sets how much of them you hear. |
| **Vibrato** | Rate 4 Hz, Depth 40 % | The pitch wobbles. Only the effected signal comes out (no dry), as in a real vibrato pedal. |
| **Flanger** | Rate 0.3 Hz, Depth 70 %, Feedback 50 %, Mix 50 % | A very short sweeping delay (0.3 to 6 ms) mixed with the dry signal: the jet sound. Feedback (up to 95 %) makes it sharper and more metallic. |
| **Phaser** | Rate 0.5 Hz, Depth 80 %, Feedback 40 %, Mix 100 % | Six phase stages swept from 150 Hz up to 4.5 octaves above (Depth sets how far). Mix 100 % is the classic phaser (an even blend of dry and phased); lower is subtler. Feedback up to 90 %. |
| **Uni-Vibe** | Rate 2 Hz, Intensity 70 %, Mode Chorus | Four phase stages driven by a lamp-and-photocell-style sweep: uneven, throbbing, a slight volume pulse. **Chorus** mixes it with the dry signal, **Vibrato** is the effected signal alone (pitch wobble). |
| **Tremolo** | Rate 5 Hz, Depth 60 %, Shape 30 % | The volume goes up and down. Shape goes from a smooth sine (0 %) to a hard on/off square (100 %). |
| **Rotary** | Speed Slow, Depth 70 %, Mix 100 % | A rotating speaker: the sound is split at 800 Hz into a horn and a drum that spin at their own speeds. Switching Slow / Fast speeds them up or slows them down gradually, the horn in about a second, the heavier drum more slowly, like the real thing. |
| **Envelope filter** | Sensitivity 60 %, Range 70 %, Resonance 50 %, Mode Low-pass, Mix 100 % | A filter that opens as you play harder (auto-wah): it reacts in 4 ms and closes over 120 ms. Sensitivity sets how much your playing moves it, Range how far it sweeps (from 120 Hz up to 6.5 octaves), Resonance how peaky it is. **Low-pass** is funky and round; **Band-pass** is more vocal. |
| **Detune** | Detune 10 cents, Mix 50 % | Two copies, one tuned up and one down by the amount (0 to 30 cents), added to the dry signal: a thick doubled sound. |

Rates: Chorus 0.1 to 5 Hz, Vibrato 0.2 to 10 Hz, Flanger and Phaser 0.05 to 5 Hz, Uni-Vibe 0.2 to 8 Hz, Tremolo 0.5 to
15 Hz.

**Changing the type** fades the effect out (10 ms), switches, and fades the new one in. **Switched off**, Mod fades
to the dry signal (no tail).

**In the chain.** Up to 3 Mod in a Free chain. A Fixed chain starts with it after the EQ, before the Delay. Off in a
new preset. MIDI CC 85 switches the first one.

**Cost.** Small.

</details>

## Delay

Every type has **Time** (20 to 2000 ms), **Feedback**, **Mix**, **Sync** and **Tap note**.

| Type | Extra controls |
|---|---|
| **Digital** | (none) Clean repeats. |
| **Analog** | **Tone**. Repeats get darker and slightly driven. Feedback goes to 105 %, so it can self-oscillate. |
| **Tape** | **Wow/flutter**, **Age**. Age darkens and drives the repeats; time changes glide (pitch bends). Feedback to 105 %. |
| **Mod** | **Rate** (0.1 to 3 Hz), **Depth**: chorused repeats. |
| **Reverse** | (none) Repeats play backwards; Time is the length of each reversed piece. |

![The Delay page with Tape](images/delay-tape.png)

<details class="more">
<summary>More about the Delay</summary>

| Control | Range | Default | What it does |
|---|---|---|---|
| **Time** | 20 to 2000 ms, in 10 ms steps | 350 ms | The time between repeats. On **Sync: Tempo**, once there is a tempo, the tempo sets it and the row is greyed. |
| **Feedback** | 0 to 95 % (Analog and Tape: 105 %) | Digital 35 %, Analog and Tape 50 %, Mod 40 %, Reverse 30 % | How much of each repeat comes back: more is more repeats. |
| **Mix** | 0 to 100 % | Digital 35 %, Analog, Tape and Mod 40 %, Reverse 50 % | How loud the repeats are. Your dry signal stays at full level whatever the Mix. |
| **Sync** | Tempo, Own | Tempo | **Tempo**: once there is a tempo (tapped, MIDI clock, or the drums' Tempo), the time is always the tempo times the Tap note, also when a preset or scene loads. **Own**: Time is yours; taps and MIDI clock leave it, and the Tap note row goes. |
| **Tap note** | 1/4, Dotted 1/8, 1/8, 1/8 triplet, 1/16 | Dotted 1/8 | What the beat becomes: at 120 BPM on Dotted 1/8 the time is 375 ms. See [Tap tempo](#tap-tempo). |

| Type | Its own controls | How it works |
|---|---|---|
| **Digital** | (none) | Clean, exact repeats. |
| **Analog** | **Tone** (default 50 %) | Each repeat is darker than the last (Tone: a low-pass from 700 Hz to 6 kHz), a little saturated and gently wobbling, like a bucket-brigade pedal. Above 100 % feedback it builds up into self-oscillation; the saturation keeps it from running away. |
| **Tape** | **Wow/flutter**, **Age** (both default 40 %) | Wow (a slow pitch drift) and flutter (a fast one) from a worn tape. Age darkens the repeats (7 kHz down to 2 kHz) and drives them harder. Time changes glide slowly, so turning Time bends the pitch like a tape echo. Feedback to 105 %. |
| **Mod** | **Rate** (0.1 to 3 Hz, default 0.8 Hz), **Depth** (50 %) | The repeats are chorused. |
| **Reverse** | (none) | The repeats play backwards. Time is the length of each reversed piece; two read heads cross-fade so the pieces join smoothly. |

**Trails.** Switched off, the delay stops taking in new sound but lets the repeats it has ring out. Switching it back
on doesn't cut them.

- **Changing scene** loads nothing, so the repeats always ring on, even when the new scene switches the delay off.
- **Changing preset** goes silent for a moment while the new preset loads. After that, the old repeats ring on if
  the new preset's chain has that Delay, whether it is on or off there; they are gone if its chain doesn't have it.
  **Settings > Sound > Tails Across Presets** changes this: **Ring out** (default) as above, **Cut** drops them at
  every preset change, **As before** cuts an off reverb's tail but lets an off delay ring on.

**Changing the time** (the knob, a tap, a scene) glides to the new time instead of jumping, so there are no
clicks; on Tape it glides slowly and bends the pitch. Changing the type fades the old repeats out over 10 ms.

**In the chain.** Up to 3 Delays in a Free chain, each with its own Time, Sync and Tap note: tap once and the ones
on Tempo follow, each by its own note. Two Delays on Tempo in a Split's rows stay on the same beat; set one to Own
to give it a time of its own. A Fixed chain starts with the Delay after Mod, before the Reverb. Off in a new preset. MIDI CC
86 switches the first one.

**Cost.** Small.

</details>

## Reverb

| Type | Controls |
|---|---|
| **Room** | **Decay**, **Tone**, **Mix** |
| **Hall** | **Decay**, **Pre-delay** (0 to 99 ms), **Tone**, **Mix** |
| **Plate** | **Decay**, **Pre-delay** (0 to 99 ms), **Tone**, **Mix** |
| **Spring** | **Decay**, **Tone**, **Mix** |
| **Shimmer** | **Decay**, **Shimmer** (the octave-up amount), **Tone**, **Mix** |

![The Reverb page with Shimmer](images/reverb-shimmer.png)

<details class="more">
<summary>More about the Reverb</summary>

**Decay** and **Tone** show 0 to 10; **Mix** and **Shimmer** are percentages. Mix sets how loud the reverb is; your dry
signal stays at full level.

| Type | Defaults | How it works |
|---|---|---|
| **Room** | Decay 5.0, Tone 6.0, Mix 30 % | A small, dense room (a Freeverb-style design). Tone: low is a soft, dark room, high a bright one. |
| **Hall** | Decay 5.0, Pre-delay 20 ms, Tone 5.0, Mix 35 % | A large, smooth hall with a long build-up; a slow movement inside keeps long tails from ringing metallic. |
| **Plate** | Decay 5.0, Pre-delay 10 ms, Tone 6.0, Mix 35 % | A studio plate: bright and dense. |
| **Spring** | Decay 5.0, Tone 5.0, Mix 35 % | An amp's spring reverb, with the "boing" of the springs. |
| **Shimmer** | Decay 6.0, Shimmer 50 %, Tone 6.0, Mix 40 % | The plate with an octave-up shifter inside it, so the tail rises into a choir. Shimmer is how much of the octave goes back in. |

**Pre-delay** (Hall and Plate, 0 to 99 ms) is a gap before the reverb starts, so your notes stay clear in front of it.

**Trails.** Switched off, the reverb stops taking in new sound and lets its tail ring out.

- **Changing scene** loads nothing, so the tail always rings on, even when the new scene switches the reverb off.
- **Changing preset** goes silent for a moment while the new preset loads. After that, the tail rings on if the
  new preset's chain has that Reverb, whether it is on or off there; it is gone if its chain doesn't have it.
  **Settings > Sound > Tails Across Presets** changes this: **Ring out** (default) as above, **Cut** drops it at
  every preset change, **As before** cuts an off reverb's tail (an off delay still rings on).

**Changing the type** fades the old one out (10 ms) and starts the new one empty.

**In the chain.** Up to 2 Reverbs in a Free chain. A Fixed chain starts with the Reverb last. Off in a new preset. MIDI CC
87 switches the first one.

**Cost.** Room and Spring are moderate; Hall and Shimmer cost the most. A second Reverb costs about twice the first.
After it has been off for about a second with nothing left in its tail, it costs nothing.

</details>

## Wah

A wah pedal's sound: a resonant peak that sweeps from low (heel, dark) to high (toe, bright). It is its own block:
first in a Fixed chain (move it like any block; **Settings > Sound > Wah in Fixed Chains: Off** leaves it out), and
one per Free chain from **+ Add a block**. On a full Dual Stomp the **Built-in Pedal**'s state 2 moves it, and its button switches between volume and wah (see
[The full Dual Stomp's pedal](controls.md#the-full-dual-stomp-s-pedal)); moving the pedal does not mark the preset as edited.

| Model | Sound |
|---|---|
| **Classic** | The common American wah: a strong vocal peak, about 420 Hz to 2.1 kHz. |
| **Vintage** | An early British wah: a smoother, narrower sweep (480 Hz to 1.6 kHz). |
| **Vocal** | A sharper, talkier peak (380 Hz to 2 kHz). |
| **Wide** | A longer sweep, deep at the heel and bright at the toe (280 Hz to 3 kHz). |
| **Bass** | Low (180 Hz to 1.2 kHz) and keeps more of the low end: for bass or a fatter guitar wah. |

Controls: **Model**, **Position** (heel 0 %, toe 100 %), **Mix** (wet / dry), **Level** (-24 to +12 dB).

<details class="more">
<summary>More about the Wah</summary>

| Control | Range | Default | What it does |
|---|---|---|---|
| **Model** | Classic, Vintage, Vocal, Wide, Bass | Classic | The wah's sweep and voice (above). |
| **Position** | 0 % (heel) to 100 % (toe) | 50 % | Where the pedal is. |
| **Mix** | 0 to 100 % | 100 % | Wah against your dry signal. |
| **Level** | -24 to +12 dB | 0 dB | The wah's output level. |

**How it works.** A resonant filter sweeps a peak through the frequencies as the position goes from heel to toe. The
peak gets a little wider toward the toe, as in a real wah, and some of your signal's low end and body is let through
as a real wah lets it through.

**Moving it.** Any pedal in **Settings > Expression Pedal** can move Position: the full Dual Stomp's **Built-in
Pedal** (state 2), a pedal in the Tiny Stomp's Exp / Ctrl jack, or a MIDI pedal
([Expression pedals](controls.md#expression-pedals)). Without one, turn Position with the knob. Moving the position doesn't mark the preset as edited, and Position is
the same in all four scenes: it's where your foot is, not part of the sound.

**Off** costs nothing. Its on/off, model, mix and level can differ per scene.

</details>

## Split

Sends the signal down two rows, **A** and **B**, at once and mixes them back at its Merge (Free chains, one per
chain, from **+ Add a block**). **Level A** / **Level B** (-60 to +12 dB, default 0 dB) and **Pan A** / **Pan B**
(default A hard left, B hard right). Each row holds up to four blocks, any but the Gate. See
[Split: two rows side by side](home.md#split-two-rows-side-by-side).

## Global EQ

A Parametric EQ on the pedal's outputs, after the master volume. It is a setting, not part of presets: use it to fit
the pedal to a room, an amp or headphones. Open it with the G-EQ button or **Settings > Sound > Global EQ** (on the Tiny Stomp: **Global EQ** in the menu); on its page, press
G-EQ (or the card) to switch it on or off. It has the same bands as the Parametric EQ, plus a **Preset** row: Flat,
Rumble cut, Rumble + fizz cut, Boomy room, Bright room, Headphones, Small speaker. It does not affect USB recording. A double press doesn't reset its bands: use **Preset: Flat**.

![The Global EQ](images/global-eq.png)

<details class="more">
<summary>More about the Global EQ</summary>

**Controls.** The same as the Parametric EQ above: Low cut, Bass and Bass Hz, Low mid, Mid and High mid each with Hz
and Q, Treble and Treble Hz, High cut and Level, with the same ranges. All flat by default, and the Global EQ is off.

**Presets:**

| Preset | What it does |
|---|---|
| **Flat** | Back to no change. |
| **Rumble cut** | Low cut at 40 Hz. |
| **Rumble + fizz cut** | Low cut at 40 Hz, high cut at 10 kHz. |
| **Boomy room** | Low cut at 30 Hz and a 4 dB dip at 150 Hz. |
| **Bright room** | Treble down 3 dB from 4 kHz, high cut at 12 kHz. |
| **Headphones** | Low mid down 2 dB at 250 Hz, treble down 2 dB from 7 kHz. |
| **Small speaker** | Low cut at 70 Hz, bass down 3 dB, high mid down 2 dB at 3 kHz. |

**Where it is.** After the master volume, on the outputs. It is not part of presets or scenes: it stays the same
whatever you load, which is the point. It is not on USB recording either, so your recordings get the presets' sound
without the room correction.

**Switching it.** The G-EQ button (on its page, press G-EQ again or the card), or a MIDI CC mapped to it.

</details>

## Tap tempo

Tap tempo sets the delay time from your taps. Ways to tap:

- a Stomp footswitch set to **Tap tempo** (the left one by default);
- a button with the **Tap tempo** action;
- a pedal footswitch (Settings > Expression Pedal, the Tiny Stomp's Exp / Ctrl jack too) with the **Tap tempo** job;
- MIDI CC 64, or MIDI clock (see [MIDI](midi-bluetooth-usb.md#midi)).

The tempo is the average of the last three gaps between taps. Taps must be 0.1 to 2 s apart; a longer gap starts
over. A Delay on **Sync: Tempo** (the default) takes the beat times its **Tap note**: **1/4**, **Dotted 1/8**
(default), **1/8**, **1/8 triplet** or **1/16**. It keeps following: a new Tap note, another preset or another scene
takes the tempo at once. A Delay on **Own** keeps its time. The pedal shows **Tempo N BPM, delay N ms**. The
footswitch bar shows **Tap** and the BPM, and a Tap footswitch's light flashes on the beat. Delay copies in a Free
chain follow too, each by its own Sync and Tap note.

Until you tap (or MIDI clock or the drums set a tempo) after switching on, every Delay plays its saved time. To have
a preset load with its saved time even then, set **Settings > MIDI > Delays at a Load** (also on the Sound card) to **Keep saved time**: the
saved time plays until the next tap or clock change, as before.
