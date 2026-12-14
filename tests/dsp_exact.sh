#!/usr/bin/env bash
# Bit-exact check for DSP cleanups: builds the chain (firmware/dsp, desktop) from a git revision and from the working
# tree, runs the same session through both (tests/dsp_exact.cpp) and compares every output byte. A refactor that is
# meant to change nothing must print IDENTICAL.
#
#   cd firmware && nix develop -c ../tests/dsp_exact.sh [REV]     (REV: what to compare with, default HEAD)
set -eu
REV=${1:-HEAD}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TP=$ROOT/firmware/third_party
CXX=${CXX:-g++}
CC=${CC:-gcc}
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

mkdir -p "$W/old" "$W/new/firmware"
git -C "$ROOT" archive "$REV" firmware/dsp firmware/sdk/os | tar -x -C "$W/old"
cp -r "$ROOT/firmware/dsp" "$ROOT/firmware/sdk" "$W/new/firmware/"

# the vendored libraries: the same for both
INC="-I$TP/CMSIS-DSP/Include -I$TP/CMSIS-DSP/PrivateInclude -I$TP/DaisySP/Source -I$TP/DaisySP/Source/Utility"
FLAGS="-O2 -D__GNUC_PYTHON__ $INC"
mkdir -p "$W/lib"
for f in arm_fir_interpolate_f32 arm_fir_interpolate_init_f32 arm_fir_decimate_f32 arm_fir_decimate_init_f32 \
         arm_biquad_cascade_df2T_f32 arm_biquad_cascade_df2T_init_f32; do
    $CC $FLAGS -c "$TP/CMSIS-DSP/Source/FilteringFunctions/$f.c" -o "$W/lib/$f.o"
done
$CXX $FLAGS -std=c++17 -c "$TP/DaisySP/Source/Utility/dcblock.cpp" -o "$W/lib/dcblock.o"

for v in old new; do
    D=$W/$v/firmware/dsp
    $CXX $FLAGS -std=c++17 -I"$D" "$ROOT/tests/dsp_exact.cpp" "$D/os_dsp.cpp" "$D/fx_host_builtin.cpp" "$D/nam_a2.cpp" \
        "$D/ir_conv.cpp" "$D/nam_light.cpp" "$W"/lib/*.o -lm -o "$W/$v/run" 2>"$W/$v/build.log" \
        || { cat "$W/$v/build.log"; exit 2; }
    (cd "$W/$v" && ./run)
done
if cmp -s "$W/old/out.bin" "$W/new/out.bin"; then
    echo "IDENTICAL ($(stat -c %s "$W/new/out.bin") bytes, $REV vs the working tree)"
else
    cmp "$W/old/out.bin" "$W/new/out.bin" | head -1
    echo "DIFFERENT: the chain's output changed against $REV"
    exit 1
fi
