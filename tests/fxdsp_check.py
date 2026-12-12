#!/usr/bin/env python3
"""The pedal's DSP chain with every effect type a module, on a Cortex-M7 with a real MPU (QEMU's mps2-an500, set up
like the pedal: firmware/harness/qemu_fxdsp/main.c): a scripted session (every type of every block, on / off, knobs
moving, a free chain's extra instances, a preset change's cut) run once with the engines as modules from the pack
(drivers/fxmods.c, the sandbox) and once with the same engines compiled in (dsp/fx_host_builtin.cpp). They must
match sample for sample, every module must load and none may fail. Build 77: the same session again with the stereo
output (both sides: modules = built in), and Mono as it was before stereo, bit for bit (MONO_SHA256), its right side
the left.
Build 80: then one module hidden and shown again: only the slots playing it load again (the harness's reload_check).

Run from the repository's top, in firmware/'s nix shell (needs qemu-system-arm)."""
import hashlib, os, re, shutil, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FW = os.path.join(TOP, "firmware")
sys.path.insert(0, os.path.join(TOP, "tools"))
import osfx  # noqa: E402

QEMU = shutil.which("qemu-system-arm")
if not QEMU:
    sys.exit("fxdsp_check: qemu-system-arm not found")
OUT = os.path.abspath(os.path.join(FW, sys.argv[1] if len(sys.argv) > 1 else "build"))   # (the firmware build: its pack, libdsp.a)
# The mono session's output (out.f32) as of build 76, before stereo: Mono must not change. A change to an engine's sound
# or to the session changes it: then (and only then) update it.
MONO_SHA256 = "f5a720f9552c8dee51c906ab783c4abd04fb6ef6027222e0c989b4a02fd74b98"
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

step("the four test firmwares (modules, built in; mono, stereo), then QEMU")
run(["arm-none-eabi-g++", *cxxflags, "-c", "dsp/fx_host_builtin.cpp", "-o", f"{OUT}/fx_host_builtin.o"], "the built-in host")
elves = {}
for out in ("mono", "stereo"):
    st = ["-DSTEREO"] if out == "stereo" else []
    elves[("modules", out)] = f"{OUT}/fxdsp_modules_{out}.elf"
    elves[("built in", out)] = f"{OUT}/fxdsp_builtin_{out}.elf"
    run(["arm-none-eabi-gcc", *cflags, "-Idsp", *RAM, "-DMODULES", *st, os.path.join(q, "main.c"), "drivers/fxmods.c",
         "drivers/fxstore.c", "drivers/modfx.c", *link, "-o", elves[("modules", out)]], "the modules' test firmware")
    run(["arm-none-eabi-gcc", *cflags, "-Idsp", "-DBUILTIN", *st, os.path.join(q, "main.c"), f"{OUT}/fx_host_builtin.o",
         *link, "-o", elves[("built in", out)]], "the built-in test firmware")


def qemu(key):
    with tempfile.TemporaryDirectory() as t:
        try:
            r = subprocess.run([QEMU, "-M", "mps2-an500", "-nographic", "-monitor", "none", "-serial", "stdio",
                                "-semihosting-config", "enable=on,target=native",
                                "-icount", "shift=0,align=off,sleep=off", "-kernel", elves[key],
                                "-device", f"loader,file={OUT}/fxpack.bin,addr=0x60800000,force-raw=on"],
                               cwd=t, capture_output=True, text=True, timeout=900)
            log = r.stdout + r.stderr
        except subprocess.TimeoutExpired as ex:
            log = (ex.stdout or b"").decode(errors="replace") + "\n(timed out)"
        res = []
        for f in ("out.f32", "outr.f32"):
            p = os.path.join(t, f)
            res.append(open(p, "rb").read() if os.path.exists(p) else b"")
    return key, log, res


outs, logs = {}, {}
with ThreadPoolExecutor(4) as ex:
    for key, log, res in ex.map(qemu, list(elves)):
        logs[key], outs[key] = log, res
for key in elves:
    print(f"[{key[0]}, {key[1]}]\n{logs[key].rstrip()}")

fails = 0


def check(ok, what):
    global fails
    print(f"{'ok  ' if ok else 'FAIL'} {what}")
    fails += not ok


def floats(b):
    return struct.unpack(f"<{len(b) // 4}f", b)


def same(a, b, what):
    n = min(len(a), len(b)) // 4
    check(n > 0 and len(a) == len(b), f"{what}: both wrote the output ({len(a)}, {len(b)} bytes)")
    if not n:
        return
    fa, fb = floats(a[:4 * n]), floats(b[:4 * n])
    diff = [i for i in range(n) if fa[i] != fb[i] and not (fa[i] != fa[i] and fb[i] != fb[i])]
    check(not diff, f"{what}, sample for sample ({len(diff)} differ"
          + (f", first at {diff[0]} = block {diff[0] // 32}: {fa[diff[0]]} vs {fb[diff[0]]}" if diff else "") + ")")


for key in elves:
    check("done" in logs[key] and "CRASH" not in logs[key] and "FAIL" not in logs[key], f"{key[0]}, {key[1]}: ran to the end")
for out in ("mono", "stereo"):
    m = re.search(r"loads (\d+) fails (\d+)", logs[("modules", out)])
    check(bool(m) and int(m.group(1)) >= 29, f"modules, {out}: every type loaded ({m.group(1) if m else '?'} loads)")
    check(bool(m) and int(m.group(2)) == 0, f"modules, {out}: none failed ({m.group(2) if m else '?'})")
    r = re.search(r"reload ok \(([^)]*)\)", logs[("modules", out)])
    check(bool(r), f"modules, {out}: a module hidden and shown again reloads only its own slots ({r.group(1) if r else 'no'})")
    for side, i in (("left", 0), ("right", 1)):
        same(outs[("modules", out)][i], outs[("built in", out)][i], f"{out}, the {side}: modules = built in")
ml, mr = outs[("built in", "mono")]
sha = hashlib.sha256(ml).hexdigest()
check(sha == MONO_SHA256, f"mono: as before stereo, bit for bit (sha256 {sha[:16]}..., {len(ml)} bytes)")
check(ml == mr and len(ml) > 0, "mono: the right is the left")
if ml:
    check(max(abs(v) for v in floats(ml)) > 0.01, "there was sound")
sl, sr = (floats(b) for b in outs[("built in", "stereo")])
if sl and len(sl) == len(sr):
    w = max(abs(a - b) for a, b in zip(sl, sr))
    fin = all(v == v and abs(v) < 1.0 for v in sl + sr)
    check(w > 0.01, f"stereo: two sides (peak |L - R| {w:.3f})")
    check(fin, "stereo: finite, below 0 dBFS")
print("all ok" if not fails else "FAILED")
sys.exit(1 if fails else 0)
