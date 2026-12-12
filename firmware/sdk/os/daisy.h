/* DaisySP (Electrosmith's DSP library, MIT: third_party/DaisySP) in an Open Stomp effect.
 *
 *   #include "os/osfx.h"
 *   #include "os/daisy.h"
 *
 *   struct MyWah : os::Effect<MyWah> {
 *       ...knobs...
 *       daisysp::Autowah wah;                          // DaisySP parts are members, like os:: ones
 *       void init(os::Host &) { wah.Init(fs()); }      // Init(sample rate) in init()
 *       void knobs_changed() { wah.SetWah(amount); }   // setters when a knob moves
 *       float sample(float x) { return wah.Process(x); }
 *   };
 *
 * Mix freely with os:: parts. What differs from os:: parts:
 *   - DaisySP uses the C maths library (sinf, powf, ...): a module links in what it uses (tools/osfx.py build
 *     reports the size), and those calls are slower than os:: maths. Keep them out of per-sample code where you can.
 *   - DaisySP's DelayLine<float, N> holds its buffer inside the effect: N floats of the module's RAM, whether used
 *     or not. os::Ring takes only what init() asks for.
 *   - DaisySP's parts don't glide their settings: turn knobs into settings in knobs_changed() (os::Knob glides).
 * Porting an effect written for a Daisy pedal (Petal, Terrarium, ...): its AudioCallback's loop body becomes
 * sample() or run(); hw.knob[i] / its parameters become os::Knob members; Init(sample_rate) calls go in init();
 * footswitches and LEDs go: the pedal switches the block on and off (with fades and tails) itself. */
#pragma once
#pragma GCC diagnostic push                            /* (DaisySP's own code isn't held to the SDK's rules) */
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wignored-qualifiers"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "daisysp.h"
#pragma GCC diagnostic pop
