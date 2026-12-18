# The Home screen

Home is where the pedal starts, and where HOME brings you back to. It shows the preset you're playing, big enough to
read from the floor, with its chain as a row of small squares. One press opens the chain itself.

![The Performance Home](images/home-performance.png)

## The Performance Home

From top to bottom:

- **Status bar**: DSP load, battery and the rest (see below). On the Tiny Stomp, the menu at the top left.
- **The gear** (the Preset page) and the **scene boxes**, top right (with **Settings > Appearance > Scenes on Home:
  When the preset has them**, the scene boxes show only once the preset has scenes). On the Tiny Stomp, a wrench
  (Settings) and a floppy disk (Save) at the top left.
- **The preset**: its number, then its name as large as it fits (an orange **\*** after it with unsaved changes).
- **The scene** in use, and the preset's own volume when it isn't 0 dB.
- **The chain strip**: one square per block, in signal order, in the block's colour while it is on and dark with an
  outline while it is off. A Split shows as two rows that part and meet again; while the Split is off, its rows are
  dark and the line goes straight past them.

  ![A Split chain on the strip](images/home-performance-split.png)
- **Footswitch bar**: as on the chain view below.

**The knob** starts hidden: turning it steps through the presets, showing each one, and loads the one you stop on
(after about 0.3 s, or at once if you press); **Settings > Knob and Buttons > Turning on Home Loads: Each One** loads
every preset you pass instead. Press it to show
the outline, on the preset name first. Turning left moves it up to the scene boxes, then the gear (on the Tiny Stomp then
the floppy disk, the wrench and the menu icon); turning right moves it down to the chain strip. Press to open what is outlined:

| Outlined | Press |
|---|---|
| Preset name | Opens the **Presets** list. |
| Gear | Opens the **Preset** page. |
| Scene boxes | Turn to switch scenes; press or HOME when done. |
| Chain strip | Opens the **chain view** (below). |
| Floppy disk (Tiny Stomp) | Opens the save list. |
| Wrench (Tiny Stomp) | Opens **Settings**. |
| Menu icon (Tiny Stomp) | Opens the **menu**. |

![The knob on the chain strip](images/home-performance-chain.png)

HOME hides the outline again, and so does loading another preset (with the knob, a footswitch or MIDI). With the
outline hidden, HOME opens the chain view, so HOME switches between the two. MIDI **CC 70** (value 64 or more) does
the same as HOME, for a footswitch on a MIDI controller.

**Back from the chain view**: HOME goes back one step: from a block's page to the chain view, from the chain view to
the Performance Home. On the Tiny Stomp the chain view's top-left button is **Back** (in place
of the menu), and holding the knob also goes back.

To have the chain as Home, as before, set **Settings > Appearance > Home Screen** to **Chain**.

## The chain view

![The chain view: a Free chain with two OD/FX and two Delays](images/home.png)

From top to bottom:

- **Status bar**: the preset number (on other pages, its name too; **No preset** when none is loaded). A preset with
  unsaved changes shows an orange **\*** after its name. On the right: on a full Dual Stomp, or a Tiny Stomp with an expression
  pedal in its Exp / Ctrl jack, what that pedal does (**VOL**, **WAH**, **EXP**, or **EXP 1** to **EXP 4**, its state,
  when it has states), **DSP** load in percent (red from 90 %), the drum tempo with a dot on
  each beat while the drums play, a USB symbol while a computer is connected, a Bluetooth logo while a Bluetooth
  MIDI device (or Open Stomp Manager) is connected over Bluetooth, a bolt while charging, and the battery (its percentage turns red at 10 % or less when not
  charging). **Settings > Appearance** chooses what shows.
- **Preset name** in large letters. To its right, a **gear** that opens the Preset page. When the preset's own
  volume (**Mixer > This preset**) is not 0 dB, it shows small after the name, for example **-3 dB**.
- **Scene boxes** **1 2 3 4**, the current scene filled.
- **The chain**: one tile per block, in signal order, joined by arrows. Each tile shows the block's icon and
  colour (a copy's number, as **Delay 2**, in a small badge; **Settings > Appearance > Tile Labels: Names** shows
  names instead) and, by default, its main setting (OD/FX type, amp model, IR, delay time, and so on; the EQ tile draws its
  curve). A block that is off is dimmed and shows **Off**.
