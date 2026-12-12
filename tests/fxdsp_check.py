#!/usr/bin/env python3
"""The pedal's DSP chain with every effect type a module, on a Cortex-M7 with a real MPU (QEMU's mps2-an500, set up
like the pedal: firmware/harness/qemu_fxdsp/main.c): a scripted session (every type of every block, on / off, knobs
moving, a free chain's extra instances, a preset change's cut) run once with the engines as modules from the pack
(drivers/fxmods.c, the sandbox) and once with the same engines compiled in (dsp/fx_host_builtin.cpp). They must
match sample for sample, every module must load and none may fail.

Run from the repository's top, in firmware/'s nix shell (needs qemu-system-arm)."""
import os, re, shutil, struct, subprocess, sys, tempfile

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FW = os.path.join(TOP, "firmware")
sys.path.insert(0, os.path.join(TOP, "tools"))
import osfx  # noqa: E402

QEMU = shutil.which("qemu-system-arm")
if not QEMU:
    sys.exit("fxdsp_check: qemu-system-arm not found")
OUT = os.path.abspath(os.path.join(FW, sys.argv[1] if len(sys.argv) > 1 else "build"))   # (the firmware build: its pack, libdsp.a)
RAM = ["-DFXMODS_RAM_BASE=0x60400000u", "-DFXMODS_MPU_BASE=0x60000000u", "-DFXMODS_MPU_LOG2=23",
       "-DFXMODS_MPU_SRD=0x0Fu"]                       # (qemu.ld: 0x60400000..0x60800000)


def step(msg):
    print(f"--- {msg}", flush=True)


def run(cmd, what, **kw):
    r = subprocess.run(cmd, cwd=FW, capture_output=True, text=True, **kw)
    if r.returncode:
        sys.exit(f"fxdsp_check: {what}:\n{r.stdout}{r.stderr}")
    return r


step("the module pack and the pedal's DSP library")
env = {k: v for k, v in os.environ.items() if k not in ("CC", "CXX")}
run([sys.executable, "-I", os.path.join(TOP, "tools/fxmods.py"), OUT], "the module pack", env=env)
run(["make", "-s", f"OUT={OUT}", f"{OUT}/libdsp.a"], "libdsp.a")
cflags = osfx.make_var("CFLAGS").split()
cxxflags = osfx.make_var("CXXFLAGS").split()
q = os.path.join(FW, "harness/qemu_fxdsp")
link = ["-T", os.path.join(q, "qemu.ld"), "apps/common/mini_libc.c", f"{OUT}/libdsp.a", "-lm", "-lgcc",
        "-Wl,--gc-sections", "-Wl,--no-warn-rwx-segments"]

step("the two test firmwares, then QEMU")
run(["arm-none-eabi-g++", *cxxflags, "-c", "dsp/fx_host_builtin.cpp", "-o", f"{OUT}/fx_host_builtin.o"], "the built-in host")
elves = {"modules": f"{OUT}/fxdsp_modules.elf", "built in": f"{OUT}/fxdsp_builtin.elf"}
run(["arm-none-eabi-gcc", *cflags, "-Idsp", *RAM, "-DMODULES", os.path.join(q, "main.c"), "drivers/fxmods.c",
     "drivers/modfx.c", *link, "-o", elves["modules"]], "the modules' test firmware")
run(["arm-none-eabi-gcc", *cflags, "-Idsp", "-DBUILTIN", os.path.join(q, "main.c"), f"{OUT}/fx_host_builtin.o",
     *link, "-o", elves["built in"]], "the built-in test firmware")

outs, logs = {}, {}
for name, elf in elves.items():
    with tempfile.TemporaryDirectory() as t:
        try:
            r = subprocess.run([QEMU, "-M", "mps2-an500", "-nographic", "-monitor", "none", "-serial", "stdio",
                                "-semihosting-config", "enable=on,target=native",
                                "-icount", "shift=0,align=off,sleep=off", "-kernel", elf,
                                "-device", f"loader,file={OUT}/fxpack.bin,addr=0x60800000,force-raw=on"],
                               cwd=t, capture_output=True, text=True, timeout=900)
            logs[name] = r.stdout + r.stderr
        except subprocess.TimeoutExpired as ex:
            logs[name] = (ex.stdout or b"").decode(errors="replace") + "\n(timed out)"
        p = os.path.join(t, "out.f32")
        outs[name] = open(p, "rb").read() if os.path.exists(p) else b""
    print(f"[{name}]\n{logs[name].rstrip()}")

fails = 0


def check(ok, what):
    global fails
    print(f"{'ok  ' if ok else 'FAIL'} {what}")
    fails += not ok


for name in elves:
    check("done" in logs[name] and "CRASH" not in logs[name] and "FAIL" not in logs[name], f"{name}: ran to the end")
m = re.search(r"loads (\d+) fails (\d+)", logs["modules"])
check(bool(m) and int(m.group(1)) >= 29, f"modules: every type loaded ({m.group(1) if m else '?'} loads)")
check(bool(m) and int(m.group(2)) == 0, f"modules: none failed ({m.group(2) if m else '?'})")
a, b = outs["modules"], outs["built in"]
n = min(len(a), len(b)) // 4
check(n > 0 and len(a) == len(b), f"both wrote the output ({len(a)}, {len(b)} bytes)")
if n:
    fa, fb = struct.unpack(f"<{n}f", a[:4 * n]), struct.unpack(f"<{n}f", b[:4 * n])
    diff = [i for i in range(n) if fa[i] != fb[i] and not (fa[i] != fa[i] and fb[i] != fb[i])]
    peak = max(abs(v) for v in fb)
    check(not diff, f"modules = built in, sample for sample ({len(diff)} differ"
          + (f", first at {diff[0]} = block {diff[0] // 32}: {fa[diff[0]]} vs {fb[diff[0]]}" if diff else "") + ")")
    check(peak > 0.01, f"there was sound (peak {peak:.3f})")
print("all ok" if not fails else "FAILED")
sys.exit(1 if fails else 0)
