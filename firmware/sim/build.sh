#!/bin/sh
# The browser build of the firmware (sim/sim.c says what it is). From firmware/:
#   nix shell nixpkgs#emscripten -c sh sim/build.sh [OUT]       (default OUT: build-sim)
# Writes OUT/pedal.js and OUT/pedal.wasm (an ES module: import createPedal from "./pedal.js").
set -e
cd "$(dirname "$0")/.."
OUT=${1:-build-sim}
mkdir -p "$OUT/obj"
. ./sim/version.sh
VER="-DFW_VERSION=\"$VERSION\" -DFW_VER_MAJOR=$MAJOR -DFW_VER_MINOR=$MINOR -DFW_VER_PATCH=$PATCH -DFW_BUILD=${BUILD}u"
DSPINC="-Idsp -Ithird_party/CMSIS-DSP/Include -Ithird_party/CMSIS-DSP/PrivateInclude -Ithird_party/DaisySP/Source -Ithird_party/DaisySP/Source/Utility"
# the firmware's own code, as for the pedal, but OS_SIM (include/rt.h: the registers are sim.c's)
FW="-O2 -DOS_SIM -Wno-unused-parameter -Wno-unknown-attributes -Iinclude -Idrivers -Idsp -Iusb -Iui -Ithird_party/tinyusb/src -Ithird_party/CMSIS-Core/Include $DSPINC"
# the DSP as the desktop harness builds it (harness/Makefile: CMSIS-DSP's portable C)
DSP="-O2 -D__GNUC_PYTHON__ -DARM_MATH_LOOPUNROLL -fno-math-errno -w $DSPINC"
CM=third_party/CMSIS-DSP/Source/FilteringFunctions
objs=""
cc() { o="$OUT/obj/$(basename "$2").o"; objs="$objs $o"; $1 -c "$2" -o "$o"; }
cc "emcc $FW $VER" sim/sim_main.c
for f in sim/sim.c ui/ui.c ui/tuner_ui.c drivers/lcd_text.c drivers/presets.c drivers/slots.c; do cc "emcc $FW $VER" $f; done
for f in dsp/looper.c dsp/drums.c $CM/arm_fir_interpolate_f32.c $CM/arm_fir_interpolate_init_f32.c $CM/arm_fir_decimate_f32.c \
         $CM/arm_fir_decimate_init_f32.c $CM/arm_biquad_cascade_df2T_f32.c $CM/arm_biquad_cascade_df2T_init_f32.c; do
    cc "emcc $DSP" $f
done
for f in dsp/os_dsp.cpp dsp/fx_host_builtin.cpp dsp/tuner.cpp dsp/nam_a2.cpp dsp/ir_conv.cpp dsp/nam_light.cpp third_party/DaisySP/Source/Utility/dcblock.cpp; do
    cc "em++ $DSP -std=c++17 -fno-exceptions -fno-rtti" $f
done
emcc $objs -O2 -o "$OUT/pedal.js" \
    -sASYNCIFY -sASYNCIFY_IGNORE_INDIRECT -sINVOKE_RUN=0 -sMODULARIZE -sEXPORT_ES6 -sEXPORT_NAME=createPedal \
    -sENVIRONMENT=web -sINITIAL_MEMORY=96MB -sSTACK_SIZE=1MB -sFILESYSTEM=0 \
    -sEXPORTED_FUNCTIONS=_main,_malloc,_sim_flash,_sim_start,_sim_fb,_sim_pin,_sim_turn,_sim_enc,_sim_quit,_sim_adc,_sim_lit,_sim_lit_reset,_sim_lit_ticks,_sim_send,_sim_out,_sim_out_clear,_sim_pause \
    -sEXPORTED_RUNTIME_METHODS=callMain,ccall,HEAPU8,HEAPU16,UTF8ToString
ls -l "$OUT/pedal.js" "$OUT/pedal.wasm"
