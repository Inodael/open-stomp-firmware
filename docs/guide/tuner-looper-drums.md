# Tuner, Looper and Drums

The three tools you reach from anywhere: the tuner with both footswitches held, the looper with EQ + Mod, the drums
with Delay + Reverb (on the Tiny Stomp, all three are in the menu).

## Tuner

**Opening it:** hold both footswitches (**Hold Both: Tuner** and **Hold Time**, 0.8 s by default, in
Settings > Footswitches). It opens while you still hold them. Also: a button with
the **Tuner** action, a pedal footswitch (Settings > Expression Pedal) with the **Tuner** action, **Tuner** in the Tiny Stomp's menu, or MIDI CC 68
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

One mono loop of up to about 135 seconds, with several levels of undo / redo (up to 8 for loops up to about 30
seconds; one for the longest). The loop is not saved on the pedal: it is gone when you power off. Open Stomp Manager
can save it to a WAV file and load one back (USB).

The loop point is clean: a recording keeps the 20 ms you played just before the press (a slightly late press doesn't
cut the first note), and its end is crossfaded into what came before that, so the loop runs round without a click.

**Getting to it.** Press **EQ + Mod** together: the **Looper** page opens. Press EQ + Mod again (or press the knob on
the page's card) to switch **On**: the footswitches now run the looper. Leave the page (HOME) and the footswitches go
back to their previous mode; the loop keeps playing. Press EQ + Mod to come back.

The Looper page shows the state (**Empty**, **Armed**, **Recording**, **Playing**, **Overdubbing**, **Stopped**), the
time (empty: the most it can hold, **up to 135 s**), the loop's waveform with the part played so far lit (recording:
how full it is), and what each footswitch does now (dimmed while Looper mode is off). Its rows: **Loop level**,
**Position**, **After recording**, **Footswitches**, **Start on opening**, **Stop**, **Record starts**, **Sync to
drums**, **Overdub decay**, **Undo**, **Half speed** and **Reverse**. These are the looper's settings: Settings has no
Looper card. While armed the page says **waits to record**; with Reverse or Half speed on, **rev** or **1/2** shows
before the time.

- **Loop level**: -12 to +6 dB (default 0 dB); the Mixer's **Looper** fader is the same setting.
- **After recording**: **Play** (default) or **Overdub**: what the left press that ends a recording goes on to.

- **Footswitches**: **On its page only** (default: leaving the page ends Looper mode) or **Until switched off**
  (Looper mode stays on after you leave the page).
- **Start on opening** (off by default): on, EQ + Mod switch Looper mode on as the page opens.
- **Stop**: how the right footswitch stops a playing loop. **Immediate** (default), **Fade out** (over 2 seconds), or
  **End of loop** (it plays to the end, then stops). Press it again while it fades or waits: it stops at once. A left
  press meanwhile keeps it playing.
- **Record starts**: **On press** (default) or **When you play**: the press arms the looper (**Armed**, the left light
  flashing) and the recording begins as your signal passes -30 dBFS, with the note's attack. A second left press starts it at
  once; the right one cancels.
- **Sync to drums** (off by default): with the drums playing, the recording begins on the next bar and ends on a bar (a
  press just past a bar ends it on that bar; else on the next one). With the drums stopped, the left press starts them
  for a bar's count-in, and the recording begins on the second bar. The drums then stop and start with the loop.
- **Overdub decay**: **Off** (default), or the loop a little quieter each lap you overdub (**1 dB a lap**, **2 dB a lap**, **3 dB a lap** or **6 dB a lap**),
  so old layers fade away as you add new ones.
- **Undo**: **Several levels** (default) or **Last layer only** (as before 1.2.0: a hold undoes the last overdub,
  the next hold redoes it). With several, each hold undoes one more; when there is nothing left to undo, holds redo.
- **Half speed** and **Reverse**: the loop plays an octave down, or backwards (not saved: they are off at power-on).
  You can overdub over either.

![Recording](images/looper-recording.png) ![Playing](images/looper-playing.png)

**The footswitches in Looper mode:**

| State | Left (rec / play / dub) | Right (stop / play) |
|---|---|---|
| Empty | Record | (nothing) |
| Recording | Play (or Overdub, see **After recording**) | Stop (the loop is kept) |
| Playing | Overdub | Stop |
| Overdubbing | Play (the overdub is kept) | Stop (kept) |
| Stopped | Play from the start | Play from the start |
| Armed | Record now | Cancel |
| **Held** (Hold Time, 0.8 s by default) | Undo (nothing to undo: redo) | Clear the loop |

Holding the left switch while recording drops the recording. A press that starts an overdub and is then held drops
that overdub. The pedal confirms with **Looper: undone**, **Looper: redone**, **Looper: dropped**, **Looper:
cleared** or **Looper: nothing to undo**.

The footswitch bar shows what each press does, the state in the middle (**LOOPER** while empty, **ARMED**, **REC** and the
seconds, **PLAY**, **DUB**, **STOPPED**) and a line under the bar for where the loop is.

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
