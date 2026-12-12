#!/usr/bin/env python3
"""The module sandbox (firmware/drivers/modfx.c) on a real Cortex-M7 model: QEMU's mps2-an500, with the pedal's MPU
layout and interrupt priorities (firmware/harness/qemu_modfx/main.c).

Builds the modules (two effects, and three that misbehave on purpose: tests/data/modfx), runs the test firmware,
and checks what it reports:
  - good modules, started from the main loop and run by the DSP interrupt, give exactly the output the same file
    gives in tools/osfx.py's emulator (also when started while the DSP keeps interrupting);
  - every crime (writing the firmware's memory, looping forever, undefined instructions, peripherals, a stack in
    the firmware's memory, NaN, calling firmware code, masking interrupts, writing its own code or past its RAM)
    switches that module off for the right reason, and nothing else is touched;
  - a stuck init() is stopped at its limit with the DSP running meanwhile; damaged files are refused.
Run from the repository's top, in firmware/'s nix shell (needs qemu-system-arm)."""
import os, re, shutil, struct, subprocess, sys, tempfile
import numpy as np

TOP = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
FW = os.path.join(TOP, "firmware")
sys.path.insert(0, os.path.join(TOP, "tools"))
import osfx  # noqa: E402

QEMU = shutil.which("qemu-system-arm")
if not QEMU:
    sys.exit("modfx_check: qemu-system-arm not found")


def noise(nblocks):
    rs, out = 1, np.zeros(nblocks * 32, np.float32)
    for i in range(out.size):
        rs = (rs * 1664525 + 1013904223) & 0xFFFFFFFF
        s = rs - (1 << 32) if rs & 0x80000000 else rs
        out[i] = np.float32(s >> 9) * np.float32(1.0 / 8388608.0)
    return out


def fnv(blocks):
    h = 2166136261
    for b in blocks:
        for c in b.astype("<f4").tobytes():
            h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h


KEEP = sys.argv[sys.argv.index("--keep") + 1] if "--keep" in sys.argv else None   # (debugging: keep the files there)


def step(msg):
    print(f"  ... {msg}", file=sys.stderr, flush=True)


with tempfile.TemporaryDirectory() as tmp:
    t = KEEP or tmp
    os.makedirs(t, exist_ok=True)
    step("building the modules")
    mods = [("chorus", os.path.join(FW, "sdk/effects/chorus.h"), False),
            ("rodent", os.path.join(FW, "sdk/effects/rodent.h"), False),
            ("crimes", os.path.join(TOP, "tests/data/modfx/crimes.h"), False),
            ("stuck", os.path.join(TOP, "tests/data/modfx/stuck_init.h"), True),
            ("write", os.path.join(TOP, "tests/data/modfx/write_init.h"), True),
            ("wah", os.path.join(FW, "sdk/effects/auto_wah.h"), False)]       # (DaisySP: the C maths library, doubles)
    files = []
    for name, h, unchecked in mods:
        out = os.path.join(t, name + ".osfx")
        r = subprocess.run([sys.executable, "-I", os.path.join(TOP, "tools/osfx.py"), "build", h, "-o", out]
                           + (["--unchecked"] if unchecked else []), capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"modfx_check: building {name}: {r.stdout}{r.stderr}")
        files.append(open(out, "rb").read())
    pack = bytearray(struct.pack("<I", len(files)))
    off = 4 + 8 * len(files)
    for f in files:
        pack += struct.pack("<II", off, len(f))
        off += (len(f) + 7) & ~7
    for f in files:
        pack += f + bytes(((len(f) + 7) & ~7) - len(f))
    open(os.path.join(t, "pack.bin"), "wb").write(pack)

    want = {}
    step("the reference outputs (emulator)")
    x = noise(64)
    for name, f in (("chorus", files[0]), ("rodent", files[1]), ("wah", files[5])):
        _, _, h, _ = osfx.load(f, osfx.MOD_CODE, osfx.MOD_RAM)
        nk = f[53]                                        # (struct osfx_header: nknobs)
        defaults = [struct.unpack_from("<f", f, 128 + 32 * i + 24)[0] for i in range(nk)]
        outs = []
        osfx.try_module(f, blocks=64, knobs=defaults, x=x, outputs=outs)
        want[name] = fnv(outs)

    step("the test firmware, then QEMU")
    cflags = osfx.make_var("CFLAGS").split()
    elf = os.path.join(t, "qemu_modfx.elf")
    q = os.path.join(FW, "harness/qemu_modfx")
    r = subprocess.run(["arm-none-eabi-gcc", *cflags, "-T", os.path.join(q, "qemu.ld"), os.path.join(q, "main.c"),
                        "drivers/modfx.c", "apps/common/mini_libc.c", "-lgcc", "-Wl,--no-warn-rwx-segments", "-o", elf],
                       cwd=FW, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"modfx_check: building the test firmware:\n{r.stderr}")
    try:
        r = subprocess.run([QEMU, "-M", "mps2-an500", "-nographic", "-monitor", "none", "-serial", "stdio",
                            "-semihosting-config", "enable=on,target=native", "-icount", "shift=0,align=off,sleep=off",
                            "-kernel", elf, "-device", f"loader,file={os.path.join(t, 'pack.bin')},addr=0x60800000,force-raw=on"],
                           capture_output=True, text=True, timeout=180)
        out = r.stdout + r.stderr
    except subprocess.TimeoutExpired as ex:
        out = (ex.stdout or b"").decode(errors="replace") + "\n(timed out)"

print(out.rstrip())
fails = out.count("FAIL") + ("all ok" not in out)
for name in ("chorus", "rodent", "wah"):
    got = re.findall(rf"hash {name} 64 0x([0-9a-f]+)", out)
    ok = bool(got) and all(int(g, 16) == want[name] for g in got)
    print(f"{'ok  ' if ok else 'FAIL'} {name}: the pedal's output = the emulator's ({len(got)} runs)  0x{want[name]:08x}")
    fails += not ok
print("all ok" if not fails else "FAILED")
sys.exit(1 if fails else 0)
