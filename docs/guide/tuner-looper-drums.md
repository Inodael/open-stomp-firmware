# Tuner, Looper and Drums

The three tools you reach from anywhere: the tuner with both footswitches held, the looper with EQ + Mod, the drums
with Delay + Reverb (on the Tiny Stomp, all three are in the menu).

## Tuner

**Opening it:** hold both footswitches (0.8 s by default). It opens while you still hold them. Also: a button with
the **Tuner** action, the expression pedal's button set to **Tuner**, **Tuner** in the Tiny Stomp's menu, or MIDI CC 68
(64 or more).

**The screen** shows, from the top: the reference (**A4 440 Hz**) and **DI** or **MUTED** (what the outputs play); the
note in large letters between two arrows; a cents meter from -50 to +50 with a needle; a strobe; the cents and the
frequency in Hz; and two chips, **Output** (**Dry (DI)** or **Muted**) and **A4** (for example **440 Hz**).

- The left arrow lights when the note is flat (tune up), the right one when it is sharp. Both light up green when
  it is in tune.
- Colours: green within 2 cents, yellow within 10 cents, red further off. When the note stops, the last reading stays,
  dimmed.
- The strobe drifts right when sharp, left when flat, and stands still in tune.

![In tune](images/tuner.png) ![Flat: the left arrow lit](images/tuner-flat.png)

| Control | In the tuner |
|---|---|
| Edit knob (turn) | Reference A4, 430 to 450 Hz (default 440): the **A4** chip. It stays that way next time. |
| Edit knob (press) | Mute / unmute the output: the **Output** chip. It stays that way next time. |
| Edit knob (hold, Tiny Stomp) | Closes the tuner. |
| Any footswitch, or HOME | Closes the tuner. |
| A button with the **Tuner** action, MIDI CC 68 below 64 | Closes the tuner. |
| The other buttons | Nothing. |

The two chips are the tuner's settings: Settings has no Tuner card.

On the Dual Stomp Lite and the Dual Stomp, the footswitch lights show the tuning too: left lit when flat, right lit
when sharp, both when in tune (within 2 cents). See [Footswitch lights](footswitches.md#footswitch-lights).

While tuning, the outputs play your dry signal at the master volume (or nothing, with the **Output** chip on
**Muted**). The effects rest meanwhile. When you leave the tuner, delay and
reverb tails from before are cleared, so the preset starts clean.

## Looper

One mono loop of up to about 135 seconds, with one level of undo / redo. The loop is not saved: it is gone when you
power off.

**Getting to it.** Press **EQ + Mod** together: the **Looper** page opens. Press EQ + Mod again (or press the knob on
the page's card) to switch **On**: the footswitches now run the looper. Leave the page (HOME) and the footswitches go
back to their previous mode; the loop keeps playing. Press EQ + Mod to come back.

The Looper page shows the state (**Empty**, **Recording**, **Playing**, **Overdubbing**, **Stopped**), the time (empty:
the most it can hold, **up to 135 s**), where the loop is (or how full a recording is), and what each footswitch does
now (dimmed while Looper mode is off). Its rows: **Loop level**, **Position**, **After recording**, **Footswitches**
and **Start on opening**. These are the looper's settings: Settings has no Looper card.

- **Footswitches**: **On its page only** (default: leaving the page ends Looper mode) or **Until switched off**
  (Looper mode stays on after you leave the page).
- **Start on opening** (off by default): on, EQ + Mod switch Looper mode on as the page opens.

![Recording](images/looper-recording.png) ![Playing](images/looper-playing.png)

**The footswitches in Looper mode:**

| State | Left (rec / play / dub) | Right (stop / play) |
|---|---|---|
| Empty | Record | (nothing) |
| Recording | Play (or Overdub, see **After recording**) | Stop (the loop is kept) |
| Playing | Overdub | Stop |
| Overdubbing | Play (the overdub is kept) | Stop (kept) |
| Stopped | Play from the start | Play from the start |
| **Held** (0.8 s) | Undo / redo the last overdub | Clear the loop |

Holding the left switch while recording drops the recording. A press that starts an overdub and is then held drops
that overdub. The pedal confirms with **Looper: undone**, **Looper: redone**, **Looper: dropped**, **Looper:
cleared** or **Looper: nothing to undo**.

The footswitch bar shows what each press does, the state in the middle (**REC** and the seconds, **PLAY**, **DUB**,
**STOPPED**) and a line under the bar for where the loop is.

**Position** (on the Looper page):

- **After the effects** (default): records what you hear and plays it back after the chain. The loop follows the
  master knob.
- **Before the effects**: records your dry input and plays it into the chain, so the loop goes through the current
  preset. Change presets and the loop changes sound.

Other ways in: a Stomp footswitch set to **Looper: rec / play / dub** or **Looper: stop / play**; MIDI CC 60 to 63;
or, with **Settings > Footswitches > Looper Mode: Footswitch cycle** (or **Both**), Looper mode in the tap-both cycle.
**Settings > Knob and Buttons > EQ + Mod: Looper Page: Off** makes EQ + Mod switch Looper mode on and off directly,
with no page.

In the tuner, a loop after the effects keeps playing; a loop before the effects is silent.

## Drums

A drum machine with synthesised kick, snare, hi-hats and rim, mixed into the outputs.

**Getting to it.** Press **Delay + Reverb** together: the **Drums** page opens. Press them again there (or press the
knob on the card) to start or stop. The page shows the pattern as a grid with the step playing lit. Rows:
**Pattern**, **Tempo**, **Level**, **Tempo follows tap** and **Start on opening** (off by default: on, the drums
start as the page opens). These are the drums' settings: Settings has no Drums card. **Settings > Knob and Buttons**
has the button pair's: **Delay + Reverb: Drums Page** (off: the pair starts and stops the drums directly, with no
page) and **Delay + Reverb Buttons** (**Blocks only**: no drums combination).

**Patterns:** Metronome, Rock (default), Rock 16ths, Pop, Half-time, Funk, Disco, Hip-hop, Metal, Shuffle, Blues 12/8,
Waltz, Country, Reggae, Bossa nova.

![The Drums page playing Rock](images/drums.png) ![Blues 12/8](images/drums-blues.png)

- **Tempo**: 40 to 240 BPM (default 100).
- **Level**: -24 to +6 dB (default -6 dB), times the master volume.
- **Tempo follows tap** (on by default): one tempo shared with tap tempo and MIDI clock. A tap changes the drum tempo;
  changing the drum tempo changes the tap tempo, and the Delays on Sync: Tempo follow it.

The drums are not recorded by the looper or into USB recording. In the tuner they keep playing with your dry
signal; with the tuner's output muted they are silent too. While they play, the status bar shows the tempo and a dot
on each beat (green on the first beat of the bar).

The pedal says **Drums: Rock, 100 BPM** when they start from the button pair (with **Delay + Reverb: Drums Page** off) and
**Drums off** when they stop. A Tempo set by taps or MIDI clock isn't saved by itself; it is kept the next time a setting changes.
