# Your own amp models and IRs

The pedal has 100 amp slots for NAM models and 100 cab slots for IRs. You fill them from a computer with
[Open Stomp Manager](https://open-stomp.dev/manager/open-stomp), over USB or Bluetooth: it imports `.nam` model files
and WAV impulse responses, converts them for the pedal and saves them into free slots. Both Amps in a chain (and both Cabs) pick from the
same slots.

## Which files work

- **NAM models: the A2 kind.** The pedal plays a model's **A2-Lite** version, the size its processor can run (about
  half of it). NAM's A2 files carry that version inside them, and the Manager picks it out. Older NAM files (the
  standard WaveNet sizes, LSTM) can't be converted: the Manager says so and leaves the slot as it was.
- **Cab IRs: any WAV.** The Manager takes the first channel, converts it to 48 kHz and keeps the first 85 ms (4096
  samples), longer than most cab IRs; it tells you when it had to shorten one. Silence at the start of an IR is
  trimmed off when it loads, so it adds no delay.

## Fitted filters

The Amp's **Fitted Filter** engine plays a lighter copy of the model, fitted to it on a computer. It is saved with the
model, in the same slot. Without it, the Amp has no Engine row and the pedal plays the model as it is (Native NAM A2
Lite). Saving another model into the slot makes the old fitted filter stop applying: it only plays with the model it
was made for.

[Open Stomp Manager](https://open-stomp.dev/manager/open-stomp) 0.12 or newer makes them, with the pedal on firmware
1.1.0 or newer and connected over USB. On its **Models & IRs** page, each amp slot shows **Fitted filter** when it has
one, otherwise **Make Fitted Filter**. **Make Fitted Filters** makes every missing one, one after another. The Amp on
the **Sound** page offers **Make Fitted Filter** too, for its model. The Manager reads the model from the pedal, plays
a test signal through a copy of the pedal's own NAM engine on the computer and fits the filter to that: 10 to 60 seconds per
model, depending on the computer. Then the Amp page on the pedal has the **Engine** row
([Amp](blocks.md#amp-nam-models)).

How close it gets depends on the model: close on clean and lightly driven ones, further off on high-gain ones. Try
both engines on your model.

From the command line instead (the firmware repository, the pedal over USB, `SLOT` the model's slot number; it needs
Python with numpy, scipy and PyTorch):

```sh
make -C firmware/harness                              # the firmware's engine, for the fit
python3 tools/namlight.py --slot SLOT light.oslt --check   # reads the model from the pedal
python3 tools/oslink.py light SLOT light.oslt
```

`oslink.py light` refuses a fitted filter made for another model than the one in the slot.

## Packs

A set of captures (one amp at several gain settings, or one cab with several mics) can be imported in one go and
shows on the pedal as one **Model** (or **IR**) with a **Variant** row. A slot named `Model | Variant` (with spaces
around the bar) is treated as a variant of that model; any other name is a model of its own.

On the pedal, the Amp page's **Model** and the Cab page's **IR** list each model once, in the order of their first
slot, without slot numbers or empty slots.

![The Cab page: an IR and its variant](images/cab-page.png)

A preset remembers which slot its model and IR are in. If you replace a slot, every preset that uses it plays the new
one. If its slot is empty now, the Amp or Cab plays another saved one.

With no model saved, the Amp's **Model** shows **None** and the Amp passes your signal through unchanged; the same
for the Cab with no IR. Picking an empty entry in a list says **Nothing saved there**.

**Trying a file without saving it.** A model or IR sent from a computer without a slot to save it in shows at the end
of its list as **USB: name** and plays at once. It stays only until power-off: save it into a slot before you save
presets that use it.
