# Tuner, Looper and Drums

The three tools you reach from anywhere: the tuner with both footswitches held, the looper with EQ + Mod, the drums
with Delay + Reverb (on the Tiny Stomp, all three are in the menu).

## Tuner

**Opening it:** hold both footswitches (0.8 s by default). It opens while you still hold them. Also: a button with
the **Tuner** action, or MIDI CC 68.

**The screen** shows the note, a cents meter, a strobe and the frequency in Hz.

![In tune](images/tuner.png) ![Flat: the left arrow lit](images/tuner-flat.png)

| Control | In the tuner |
|---|---|
| Edit knob (turn) | Reference A4, 430 to 450 Hz (default 440). |
| Edit knob (press) | Mute / unmute the output. |
| Any footswitch, or HOME | Closes the tuner. |
| The other buttons | Nothing. |

While tuning, the outputs play your dry signal at the master volume (or nothing:
**Settings > Tuner > Output while tuning: Mute**). The effects rest meanwhile. When you leave the tuner, delay and
reverb tails from before are cleared, so the preset starts clean.

## Looper

One mono loop of up to about 140 seconds, with one level of undo / redo. The loop is not saved: it is gone when you
power off.

**Getting to it.** Press **EQ + Mod** together: the **Looper** page opens. Press EQ + Mod again (or press the knob on
the page's card) to switch **On**: the footswitches now run the looper. Leave the page (HOME) and the footswitches go
back to their previous mode; the loop keeps playing. Press EQ + Mod to come back.

The Looper page shows the state, the time, where the loop is (or how full a recording is), and what each
footswitch does now. Its rows: **Loop level**, **Position**, **After recording**.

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
that overdub. The pedal confirms with **Looper: undone**, **Looper: redone**, **Looper: dropped** or **Looper:
cleared**.

The footswitch bar shows what each press does, the state in the middle (**REC** and the seconds, **PLAY**, **DUB**,
**STOPPED**) and a line under the bar for where the loop is.

**Position** (**Settings > Looper**):

- **After the effects** (default): records what you hear and plays it back after the chain. The loop follows the
  master knob.
- **Before the effects**: records your dry input and plays it into the chain, so the loop goes through the current
  preset. Change presets and the loop changes sound.

Other ways in: a Stomp footswitch set to **Looper: rec / play / dub** or **Looper: stop / play**; MIDI CC 60 to 63;
or, with **Footswitches > Looper: Footswitch cycle** (or **Both**), Looper mode in the tap-both cycle.

In the tuner, a loop after the effects keeps playing; a loop before the effects is silent.

## Drums

A drum machine with synthesised kick, snare, hi-hats and rim, mixed into the outputs.

**Getting to it.** Press **Delay + Reverb** together: the **Drums** page opens. Press them again there (or press the
knob on the card) to start or stop. The page shows the pattern as a grid with the step playing lit. Rows:
**Pattern**, **Tempo**, **Level**, **Tempo follows tap**. You can also start and stop the drums from the **Drums** row
in **Settings > Drums**.

**Patterns:** Metronome, Rock (default), Rock 16ths, Pop, Half-time, Funk, Disco, Hip-hop, Metal, Shuffle, Blues 12/8,
Waltz, Country, Reggae, Bossa nova.

![The Drums page playing Rock](images/drums.png) ![Blues 12/8](images/drums-blues.png)

- **Tempo**: 40 to 240 BPM (default 100).
- **Level**: -24 to +6 dB (default -6 dB), times the master volume.
- **Tempo follows tap** (on by default): one tempo shared with tap tempo and MIDI clock. A tap changes the drum tempo;
  changing the drum tempo changes the tap tempo, and the Delays on Sync: Tempo follow it.

The drums are not recorded by the looper or into USB recording, and they are muted in the tuner. While they play,
the status bar shows the tempo and a dot on each beat (green on the first beat of the bar).
