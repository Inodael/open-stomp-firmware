# DSP load and overloads

Why a preset can drop out for a moment, and the settings that deal with it.

The pedal's processor has a fixed amount of time to work on each slice of sound. **DSP** in the status bar shows how
much of it the current preset uses; **Settings > Info and Reset > Info** shows the load, the highest so far and the number of overloads. It turns red
from 90 %. **Settings > DSP and Overloads > DSP Load in Top Bar** hides the figure.

If a preset needs more than 100 %, the sound falls behind: that is an **overload**. The pedal then mutes for about
50 ms, catches up and fades back in. You hear a short dropout.

The heaviest block by far is the **Amp** (NAM model): about half of the processor (about 14 % as a **Fitted Filter**). The
**Cab** comes next (about a fifth at full length, less when shorter), then the OD/FX drive, fuzz and boost types and the reverbs (Hall and Shimmer more than Room or Spring). The
compressors, EQ, Mod, Delay and Gate cost little. Blocks that are off cost next to nothing. A copy in a Free chain
costs a little more than the first block of its kind; a second Reverb about twice as much, a second Amp or Cab about
a third more than the first (it runs from slower memory), so two Amps on Native NAM A2 Lite don't fit.

These settings decide what happens:

- **Overload Protection** (Settings > DSP and Overloads, **Lighten first**): what the pedal does after an overload (on screen: Off, Lighten first, Switch blocks off).
  - **Lighten first**: first it makes the sound lighter to run without losing it. The Amp's **Engine** goes to
    **Fitted Filter** (Amp 2 first, if its model has one), then a Cab longer than 21 ms is set to **Length: 21 ms**
    (Cab 1 first). Only if
    that's not enough does it switch blocks off, as below. It shows **DSP overload: Amp to Fitted Filter**,
    **DSP overload: Cab length 21 ms** (**Amp 2**, **Cab 2** for the second ones) or **DSP overload: switched off**
    and the block.
  - **Switch blocks off** (as before): it switches off the heaviest block that is on, in this order: Amp,
    Cab, Reverb, Mod, Delay, OD/FX, EQ, Gate (copies before the first of their kind: Amp 2 before Amp 1, Cab 2 before Cab 1). The Wah and the Split are
    never switched off. It shows **DSP overload:
    switched off** and the block.
  - **Off**: the pedal only shows **DSP overload** and changes nothing; it keeps dropping out while the preset is too
    heavy.

  It acts at most every 250 ms, so the load can settle. **Act After** (Settings > DSP and Overloads, **At once**)
  makes it wait until overloads have gone on for 0.5, 1, 2 or 3 s: a short burst (a busy passage) then only drops out
  briefly and changes nothing, but a preset that keeps overloading drops out until then.
- **Overload Guard** (Settings > DSP and Overloads, on): before a block you switch on (or add) starts, the pedal estimates its
  cost. If the load would pass 92 %, the block stays off and the pedal says **Block: kept off, the DSP would be at
  N %**. Loading a preset is not guarded: a saved preset comes up as it was saved. Off: blocks always switch on.
  **Guard Limit** (Settings > DSP and Overloads, **92 %**) moves that line: 80 to 90 % keeps more headroom, 95 % lets heavier
  chains on but leaves little room before the pedal drops out.
- **Wait After Switch** (Settings > DSP and Overloads, on): the first overload within 1.5 s of a preset change
  (**Wait Length**, 0.5 to 3 s) only mutes briefly (**DSP overload (preset change)**) and changes nothing, because a
  preset change can cause a short peak that is not a real problem. A second one means the preset is too heavy, and Overload Protection acts at once.
  Off: every overload right after a preset change is handled like any other.
- **DSP Limit Warning** (Settings > DSP and Overloads, on): when the load stays above 92 % for 2 s (**Warn After**: 1 to
  10 s), the pedal shows **DSP near
  its limit** and the load. A little more (a block switched on, a busier passage) and it drops out. The warning comes
  once, and again after the load went below 85 % or another preset loaded.

Near 100 % the pedal can also run out of time for the screen and buttons while the sound keeps up. When they haven't
had a turn for half a second, the pedal treats that as an overload too (a short dropout, then Overload Protection).

If a preset keeps overloading: set the Amp's **Engine** to **Fitted Filter** (about 14 % instead of about half), shorten the
Cab's **Length**, switch off or remove a block, or pick a lighter reverb type. The guard checks blocks you switch on,
not a change of type, Engine or Length.