- **Footswitch bar**: what each footswitch does now (for example the preset it will load), with the mode
  (**PRESETS**, **SCENES**, **STOMP**, or the looper state) in the middle. Messages appear here too.

## Free and Fixed chains

Each preset has its own chain, and you choose how it is built:

- **Free**: you build it. Start from an empty chain and add up to 12 blocks, in any order: the Wah, a Gate; up to 2
  Amps and 2 Cabs; up to 3 OD/FX, 3 EQ, 3 Mod and 3 Delay; up to 2 Reverb. Two drives before the amp, an EQ after it, or a delay
  before the reverb and another after it: all fine. With more than one of a kind, they are named **Delay 1**,
  **Delay 2**, and so on. Each preset has only the blocks it uses.
- **Fixed**: the classic layout. The eight blocks (Gate, OD/FX, Amp, Cab, EQ, Mod, Delay, Reverb) plus the **Wah**
  first (see [Wah](blocks.md#wah)) are always there, each on or off. You can still change their order.

The preset above is a Free chain of eleven blocks; this one is Fixed:

![A Fixed chain: the Wah and the eight](images/home-fixed.png) ![A Free chain of six blocks](images/home-free-6.png)

A new preset asks which kind you want. To change it later, use the **Chain** row on the Preset page (the gear):

- Fixed to Free keeps the blocks that were on, in their order (**Free chain: the blocks that were on**).
- Free to Fixed brings back all eight (the ones that were missing come back off) and removes the extra copies
  (**Fixed chain (copies removed)**).

The chain (which blocks, their order, Fixed or Free) belongs to the preset, not to a scene.

## Moving around the chain view

Turn the edit knob to move through, in order: the preset name, the gear, the scene boxes, then the blocks. Press to
open what is selected:

| Selected | Press |
|---|---|
| Preset name | Opens the **Presets** list. |
| Gear | Opens the **Preset** page. |
| Scene boxes | Turn to switch scenes (they switch as you turn); press or HOME when done. |
| A block | Opens its page. |
| **+** | Adds a block (Free chain only). |

![A block selected on Home](images/home-block-selected.png)

## A block's page

The top card shows the block's name, its type, model or IR, and an **On** / **Off** pill. Press the knob on the card
to switch the block on or off. Below are its controls:

- **Dials**: the controls you turn (gain, tone, mix, time...) sit in one line of dials under the card, each with its
  value and name. Turning the knob from the card goes along the dials first, then down the rows. Press a dial to edit
  it, turn to change it, press again when done. Fast turns move further (**Fast Turning** in Settings > Knob and
  Buttons). Press a dial twice quickly to set it back to its default (**Double Press Resets** in Settings > Knob
  and Buttons). A control either side of zero (pan, a boost or cut) lights its ring from the middle. The line under the
  dials shows the full name and value of the one the knob is on (or was last on). A block with too many to fit in
  one line (the EQs) keeps its sliders.
- The dials stay in place; the rows below them scroll. **Settings > Appearance > Dial Position: Bottom** puts the
  dials at the bottom of the screen (the knob then goes down the rows first), and **Block Controls: Sliders** shows
  every control as a row with a slider, as before.
- A list row (type, model, IR, preset): a press opens it as a list; turn and press to pick, HOME to cancel. Holding
  the knob on the row edits it in place instead. (**Settings > Knob and Buttons > List Settings** swaps press and hold.)

![The OD/FX page](images/odfx-page.png) ![Editing the drive](images/odfx-editing.png)

![The Amp page, its dials at the bottom](images/amp-page-dials-bottom.png) ![Block Controls: Sliders](images/amp-page-sliders.png)

HOME goes back to Home. Each type keeps its own settings: switching Mod from Chorus to Phaser and back returns your
Chorus settings. Type changes and block switching fade smoothly, without clicks. When you switch Delay or Reverb off,
the echoes and tail ring out.

## Building a Free chain

**Adding a block.** An empty chain shows **+ Add a block**. Otherwise there is a small **+** before the
first tile (adds at the start) and one after the last tile (adds at the end). Select it, press, and pick a kind from
the list. The list shows what is already used, for example **Delay (2 of 3)** or **Gate (in the chain)**. Last come
the **Wah** and the [Split](#split-two-rows-side-by-side) (one each per chain). A new block
comes in switched on.

![An empty Free chain](images/home-free-empty.png) ![Adding a block](images/add-block-list.png)

The pedal says **Delay 2 added** (and so on). When a block can't be added it says why: **The chain is full (12
blocks)**, **Gate: only one in a chain**, **Delay: 3 already**, **Row A is full (4 blocks)**, **Gate: not in a Split's
rows**. In a Fixed chain the **+** isn't there (**A fixed chain has every block**).

**Removing a block.** The last row of its page is **Remove from chain** (**Delay 2 removed**). **Clear the chain** on
the Preset page empties the whole chain (**The chain is empty: Home > + Add**); in a Fixed chain it says **Make the
chain free first**.

**Moving a block (both kinds).** In the chain view (or on Home with **Home Screen: Chain**), select the block and hold the edit knob (0.5 s by default). Turn to move it
along the chain, press to put it down. HOME puts it back where it was. **Settings > Knob and Buttons > Hold to Move a Block** sets
the hold time, or **Off**.

![Moving the Amp along the chain](images/home-moving.png)

**Copies.** In a Free chain an extra copy (for example **Delay 2**) works like the first one, with one difference:
it keeps only its current type's settings. When you change a copy's type, its controls start from that type's
defaults. A module button opens the first block of its kind in the chain; each further press opens the next one.

**Tiles.** The fewer the blocks, the bigger the tiles: up to 4 blocks in a 2 x 2 grid with two lines of detail, up to
6 in 3 x 2, up to 8 in 4 x 2, a Fixed chain with the Wah in 5 x 2, more in 4 x 3.

**Settings > Appearance > Chain Tiles Show** picks what a tile shows.

## Split: two rows side by side

A **Split** (Free chains, one per chain, from **+ Add a block**) sends the signal down two rows at once, **A** and
**B**, then mixes them back together. That mixing point is the Split's own Merge. Each row has up to four blocks; any
block but the Gate can go in a row. The Split can sit anywhere in the chain: before the Amp for two drives in
parallel, after the Cab for two delays, one on each side, or at the start with an Amp and a Cab in each row for two
amps side by side.

On Home the Split is one tile; it shows how many blocks each row holds. Press it to open the **Split view**: row A's
blocks above, row B's below, each row with its own **+**. The arrow on the left (or HOME) goes back to Home.

![The Split on Home](images/home-split-tile.png) ![The Split view: row A above, row B below](images/home-split-view.png)

**Its page.** Select **Split** at the top of the Split view and press. Its card switches it on and off (off, the
signal passes by both rows). **Level A** and **Level B** (-60 to +12 dB) and **Pan A** and **Pan B** (L 100 to R 100)
mix the rows. By default row A is hard left and row B hard right: with the output set to Stereo (**Settings > Sound >
Output**), each row is one side. Set both pans to C for a mono mix of the two. With a Mono output the two sides
are added together.

![The Split's page](images/split-page.png) ![A block's Path row](images/split-path-row.png)

**Putting blocks in a row.** Use a row's **+**, or set a block's **Path** row (on its page, while the chain has a
Split) to **Row A** or **Row B**. **Main** takes it back out, to just after the Split's rows. In the Split view, hold
a block to move it: turning past the end of row A carries it into row B, and back.

**Stereo or Mono, per block.** With a Stereo output, an effect that plays in stereo (Mod, Delay, Reverb, and OD/FX
modules that do) has an **Output** row: **Stereo** or **Mono**. Mono plays that block in mono, for example a
reverb in one row that should stay on its own side.

The rows, the Path and the Output rows belong to the preset, not to a scene. Scenes can switch the Split on and off
and change its levels and pans.

## Level meters

Switch on **Settings > Appearance > Level Meters** (or the last row of the [Mixer](settings.md#mixer)) to see the
levels while you play. The bars go from -48 dBFS (empty) to 0 dBFS (full): green, yellow from -12 dBFS, red from
-3 dBFS. They rise at once and fall slowly; a thin mark holds the highest level for a second.

- **Home**: two slim bars at the right of each tile, the block's input then its output (dimmed when the block is
  off: the signal passes through). A bar across under the preset name shows the chain's output, with the preset's
  volume, before the master knob.
- **A block's page**: **In** and **Out** in the top card.
- **The Mixer**: a meter under each fader.

![Home with the level meters](images/home-meters.png) ![A block's In and Out](images/block-meters.png)

All the meters are before the master knob, so they show what the pedal makes, not how loud the outputs are set.
Measuring costs a little DSP time (about 1 %); with the meters off, nothing is measured.
