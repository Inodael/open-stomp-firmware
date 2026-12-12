# DSP load and overloads

Why a preset can drop out for a moment, and the settings that deal with it.

The pedal's processor has a fixed amount of time to work on each slice of sound. **DSP** in the status bar shows how
much of it the current preset uses; **Info** shows the highest so far. It turns red from 90 %.

If a preset needs more than 100 %, the sound falls behind: that is an **overload**. The pedal then mutes for about
50 ms, catches up and fades back in. You hear a short dropout.

The heaviest block by far is the **Amp** (NAM model): about half of the processor (about 14 % as a **Fitted Filter**). The
**Cab** comes next (about a fifth at full length, less when shorter), then the OD/FX drive and fuzz types and the reverbs (Hall and Shimmer more than Room or Spring). The
compressors, EQ, Mod, Delay and Gate cost little. Blocks that are off cost next to nothing. A copy in a Free chain
costs a little more than the first block of its kind; a second Reverb about twice as much.

Three settings decide what happens:

- **Overload protection** (Settings > Audio, on): after an overload, the pedal switches off the heaviest block that is
  on, in this order: Amp, Cab, Reverb, Mod, Delay, OD/FX, EQ, Gate (copies before the first of their kind). It shows
  **DSP overload: switched off** and the block. It does this at most once a second, so the load can settle. Off: the
  pedal only shows **DSP overload** and switches nothing off.
- **Overload guard** (Settings > Chain, on): before a block you switch on (or add) starts, the pedal estimates its
  cost. If the load would pass 92 %, the block stays off and the pedal says **Block: kept off, the DSP would be at
  N %**. Loading a preset is not guarded: a saved preset comes up as it was saved. Off: blocks always switch on.
- **Overload: wait after switch** (Settings > Chain, on): for 1.5 s after a preset change, an overload only mutes
  briefly (**DSP overload (preset change)**) and nothing is switched off, because a preset change can cause a short
  peak that is not a real problem. Off: overloads right after a preset change are handled like any other.

If a preset keeps overloading: set the Amp's **Engine** to **Fitted Filter** (about 14 % instead of about half), shorten the
Cab's **Length**, switch off or remove a block, or pick a lighter reverb type. The guard checks blocks you switch on,
not a change of Mode or Length.
