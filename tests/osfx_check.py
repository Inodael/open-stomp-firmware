#!/usr/bin/env python3
"""tools/osfx.py, end to end: every `new` template builds under the SDK's rules and plays; info reads the knobs;
compare finds a known answer (the Rodent example's own output, delayed and quieter) and --fit recovers the knobs
that made it; bench runs on the emulated processor; build 77: the file's id, author and version (format 2) and a
stereo effect's two sides; a bad id and a format 1 file refused. Run from the repository's top (tests/run_all.sh does)."""
import os, re, struct, subprocess, sys, tempfile, zlib
import numpy as np
import soundfile as sf

TOP = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
OSFX = [sys.executable, "-I", os.path.join(TOP, "tools/osfx.py")]
RODENT = os.path.join(TOP, "firmware/sdk/effects/rodent.h")
sys.path.insert(0, os.path.join(TOP, "tools"))
import osfx as tool  # noqa: E402
fails = 0


def check(ok, what, v=""):
    global fails
    fails += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {what:70s} {v}")


def osfx(*a, cwd=None):
    r = subprocess.run([*OSFX, *a], capture_output=True, text=True, cwd=cwd)
    if r.returncode:
        print(r.stdout + r.stderr)
    return r.returncode, r.stdout


with tempfile.TemporaryDirectory() as t:
    sr = 48000
    tt = np.arange(4 * sr) / sr
    env = np.exp(-(tt % 0.5) / 0.15)
    f = np.where((tt // 0.5) % 2 == 0, 82.4, 110.0)
    x = (0.4 * env * (np.sin(2 * np.pi * f * tt) + 0.5 * np.sin(4 * np.pi * f * tt))).astype(np.float32)
    plucks = os.path.join(t, "plucks.wav")
    sf.write(plucks, x, sr)

    for kind in ("drive", "mod", "delay", "reverb"):
        rc, _ = osfx("new", f"Test {kind}", "--kind", kind, cwd=t)
        h = os.path.join(t, f"test_{kind}.h")
        out = os.path.join(t, f"{kind}.wav")
        rc2, msg = osfx("run", h, plucks, out, "--tail", "1") if rc == 0 else (1, "")
        y = sf.read(out)[0] if rc2 == 0 else np.zeros(1)
        rms = 10 * np.log10(np.mean(y ** 2) + 1e-30)
        check(rc == 0 and rc2 == 0 and np.all(np.isfinite(y)) and rms > -40 and len(y) == 5 * sr,
              f"new --kind {kind}: builds, plays 4 s + a 1 s tail", f"{rms:.1f} dB")

    # build 77: format 2: the id, author, version; stereo (the reverb template)
    h, mod = os.path.join(t, "test_reverb.h"), os.path.join(t, "rev.osfx")
    rc, _ = osfx("build", h, "-o", mod)
    f = open(mod, "rb").read() if rc == 0 else b""
    hd = tool.load(f, 0x20000000, 0x20100000)[2] if f else {}
    check(rc == 0 and hd.get("id") == "me.test-reverb" and hd.get("author") == "me" and hd.get("version") == 1
          and hd.get("flags", 0) & tool.FLAG_STEREO, "build: the id, author, version and stereo in the file",
          f"{hd.get('id')} {tool.number(hd['id']):#x}" if hd else "")
    st = os.path.join(t, "st.wav")
    rc, _ = osfx("run", h, plucks, st)
    y = sf.read(st)[0] if rc == 0 else np.zeros((1, 1))
    rc2, _ = osfx("run", h, plucks, st, "--mono")
    ym = sf.read(st)[0] if rc2 == 0 else np.zeros((1, 1))
    check(rc == 0 and rc2 == 0 and y.ndim == 2 and y.shape[1] == 2 and np.max(np.abs(y[:, 0] - y[:, 1])) > 1e-3
          and ym.ndim == 1, "run: a stereo effect plays two sides (--mono: one)")
    bad = os.path.join(t, "bad.h")
    open(bad, "w").write(open(RODENT).read().replace('.id("sdk.rodent")', '.id("Bad Id")')
                         .replace('"../os/osfx.h"', '"' + os.path.join(TOP, "firmware/sdk/os/osfx.h") + '"'))
    r = subprocess.run([*OSFX, "build", bad, "-o", os.path.join(t, "bad.osfx")], capture_output=True, text=True)
    check(r.returncode != 0 and "id 'Bad Id'" in r.stderr + r.stdout, "build: a bad id refused")
    old = bytearray(f or bytes(tool.HDR_SIZE))
    struct.pack_into("<H", old, 4, 1)
    struct.pack_into("<I", old, 12, 0)
    struct.pack_into("<I", old, 12, zlib.crc32(old) & 0xFFFFFFFF)
    try:
        tool.load(bytes(old), 0x20000000, 0x20100000)
        msg = ""
    except ValueError as e:
        msg = str(e)
    check("format 1" in msg, "load: a format 1 file refused", msg)

    rc, out = osfx("info", RODENT)
    check(rc == 0 and re.search(r"Distortion\s+0 \.\. 1, default 0.5", out) is not None, "info: the Rodent's knobs")

    ref0, ref = os.path.join(t, "ref0.wav"), os.path.join(t, "ref.wav")
    osfx("run", RODENT, plucks, ref0, "distortion=0.7", "filter=0.3")
    y = sf.read(ref0, dtype="float32")[0]
    sf.write(ref, np.concatenate([np.zeros(37, np.float32), y]) * 10 ** (-3 / 20), sr)
    rc, out = osfx("compare", RODENT, plucks, ref, "distortion=0.7", "filter=0.3")
    m = re.search(r"difference ([-+\d.]+) dB.*?level: the recording is ([-+\d.]+) dB.*?timing: ([-+\d.]+) ms", out, re.S)
    ok = rc == 0 and m is not None
    check(ok and float(m.group(1)) < -60 and abs(float(m.group(2)) + 3) < 0.05 and abs(float(m.group(3)) - 37 / 48) < 0.01,
          "compare: the right knobs null; -3 dB and 0.77 ms found", m.group(1) if m else "")
    rc, out = osfx("compare", RODENT, plucks, ref, "--fit", "distortion", "filter")
    m = re.search(r"fit \(\d+ runs\): Distortion ([\d.]+), Filter ([\d.]+)", out)
    check(rc == 0 and m is not None and abs(float(m.group(1)) - 0.7) < 0.03 and abs(float(m.group(2)) - 0.3) < 0.03,
          "compare --fit: finds Distortion 0.7, Filter 0.3", m.group(0) if m else "")

    rc, out = osfx("bench", RODENT, "--seconds", "0.5")
    m = re.search(r"([\d,]+) instructions per 32-sample block", out)
    n = int(m.group(1).replace(",", "")) if m else 0
    check(rc == 0 and 10_000 < n < 80_000, "bench: the Rodent on the emulated processor", f"{n:,}")

print("all ok" if not fails else "FAILED")
sys.exit(1 if fails else 0)
