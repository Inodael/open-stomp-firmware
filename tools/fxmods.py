#!/usr/bin/env python3
"""The firmware's own effects as modules: every OD/FX, Mod, Delay and Reverb type (dsp/fx_engine.h) built as a module
(dsp/modules/engine.cpp, with the firmware's flags), checked in the emulator like `osfx.py build` checks a module (it
starts and plays touching nothing outside its own memory; its stack measured), and packed for the resource area:

    python3 -I tools/fxmods.py OUT          (from firmware/: make does this; OUT the build directory)

writes OUT/fxmods/<kind>-<type>.osfx, OUT/fxpack.bin and OUT/fxpack.S (which puts the pack in .res, symbol fxpack).

The pack (drivers/fxmods.c reads it): u32 magic "FXPK", u32 count, then count entries {u8 kind (fx_engine.h K_*),
u8 type, u16 0, u32 offset, u32 size}, then the module files, each at an offset that is a multiple of 8."""
import os, struct, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import osfx  # noqa: E402

FW = osfx.FW
K_OD, K_MOD, K_DLY, K_REV = 1, 5, 6, 7
TYPES = {
    K_OD: ["Drive", "Red Comp", "RS Comp", "Yellow Dist", "Boost RC", "Boost AC", "Red Drive", "Cruncher", "Face Fuzz",
           "ST Drive"],
    K_MOD: ["Chorus", "Vibrato", "Flanger", "Phaser", "Uni-Vibe", "Tremolo", "Rotary", "Env Filter", "Detune"],
    K_DLY: ["Digital Delay", "Analog Delay", "Tape Delay", "Mod Delay", "Reverse Delay"],
    K_REV: ["Room", "Hall", "Plate", "Spring", "Shimmer"],
}
KIND = {K_OD: ("Drive", "od"), K_MOD: ("Mod", "mod"), K_DLY: ("Delay", "dly"), K_REV: ("Reverb", "rev")}
# the knobs as the block gets them (os_dsp.h), with values the check plays them at
KNOBS = {
    K_OD: [("1", 0, 1, 0.5), ("2", 0, 1, 0.5), ("3", 0, 1, 0.5), ("4", 0, 1, 0.5)],
    K_MOD: [("1", 0, 10, 1.0), ("2", 0, 1, 0.5), ("3", 0, 1, 0.5), ("4", 0, 1, 0.5), ("5", 0, 1, 0.5)],
    K_DLY: [("Feedback", 0, 1, 0.4), ("Mix", 0, 1, 0.4), ("3", 0, 1, 0.5), ("4", 0, 1, 0.5), ("Time", 20, 2000, 300)],
    K_REV: [("1", 0, 1, 0.5), ("2", 0, 99, 20), ("3", 0, 1, 0.5), ("4", 0, 1, 0.3)],
}
SRC = [os.path.join(FW, "dsp", f) for f in ("modules/engine.cpp", "fx_engine.h", "fx_types.h", "od_fx.h", "os_fx.h",
                                            "os_math.h", "os4_fir.h", "eq_design.h")] + \
      [os.path.join(FW, "sdk/os/osfx_abi.h"), os.path.join(FW, "sdk/module/module.ld")]


def link(kind, t, d):
    cxxflags, dspflags = osfx.make_var("CXXFLAGS"), osfx.make_var("DSPFLAGS")
    elf = os.path.join(d, f"{KIND[kind][1]}{t}.elf")
    r = subprocess.run(["arm-none-eabi-g++", *cxxflags.split(), f"-DENG_KIND={kind}", f"-DENG_TYPE={t}", "-nostdlib",
                        "-Wl,-q", "-Wl,--gc-sections", "-T", os.path.join(FW, "sdk/module/module.ld"),
                        os.path.join(FW, "dsp/modules/engine.cpp"), *osfx.arm_objs(d, dspflags), "-lgcc", "-o", elf],
                       cwd=FW, capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stderr)
        osfx.die(f"building {TYPES[kind][t]} failed")
    return elf


def arenas():
    """each engine's arena (floats) and object size, from a host build of fx_engine.h"""
    import tempfile
    src = '#include "fx_engine.h"\n#include <cstdio>\n' + "int main() {\n" + "".join(
        f'    printf("{k} {t} %u %zu\\n", (unsigned)fxe::Pick<{k}, {t}>::E::ARENA, sizeof(fxe::Pick<{k}, {t}>::E));\n'
        for k in TYPES for t in range(len(TYPES[k]))) + "}\n"
    with tempfile.TemporaryDirectory() as tmp:
        c, exe = os.path.join(tmp, "a.cpp"), os.path.join(tmp, "a")
        open(c, "w").write(src)
        tp = os.path.join(FW, "third_party")
        r = subprocess.run([osfx.cxx()[0], "-std=c++17", "-D__GNUC_PYTHON__", "-I" + os.path.join(FW, "dsp"),
                            "-I" + os.path.join(tp, "CMSIS-DSP/Include"), "-I" + os.path.join(tp, "CMSIS-DSP/PrivateInclude"),
                            c, "-o", exe], capture_output=True, text=True)
        if r.returncode:
            sys.stderr.write(r.stderr)
            osfx.die("measuring the engines failed")
        out = subprocess.run([exe], capture_output=True, text=True).stdout
    res = {}
    for line in out.split("\n"):
        if line.strip():
            k, t, a, s = map(int, line.split())
            res[(k, t)] = (a, s)
    return res


def build_one(kind, t, arena_floats, cache):
    name = TYPES[kind][t]
    key = osfx.digest(*(open(f, "rb").read() for f in SRC), osfx.make_var("CXXFLAGS"), kind, t, arena_floats,
                      open(os.path.abspath(__file__), "rb").read(), open(os.path.join(FW, "../tools/osfx.py"), "rb").read())
    d = os.path.join(cache, f"fxmod-{key}")
    out = os.path.join(d, "module.osfx")
    if os.path.exists(out):
        return open(out, "rb").read(), open(os.path.join(d, "report")).read()
    os.makedirs(d, exist_ok=True)
    elf = link(kind, t, d)
    knobs = [dict(name=n, lo=float(lo), hi=float(hi), **{"def": float(df)}, unit="", log=False, labels=[])
             for n, lo, hi, df in KNOBS[kind]]
    inf = dict(name=name, kind=KIND[kind][0], knobs=knobs, memory=4 * arena_floats, ring_out=kind in (K_DLY, K_REV))
    defaults = [k["def"] for k in knobs]
    f = osfx.pack(elf, inf, 16 * 1024, 0)
    try:
        cost, used, peak, _, _ = osfx.try_module(f, blocks=48, knobs=defaults)
    except ValueError as ex:
        osfx.die(f"{name}: the module failed its check: {ex}")
    stack = max(1024, (used + 104 + 256 + 255) & ~255)       # (104: an interrupt's frame, stacked there)
    f = osfx.pack(elf, inf, stack, cost)
    try:
        osfx.try_module(f, blocks=8, knobs=defaults)
    except ValueError as ex:
        osfx.die(f"{name}: the module failed its check: {ex}")
    _, _, h, lay = osfx.load(f, osfx.MOD_CODE, osfx.MOD_RAM)
    rep = f"{name:16s} {len(f):6,} B  code {h['code_size']:6,}  RAM {lay['end'] - osfx.MOD_RAM:9,}  stack {stack:5,} " \
          f"(used {used:5,})  {cost:7,} instr/block"
    open(os.path.join(d, "report"), "w").write(rep)
    open(out, "wb").write(f)
    return f, rep


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = os.path.abspath(sys.argv[1])
    os.makedirs(os.path.join(out, "fxmods"), exist_ok=True)
    cache = os.path.join(out, "fxmods", ".cache")
    sizes = arenas()
    entries, blobs, reports = [], [], []
    for kind in TYPES:
        for t in range(len(TYPES[kind])):
            f, rep = build_one(kind, t, sizes[(kind, t)][0], cache)
            open(os.path.join(out, "fxmods", f"{KIND[kind][1]}-{t}.osfx"), "wb").write(f)
            entries.append((kind, t))
            blobs.append(f)
            reports.append(rep)
    off = 8 + 12 * len(entries)
    off = (off + 7) & ~7
    head, body = struct.pack("<II", 0x4B505846, len(entries)), b""
    for (kind, t), f in zip(entries, blobs):
        head += struct.pack("<BBHII", kind, t, 0, off + len(body), len(f))
        body += f + bytes(((len(f) + 7) & ~7) - len(f))
    head += bytes(((len(head) + 7) & ~7) - len(head))
    pack = head + body
    open(os.path.join(out, "fxpack.bin"), "wb").write(pack)
    open(os.path.join(out, "fxpack.S"), "w").write(
        '/* tools/fxmods.py: the effect modules, in the resource area (drivers/fxmods.c) */\n'
        '    .section .res.fxpack,"a"\n    .balign 8\n    .global fxpack\n    .type fxpack, %object\nfxpack:\n'
        f'    .incbin "{os.path.join(out, "fxpack.bin")}"\n    .size fxpack, . - fxpack\n')
    open(os.path.join(out, "fxmods", "report.txt"), "w").write("\n".join(reports) + f"\npack {len(pack):,} bytes\n")
    print("\n".join(reports))
    print(f"fxmods: {len(entries)} modules, pack {len(pack):,} bytes")


if __name__ == "__main__":
    main()
