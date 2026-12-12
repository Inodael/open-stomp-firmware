#!/usr/bin/env python3
"""osfx: write, hear and measure Open Stomp effects (firmware/sdk) on a computer.

    osfx.py new "Fuzz Box" [--kind drive|mod|delay|reverb] [--author NAME] [-o fuzz_box.h]   a new effect to start from
    osfx.py info EFFECT.h                                  its knobs, kind, size and memory
    osfx.py run EFFECT.h IN.wav OUT.wav [Knob=value ...]   play a recording through it, as the pedal would
    osfx.py compare EFFECT.h IN.wav REF.wav [Knob=value ...] [--fit Knob ...]
                                                           how close it gets to REF (the real pedal recorded
                                                           playing IN); --fit searches those knobs for the closest
    osfx.py bench EFFECT.h [Knob=value ...]                its cost on the pedal's processor (in the emulator)
    osfx.py build EFFECT.h [-o EFFECT.osfx]                the module file the pedal loads (checked in the emulator)

Knobs: by name, case and spaces ignored ("pre-delay=20", "Mode=Vibrato" for a list knob); Name=a:b sweeps it from
a to b over the file (run). Others stay at their defaults. Recordings: 48 kHz (the pedal's rate), the first channel.
A stereo effect (Info .stereo()) plays the recording as a stereo block (run writes left and right; --mono: a mono
block, as with Settings > Audio > Output: Mono); compare always plays a mono block.
EFFECT.h holds one effect (one OS_EFFECT). Builds go to ~/.cache/osfx; bench needs the firmware's toolchain
(nix develop in firmware/)."""
import argparse, hashlib, json, os, re, struct, subprocess, sys, tempfile
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.normpath(os.path.join(HERE, "..", "firmware"))
SDK = os.path.join(FW, "sdk")
TP = os.path.join(FW, "third_party")
CMSIS_SRC = [os.path.join(TP, "CMSIS-DSP/Source/FilteringFunctions", f) for f in (
    "arm_fir_interpolate_f32.c", "arm_fir_interpolate_init_f32.c", "arm_fir_decimate_f32.c",
    "arm_fir_decimate_init_f32.c", "arm_biquad_cascade_df2T_f32.c", "arm_biquad_cascade_df2T_init_f32.c")]
DAISY = os.path.join(TP, "DaisySP/Source")
INC = ["-D__GNUC_PYTHON__", "-I" + SDK, "-I" + DAISY, "-I" + os.path.join(DAISY, "Utility"), "-I" + os.path.join(FW, "dsp"), "-I" + os.path.join(TP, "CMSIS-DSP/Include"),
       "-I" + os.path.join(TP, "CMSIS-DSP/PrivateInclude")]        # (the desktop's, as firmware/harness builds them)
CACHE = os.path.join(os.environ.get("XDG_CACHE_HOME", os.path.expanduser("~/.cache")), "osfx")
SR, BLOCK = 48000, 32
# the SDK's rules, as compiler errors where a compiler can tell: no exceptions or RTTI, and floats only
RULES = ["-std=c++17", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra", "-Werror=double-promotion"]
# the pedal's measured costs (firmware main.c ovl_cost) against emulator instructions for the same effects:
# 1,650 .. 3,750 instructions per 1 % of the DSP, typically 2,700 (tests/sdk_cost.py's bench, 2026-12-11)
INSTR_PER_PCT = (1650.0, 2700.0, 3750.0)


def die(msg):
    sys.exit(f"osfx: {msg}")


def effect_name(path):
    src = open(path).read()
    names = re.findall(r"^\s*OS_EFFECT\(\s*(\w+)\s*\)", src, re.M)
    if len(names) != 1:
        die(f"{path}: needs exactly one OS_EFFECT(Name) (found {len(names) or 'none'})")
    return names[0]


def digest(*parts):
    h = hashlib.sha1()
    for p in parts:
        h.update(p if isinstance(p, bytes) else str(p).encode())
    for d in ("os",):
        for f in sorted(os.listdir(os.path.join(SDK, d))):
            h.update(open(os.path.join(SDK, d, f), "rb").read())
    return h.hexdigest()[:16]


def sh(cmd, what, cwd=None):
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=cwd)
    if r.returncode:
        sys.stderr.write(r.stdout + r.stderr)
        die(f"{what} failed")
    return r.stdout


# ------------------------------------------------------------------------------------------------ the desktop build
DRIVER = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "os/osfx.h"
#include "os/slot.h"
#include EFFECT_PATH
#define OSFX_CAT(a, b) a##b
#define OSFX_D(n) OSFX_CAT(os_effect_, n)
static const os::Descriptor &D = OSFX_D(EFFECT_NAME);
static const char *kinds[] = {"Drive", "Mod", "Delay", "Reverb", "Other"};
static const char *units[] = {"", "%", "dB", "Hz", "ms", "cents", "semitones", "ratio", "list"};
static std::vector<float> arena(16u << 20);                    /* 64 MB: what it asks for is reported */
alignas(64) static unsigned char obj[1 << 20];

static void json_str(const char *s) { putchar('"'); for (; *s; s++) { if (*s == '"' || *s == '\\') putchar('\\'); putchar(*s); } putchar('"'); }
int main(int argc, char **argv)
{
    if (D.size > sizeof obj) { fprintf(stderr, "the effect is over 1 MB\n"); return 2; }
    if (argc >= 2 && !strcmp(argv[1], "info")) {
        os::Host h;
        h.fs = 48000; h.max_block = 32; h.mem = arena.data(); h.size = (uint32_t)arena.size();
        os::Instance *e = D.make(obj, h);
        printf("{\"name\": "); json_str(D.info->name);
        printf(", \"id\": "); if (D.info->id_) json_str(D.info->id_); else printf("null");
        printf(", \"author\": "); if (D.info->author_) json_str(D.info->author_); else printf("null");
        printf(", \"version\": %d, \"stereo\": %s", (int)D.info->version_, D.info->is_stereo() ? "true" : "false");
        printf(", \"kind\": \"%s\", \"ring_out\": %s, \"warm_ms\": %d, \"size\": %u, \"memory\": %u, \"ok\": %s, \"knobs\": [",
               kinds[(int)D.info->kind], D.info->tail == os::Tail::RingOut ? "true" : "false", D.info->warm_ms,
               (unsigned)D.size, (unsigned)(4 * h.used_floats()), e ? "true" : "false");
        int nk = e ? e->knob_count() : 0;
        for (int i = 0; i < nk; i++) {
            const os::Knob *k = e->knob(i);
            printf("%s{\"name\": ", i ? ", " : ""); json_str(k->name());
            printf(", \"lo\": %g, \"hi\": %g, \"def\": %g, \"unit\": \"%s\", \"log\": %s, \"labels\": [", (double)k->lo(), (double)k->hi(), (double)k->def(),
                   units[(int)k->unit()], k->taper() == os::Taper::Log ? "true" : "false");
            for (int j = 0; k->label(j); j++) { if (j) printf(", "); json_str(k->label(j)); }
            printf("]}");
        }
        printf("]}\n");
        return 0;
    }
    if (argc >= 7 && !strcmp(argv[1], "run")) {                /* run in.f32 out.f32 knobs.f32 on.u8 nk [chans] */
        FILE *fi = fopen(argv[2], "rb"), *fk = fopen(argv[4], "rb"), *fo = fopen(argv[5], "rb");
        int nk = atoi(argv[6]), chans = argc >= 8 ? atoi(argv[7]) : 1;
        if (!fi || !fk || !fo) { fprintf(stderr, "can't open the run's files\n"); return 2; }
        std::vector<float> x, kn;
        std::vector<unsigned char> on;
        float v;
        while (fread(&v, 4, 1, fi) == 1) x.push_back(v);
        while (fread(&v, 4, 1, fk) == 1) kn.push_back(v);
        kn.push_back(0.0f);                                    /* (no knobs: still a valid pointer) */
        int c;
        while ((c = fgetc(fo)) != EOF) on.push_back((unsigned char)c);
        size_t nb = x.size() / 32;
        if (kn.size() < nb * (size_t)nk || on.size() < nb) { fprintf(stderr, "short knob / switch files\n"); return 2; }
        os::Slot s;
        if (!s.start(D, obj, arena.data(), (uint32_t)arena.size(), 48000, 32)) { fprintf(stderr, "the effect didn't start (memory, or more than 8 knobs)\n"); return 3; }
        const float kc = 32.0f / (32.0f + 480.0f);             /* the pedal's control glide */
        float z[32] = {}, zr[32] = {};                         /* 0.1 s of silence first: switched on and */
        std::vector<float> xr(x);                              /* (stereo: the right side, from the same input) */
        for (int b = 0; b < 150; b++) s.process(z, chans == 2 ? zr : nullptr, 32, true, kn.data(), kc);   /* settled */
        for (size_t b = 0; b < nb; b++)
            s.process(&x[b * 32], chans == 2 ? &xr[b * 32] : nullptr, 32, on[b] != 0, &kn[b * nk], kc);
        FILE *fw = fopen(argv[3], "wb");
        fwrite(x.data(), 4, nb * 32, fw);                      /* (stereo: the left, then the right) */
        if (chans == 2) fwrite(xr.data(), 4, nb * 32, fw);
        fclose(fw);
        return 0;
    }
    fprintf(stderr, "usage: driver info | run in out knobs on nk\n");
    return 2;
}
'''


def cxx():
    return os.environ.get("CXX", "g++"), os.environ.get("CC", "gcc")


def host_cmsis():
    d = os.path.join(CACHE, "cmsis-host")
    os.makedirs(d, exist_ok=True)
    objs = []
    for src in CMSIS_SRC:
        o = os.path.join(d, os.path.basename(src)[:-2] + ".o")
        if not os.path.exists(o):
            sh([cxx()[1], "-O2", "-c", *INC, src, "-o", o], f"compiling {os.path.basename(src)}")
        objs.append(o)
    return objs


def daisy_lib(arm):
    """DaisySP (third_party/DaisySP, MIT), compiled once into a library: effects may use it (os/daisy.h)"""
    import glob
    srcs = sorted(glob.glob(os.path.join(DAISY, "**", "*.cpp"), recursive=True))
    flags = (make_var("DSPFLAGS").split() + ["-std=gnu++17", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics",
             "-fno-use-cxa-atexit"]) if arm else ["-O2", "-std=c++17", "-I" + DAISY, "-I" + os.path.join(DAISY, "Utility")]
    key = digest(*(open(f, "rb").read() for f in srcs), " ".join(flags), arm)
    d = os.path.join(CACHE, f"daisysp-{'arm' if arm else 'host'}-{key}")
    lib = os.path.join(d, "libdaisysp.a")
    if not os.path.exists(lib):
        os.makedirs(d, exist_ok=True)
        objs = []
        for f in srcs:
            o = os.path.join(d, os.path.relpath(f, DAISY).replace(os.sep, "_")[:-4] + ".o")
            sh(["arm-none-eabi-g++" if arm else cxx()[0], *flags, "-c", f, "-o", o], f"compiling DaisySP {os.path.basename(f)}",
               cwd=FW)
            objs.append(o)
        sh(["arm-none-eabi-ar" if arm else "ar", "rcs", lib, *objs], "the DaisySP library")
    return lib


def arm_cpu():
    """an emulated processor that runs what the pedal's does. Its Cortex-M7 model lacks double-precision floating
    point (the pedal's has it, and the C maths library uses it: DaisySP), so this is Unicorn's newest Arm core in
    Thumb mode with its FPU on: it runs every instruction the compiler makes for the pedal (M7, fpv5-d16)"""
    from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB
    import unicorn.arm_const as A
    mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB, cpu=A.UC_CPU_ARM_MAX)
    mu.reg_write(A.UC_ARM_REG_C1_C0_2, mu.reg_read(A.UC_ARM_REG_C1_C0_2) | (0xF << 20))   # CPACR: FPU on
    mu.reg_write(A.UC_ARM_REG_FPEXC, 1 << 30)
    return mu


def build_host(path):
    path = os.path.abspath(path)
    name = effect_name(path)
    key = digest(DRIVER, open(path, "rb").read(), path, cxx(), "daisysp")
    exe = os.path.join(CACHE, key, "driver")
    if os.path.exists(exe):
        return exe
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    src = os.path.join(os.path.dirname(exe), "driver.cpp")
    open(src, "w").write(DRIVER)
    sh([cxx()[0], "-O2", *RULES, f'-DEFFECT_PATH="{path}"', f"-DEFFECT_NAME={name}", *INC, src, *host_cmsis(),
        daisy_lib(False), "-lm",
        "-o", exe], f"building {os.path.basename(path)}")
    return exe


def info(path):
    out = sh([build_host(path), "info"], "info")
    return json.loads(out)


# ------------------------------------------------------------------------------------------------ knobs
def norm(s):
    return re.sub(r"[\s_\-]", "", s.lower())


def parse_knobs(inf, args):
    """Name=value or Name=a:b -> {index: (a, b)}"""
    by = {norm(k["name"]): i for i, k in enumerate(inf["knobs"])}
    out = {}
    for a in args:
        if "=" not in a:
            die(f"'{a}': knobs are Name=value")
        n, v = a.split("=", 1)
        if norm(n) not in by:
            die(f"no knob '{n}' (it has: {', '.join(k['name'] for k in inf['knobs'])})")
        i = by[norm(n)]
        k = inf["knobs"][i]

        def val(s):
            if k["labels"]:
                lab = [norm(x) for x in k["labels"]]
                if norm(s) in lab:
                    return float(lab.index(norm(s)))
            try:
                f = float(s.rstrip("%")) / (100.0 if s.endswith("%") else 1.0)
            except ValueError:
                die(f"{k['name']}: '{s}' is not a number" + (f" or one of {', '.join(k['labels'])}" if k["labels"] else ""))
            if not k["lo"] <= f <= k["hi"]:
                print(f"osfx: {k['name']} {f:g} is outside {k['lo']:g}..{k['hi']:g}: the pedal clamps it", file=sys.stderr)
            return f
        parts = v.split(":")
        out[i] = (val(parts[0]), val(parts[1]) if len(parts) > 1 else val(parts[0]))
    return out


def knob_frames(inf, set_, nb):
    nk = len(inf["knobs"])
    kn = np.zeros((nb, max(nk, 1)), np.float32)
    for i, k in enumerate(inf["knobs"]):
        a, b = set_.get(i, (k["def"], k["def"]))
        if a == b or nb < 2:
            kn[:, i] = a
        elif k["log"] and a > 0 and b > 0:
            kn[:, i] = np.exp(np.linspace(np.log(a), np.log(b), nb))
        else:
            kn[:, i] = np.linspace(a, b, nb)
    return kn[:, :nk] if nk else kn[:, :0]


def render(exe, inf, x, set_, on=None, chans=1):
    """the effect's output (chans 2: left and right, a stereo block; an array of 2 x len)"""
    nb = len(x) // BLOCK
    x = np.ascontiguousarray(x[:nb * BLOCK], np.float32)
    kn = knob_frames(inf, set_, nb)
    on = np.ones(nb, np.uint8) if on is None else on
    with tempfile.TemporaryDirectory() as t:
        fi, fo, fk, fs_ = (os.path.join(t, n) for n in ("in.f32", "out.f32", "k.f32", "on.u8"))
        x.tofile(fi); kn.astype(np.float32).tofile(fk); on.astype(np.uint8).tofile(fs_)
        r = subprocess.run([exe, "run", fi, fo, fk, fs_, str(len(inf["knobs"])), str(chans)], capture_output=True,
                           text=True)
        if r.returncode:
            die(r.stderr.strip() or "the run failed")
        y = np.fromfile(fo, np.float32)
        return y.reshape(2, -1) if chans == 2 else y


def read_wav(p):
    import soundfile as sf
    x, sr = sf.read(p, dtype="float32", always_2d=True)
    if sr != SR:
        die(f"{p}: {sr} Hz; the pedal runs at 48 kHz: resample it first (e.g. sox in.wav -r 48000 out.wav)")
    if x.shape[1] > 1:
        print(f"osfx: {os.path.basename(p)}: {x.shape[1]} channels, using the first", file=sys.stderr)
    return x[:, 0].copy()


def fmt_knobs(inf, set_):
    out = []
    for i, k in enumerate(inf["knobs"]):
        a, b = set_.get(i, (k["def"], k["def"]))
        unit = " " + k["unit"] if k["unit"] not in ("", "list") else ""
        sc = 100.0 if k["unit"] == "%" else 1.0
        f = (lambda v: k["labels"][int(round(v))]) if k["labels"] else (lambda v: f"{v * sc:.3g}{unit}")
        out.append(f"{k['name']} {f(a)}" + (f" -> {f(b)}" if a != b else ""))
    return ", ".join(out)


# ------------------------------------------------------------------------------------------------ commands
def cmd_info(a):
    inf = info(a.effect)
    print(f"{inf['name']} ({inf['kind']}{', stereo' if inf['stereo'] else ''}{', rings out' if inf['ring_out'] else ''})"
          f", id {inf['id'] or '(none: build needs one)'}, by {inf['author'] or '?'}, version {inf['version']}")
    if not inf["ok"]:
        print("  refused: it asks for more memory than the arena, or has more than 8 knobs")
    print(f"  object {inf['size']:,} bytes; memory it takes {inf['memory']:,} bytes"
          + (f"; warms up {inf['warm_ms']} ms after a restart" if inf["warm_ms"] else ""))
    for k in inf["knobs"]:
        if k["labels"]:
            print(f"  {k['name']:14s} {' / '.join(k['labels'])} (default {k['labels'][int(k['def'])]})")
        else:
            sc = 100.0 if k["unit"] == "%" else 1.0             # (percent knobs hold 0..1)
            u = f" {k['unit']}" if k["unit"] else ""
            print(f"  {k['name']:14s} {k['lo'] * sc:g} .. {k['hi'] * sc:g}{u}{' (log)' if k['log'] else ''}, default {k['def'] * sc:g}{u}")


def cmd_run(a):
    exe, inf = build_host(a.effect), info(a.effect)
    x = read_wav(a.input)
    if a.tail:
        x = np.concatenate([x, np.zeros(int(a.tail * SR), np.float32)])
    set_ = parse_knobs(inf, a.knobs)
    chans = 2 if inf["stereo"] and not a.mono else 1
    y = render(exe, inf, x, set_, chans=chans)
    import soundfile as sf
    sf.write(a.output, y.T if chans == 2 else y, SR, subtype="FLOAT")
    pk = float(np.max(np.abs(y))) if y.size else 0.0
    print(f"{a.output}: {y.shape[-1] / SR:.1f} s{', stereo' if chans == 2 else ''}, peak {20 * np.log10(pk + 1e-12):+.1f} dBFS"
          f" ({fmt_knobs(inf, set_)})")
    if not np.all(np.isfinite(y)):
        print("osfx: the output has NaN or infinity in it", file=sys.stderr)
        sys.exit(1)


def align(y, ref, max_lag):
    """the lag (ref later by lag samples) and gain that best fit y to ref"""
    n = 1 << int(np.ceil(np.log2(len(y) + len(ref))))
    c = np.fft.irfft(np.fft.rfft(ref, n) * np.conj(np.fft.rfft(y, n)), n)
    lags = np.r_[np.arange(0, max_lag + 1), np.arange(-max_lag, 0)]
    lag = int(lags[np.argmax(np.abs(c[lags]))])
    if lag >= 0:
        yy, rr = y[:len(y) - lag] if lag else y, ref[lag:]
    else:
        yy, rr = y[-lag:], ref[:len(ref) + lag]
    m = min(len(yy), len(rr))
    yy, rr = yy[:m], rr[:m]
    g = float(np.dot(yy, rr) / (np.dot(yy, yy) + 1e-20))
    return lag, g, yy, rr


def score(y, ref, skip):
    lag, g, yy, rr = align(y, ref, int(0.05 * SR))
    yy, rr = yy[skip:], rr[skip:]
    e = rr - g * yy
    null = 10 * np.log10((np.dot(e, e) + 1e-20) / (np.dot(rr, rr) + 1e-20))
    return null, lag, g, yy * g, rr


def bands(y, ref):
    n = 1 << 15
    def spec(v):
        segs = [v[i:i + n] * np.hanning(n) for i in range(0, len(v) - n, n // 2)] or [np.pad(v, (0, n - len(v))) * np.hanning(n)]
        return np.mean([np.abs(np.fft.rfft(s)) ** 2 for s in segs], axis=0)
    sy, sr_ = spec(y), spec(ref)
    f = np.fft.rfftfreq(n, 1 / SR)
    out, top = [], 0.0
    for c in (63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000):
        m = (f >= c / np.sqrt(2)) & (f < c * np.sqrt(2))
        out.append((c, sy[m].sum(), sr_[m].sum()))
        top = max(top, sr_[m].sum())
    # (a band where the recording is 60 dB under its loudest: too little there to compare)
    return [(c, 10 * np.log10((a + 1e-20) / (b + 1e-20)) if b > top * 1e-6 else None) for c, a, b in out]


def cmd_compare(a):
    exe, inf = build_host(a.effect), info(a.effect)
    x, ref = read_wav(a.input), read_wav(a.ref)
    if a.seconds:
        x, ref = x[:int(a.seconds * SR)], ref[:int(a.seconds * SR)]
    set_ = parse_knobs(inf, a.knobs)
    skip = int(0.1 * SR)
    if a.fit:
        by = {norm(k["name"]): i for i, k in enumerate(inf["knobs"])}
        idx = []
        for n in a.fit:
            if norm(n) not in by:
                die(f"--fit: no knob '{n}'")
            if inf["knobs"][by[norm(n)]]["labels"]:
                die(f"--fit: {n} is a list: set it (Name=choice) instead")
            idx.append(by[norm(n)])
        ks = [inf["knobs"][i] for i in idx]

        def to_val(u, k):
            u = min(max(u, 0.0), 1.0)
            if k["log"] and k["lo"] > 0:
                return float(k["lo"] * (k["hi"] / k["lo"]) ** u)
            return float(k["lo"] + (k["hi"] - k["lo"]) * u)
        evals = [0]

        def cost(u):
            s = dict(set_)
            for i, k, v in zip(idx, ks, u):
                s[i] = (to_val(v, k),) * 2
            evals[0] += 1
            return score(render(exe, inf, x, s), ref, skip)[0]
        best_u, best = None, 1e9
        for start in ([0.5] * len(idx), [0.25] * len(idx), [0.75] * len(idx)):   # a few starts: local minima
            u, c = nelder_mead(cost, np.array(start), 0.2, a.evals // 3)
            if c < best:
                best_u, best = u, c
        for i, k, v in zip(idx, ks, best_u):
            set_[i] = (to_val(v, k),) * 2
        found = ", ".join("%s %.3g" % (k["name"], to_val(v, k)) for k, v in zip(ks, best_u))
        print(f"fit ({evals[0]} runs): {found}")
    y = render(exe, inf, x, set_)
    null, lag, g, yy, rr = score(y, ref, skip)
    print(f"{inf['name']} ({fmt_knobs(inf, set_)}) against {os.path.basename(a.ref)}:")
    print(f"  difference {null:+.1f} dB (the rest after matching level and timing; -20 dB: close, -30 dB: hard to tell apart)")
    print(f"  level: the recording is {20 * np.log10(abs(g) + 1e-12):+.1f} dB from the effect"
          f"{' (and inverted)' if g < 0 else ''}; timing: {lag / SR * 1000:+.2f} ms")
    print("  by octave, the effect against the recording (dB):")
    print("   " + "  ".join(f"{(f'{c // 1000}k' if c >= 1000 else str(c)):>5s}" for c, _ in bands(yy, rr)))
    print("   " + "  ".join(f"{d:+5.1f}" if d is not None else "    -" for _, d in bands(yy, rr)))


def nelder_mead(f, x0, step, max_evals):
    n = len(x0)
    pts = [x0] + [x0 + step * np.eye(n)[i] for i in range(n)]
    vals = [f(p) for p in pts]
    evals = n + 1
    while evals < max_evals:
        order = np.argsort(vals)
        pts, vals = [pts[i] for i in order], [vals[i] for i in order]
        if abs(vals[-1] - vals[0]) < 0.01 and max(np.max(np.abs(p - pts[0])) for p in pts) < 0.005:
            break
        c = np.mean(pts[:-1], axis=0)
        xr = np.clip(c + (c - pts[-1]), 0, 1); fr = f(xr); evals += 1
        if fr < vals[0]:
            xe = np.clip(c + 2 * (c - pts[-1]), 0, 1); fe = f(xe); evals += 1
            pts[-1], vals[-1] = (xe, fe) if fe < fr else (xr, fr)
        elif fr < vals[-2]:
            pts[-1], vals[-1] = xr, fr
        else:
            xc = np.clip(c + 0.5 * (pts[-1] - c), 0, 1); fc = f(xc); evals += 1
            if fc < vals[-1]:
                pts[-1], vals[-1] = xc, fc
            else:
                pts = [pts[0]] + [pts[0] + 0.5 * (p - pts[0]) for p in pts[1:]]
                vals = [vals[0]] + [f(p) for p in pts[1:]]; evals += n
    i = int(np.argmin(vals))
    return pts[i], vals[i]


# ------------------------------------------------------------------------------------------------ the pedal's processor
BENCH = r'''
#include "os/osfx.h"
#include "os/slot.h"
#include EFFECT_PATH
#define OSFX_CAT(a, b) a##b
#define OSFX_D(n) OSFX_CAT(os_effect_, n)
extern "C" void __cxa_pure_virtual() { for (;;) {} }
extern "C" int *__errno(void) { static int e; return &e; }    /* (the C maths library's, for DaisySP) */
static float arena[(5u << 20) / 4];                            /* 5 MB */
alignas(64) static unsigned char obj[sizeof(EFFECT_NAME)];
static os::Slot s;
extern "C" {
float bench_in[32], bench_in_r[32], bench_k[8];
unsigned bench_used, bench_size = sizeof(EFFECT_NAME);
int bench_setup(void)
{
    int ok = s.start(OSFX_D(EFFECT_NAME), obj, arena, sizeof arena / 4, 48000.0f, 32);
    os::Host h;                                                /* (what it takes: make it once more and count) */
    h.fs = 48000.0f; h.mem = arena; h.size = sizeof arena / 4;
    OSFX_D(EFFECT_NAME).make(obj, h);
    bench_used = 4 * h.used_floats();
    s.start(OSFX_D(EFFECT_NAME), obj, arena, sizeof arena / 4, 48000.0f, 32);
    return ok;
}
void bench_block(void) { s.process(bench_in, 32, true, bench_k, 32.0f / (32.0f + 480.0f)); }
void bench_block2(void) { s.process(bench_in, bench_in_r, 32, true, bench_k, 32.0f / (32.0f + 480.0f)); }   /* stereo */
}
'''


def make_var(name):
    return sh(["make", "-s", "-C", FW, f"print-{name}"], f"reading the firmware's {name}").strip()


def cmd_bench(a):
    path = os.path.abspath(a.effect)
    name = effect_name(path)
    inf = info(path)
    set_ = parse_knobs(inf, a.knobs)
    cxxflags, dspflags, cpu = make_var("CXXFLAGS"), make_var("DSPFLAGS"), make_var("CPU")
    key = digest(BENCH, open(path, "rb").read(), path, cxxflags, "daisysp")
    d = os.path.join(CACHE, key + "-arm")
    elf = os.path.join(d, "bench.elf")
    if not os.path.exists(elf):
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "bench.cpp")
        open(src, "w").write(BENCH)
        # (the firmware's flags; its include paths are relative to firmware/: run from there)
        objs = []
        for c in CMSIS_SRC + [os.path.join(FW, "apps/common/mini_libc.c")]:
            o = os.path.join(d, os.path.basename(c)[:-2] + ".o")
            sh(["arm-none-eabi-gcc", *dspflags.split(), "-c", c, "-o", o], f"compiling {os.path.basename(c)}", cwd=FW)
            objs.append(o)
        r = subprocess.run(["arm-none-eabi-g++", *cxxflags.split(), "-Wno-error", "-I" + SDK, f'-DEFFECT_PATH="{path}"',
                            f"-DEFFECT_NAME={name}", "-nostdlib", "-Wl,--no-warn-rwx-segments", "-T",
                            os.path.join(SDK, "bench/sdk_bench.ld"), src, *objs, daisy_lib(True), "-lm", "-lgcc", "-o", elf],
                           cwd=FW, capture_output=True, text=True)
        if r.returncode:
            sys.stderr.write(r.stderr)
            die("building it for the pedal failed")
    from elftools.elf.elffile import ELFFile
    from unicorn import UC_HOOK_CODE
    from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP, UC_ARM_REG_LR
    mu = arm_cpu()
    mu.mem_map(0x20000000, 8 << 20)
    STOP = 0x30100000
    mu.mem_map(0x30000000, 2 << 20)
    syms, code = {}, 0
    with open(elf, "rb") as f:
        e = ELFFile(f)
        for seg in e.iter_segments():
            if seg["p_type"] == "PT_LOAD" and seg["p_filesz"]:
                mu.mem_write(seg["p_paddr"], seg.data())
        for s in e.get_section_by_name(".symtab").iter_symbols():
            syms[s.name] = s["st_value"] & ~1
            if f"Effect<{name}>" in s.name or s.name.startswith(f"_ZN2os6EffectI{len(name)}{name}") or \
               s.name.startswith(f"_ZN{len(name)}{name}"):
                code += s["st_size"]
    count = [0]
    mu.hook_add(UC_HOOK_CODE, lambda *x: count.__setitem__(0, count[0] + 1))

    def call(fn):
        mu.reg_write(UC_ARM_REG_SP, STOP - 0x100); mu.reg_write(UC_ARM_REG_LR, STOP | 1); count[0] = 0
        mu.emu_start(syms[fn] | 1, STOP, count=200_000_000)
        return count[0]
    mu.mem_write(STOP, b"\x00\xbf" * 4)
    call("bench_setup")
    if mu.reg_read(UC_ARM_REG_R0) != 1:
        die("the effect didn't start on the pedal's side (memory: at most 5 MB here; or more than 8 knobs)")
    used = struct.unpack("<I", mu.mem_read(syms["bench_used"], 4))[0]
    if a.input:
        x = read_wav(a.input)[:int(a.seconds * SR)]
    else:                                                        # plucks, loud and soft, with a little noise
        t = np.arange(int(a.seconds * SR)) / SR
        env = np.exp(-(t % 0.5) / 0.15)
        x = (0.6 * env * np.sin(2 * np.pi * 110 * t) + 0.25 * env * np.sin(2 * np.pi * 330 * t)
             + 0.003 * np.random.default_rng(1).standard_normal(t.size)).astype(np.float32)
    nb = len(x) // BLOCK
    kn = knob_frames(inf, set_, nb)

    def blocks(fn):
        call("bench_setup")
        counts = []
        for b in range(nb):
            mu.mem_write(syms["bench_k"], kn[b].astype(np.float32).tobytes())
            v = x[b * BLOCK:(b + 1) * BLOCK].astype(np.float32).tobytes()
            mu.mem_write(syms["bench_in"], v)
            mu.mem_write(syms["bench_in_r"], v)
            counts.append(call(fn))
        c = np.array(counts[int(0.05 * SR) // BLOCK:])            # (after its warm-up)
        return int(np.median(c)), int(c.max())
    med, worst = blocks("bench_block")
    lo, typ, hi = (med / k * 1.0 for k in INSTR_PER_PCT[::-1])
    print(f"{inf['name']} ({fmt_knobs(inf, set_)}), on the pedal's processor (emulated):")
    print(f"  {med:,} instructions per 32-sample block (worst {worst:,})" + (", a mono block" if inf["stereo"] else ""))
    if inf["stereo"]:
        m2, w2 = blocks("bench_block2")
        print(f"  {m2:,} instructions per 32-sample block (worst {w2:,}), a stereo block")
    print(f"  about {typ:.1f} % of the pedal's DSP (between {lo:.1f} and {hi:.1f} %: the firmware's own effects,"
          f" measured on the pedal, run 1,650 to 3,750 instructions per 1 %)")
    print(f"  code {code:,} bytes; object {struct.unpack('<I', mu.mem_read(syms['bench_size'], 4))[0]:,} bytes;"
          f" memory it takes {used:,} bytes")
    print("  (its memory lives in SDRAM on the pedal, which can be slower than this counts: measure on the pedal)")


# ------------------------------------------------------------------------------------------------ modules
MOD_CODE, MOD_RAM = 0x00038000, 0x80300000          # where the check loads it (the pedal's module area and RAM)
DATA_BASE = 0x10000000
UNITS = ["", "%", "dB", "Hz", "ms", "cents", "semitones", "ratio", "list"]
KINDS = ["Drive", "Mod", "Delay", "Reverb", "Other"]
R_ABS32, R_TARGET1 = 2, 38
PC_REL = {0, 3, 10, 11, 30, 40, 42, 51, 53, 54, 102, 103}  # none, rel32, thm call/pc8/jump24, v4bx, prel31, ...
CALL_SIZE = 4 * (12 + 8 + 64 + 64)                  # struct osfx_call (sdk/os/osfx_abi.h)
HDR = "<IHHIIIIIIIIIIIBBBB24s24s16sHHI"                # struct osfx_header, format 2: 128 bytes
HDR_SIZE, FORMAT, ABI = 128, 2, 2
FLAG_RING_OUT, FLAG_STEREO = 1, 2
ID_RE = re.compile(r"[a-z0-9][a-z0-9._-]*\Z")


def identity(inf):
    """the module's id, author and version, checked (osfx_abi.h): bytes for the header"""
    i, au, v = inf.get("id"), inf.get("author") or "", inf.get("version", 1)
    if not i:
        die('the effect has no id: give its Info one, e.g. .id("jane.fuzz-face") ([a-z0-9] then [a-z0-9._-], '
            'at most 24 bytes; one module per id on the pedal)')
    if len(i.encode()) > 24 or not ID_RE.match(i):
        die(f"id '{i}': [a-z0-9] then [a-z0-9._-] only, at most 24 bytes (e.g. jane.fuzz-face)")
    if len(au.encode()) > 15 or any(not 32 <= ord(c) < 127 for c in au):
        die(f"author '{au}': at most 15 characters, plain ASCII")
    if not 1 <= int(v) <= 65535:
        die(f"version {v}: 1 .. 65535")
    return i.encode(), au.encode(), int(v)


def number(i):
    """a module's number (osfx_number): what a preset stores"""
    h = 2166136261
    for c in i.encode()[:24]:
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return 0x800000 | (h & 0x7FFFFF)


def arm_objs(d, dspflags):
    objs = []
    for c in CMSIS_SRC + [os.path.join(FW, "apps/common/mini_libc.c")]:
        o = os.path.join(d, os.path.basename(c)[:-2] + ".o")
        if not os.path.exists(o):
            sh(["arm-none-eabi-gcc", *dspflags.split(), "-c", c, "-o", o], f"compiling {os.path.basename(c)}", cwd=FW)
        objs.append(o)
    return objs


def link_module(path, name):
    cxxflags, dspflags = make_var("CXXFLAGS"), make_var("DSPFLAGS")
    ld, entry = os.path.join(SDK, "module/module.ld"), os.path.join(SDK, "module/entry.cpp")
    key = digest(open(path, "rb").read(), path, cxxflags, open(ld, "rb").read(), open(entry, "rb").read(), "module")
    d = os.path.join(CACHE, key + "-mod")
    elf = os.path.join(d, "module.elf")
    if not os.path.exists(elf):
        os.makedirs(d, exist_ok=True)
        r = subprocess.run(["arm-none-eabi-g++", *cxxflags.split(), "-Wno-error", "-I" + SDK, f'-DEFFECT_PATH="{path}"',
                            f"-DEFFECT_NAME={name}", "-nostdlib", "-Wl,-q", "-Wl,--gc-sections", "-T", ld, entry,
                            *arm_objs(d, dspflags), daisy_lib(True), "-lm", "-lgcc", "-o", elf], cwd=FW,
                           capture_output=True, text=True)
        if r.returncode:
            sys.stderr.write(r.stderr)
            die("building the module failed")
    return elf


def pack(elf_path, inf, stack, cost):
    """the .osfx file (sdk/os/osfx_abi.h) from the linked module"""
    import zlib
    from elftools.elf.elffile import ELFFile
    from elftools.elf.relocation import RelocationSection
    e = ELFFile(open(elf_path, "rb"))
    sec = {s.name: s for s in e.iter_sections()}
    if ".init_array" in sec and sec[".init_array"]["sh_size"]:
        die("the effect has static objects with constructors (C++ statics that run code at start-up): "
            "make them constexpr, or set them up in init()")
    text = bytearray(sec[".text"].data())
    data = bytearray(sec[".data"].data()) if ".data" in sec else bytearray()
    bss = sec[".bss"]["sh_size"] if ".bss" in sec else 0
    for n in (".data", ".bss"):
        if n in sec and sec[n]["sh_addralign"] > 64:
            die(f"{n}: aligned to more than 64 bytes")
    if bss:                                               # (data runs up to where bss starts: alignment between)
        data += bytes(sec[".bss"]["sh_addr"] - DATA_BASE - len(data))
    syms = e.get_section_by_name(".symtab")
    entry = next(s["st_value"] for s in syms.iter_symbols() if s.name == "osfx_entry")
    segs = {".text": 0, ".data": 1, ".bss": 1}
    relocs = []
    for rs in e.iter_sections():
        if not isinstance(rs, RelocationSection):
            continue
        target = e.get_section(rs["sh_info"])
        if not target["sh_flags"] & 2:                    # (debug information: not loaded)
            continue
        if target.name not in (".text", ".data"):
            die(f"relocations in {target.name}: not supported")
        loc_data = target.name == ".data"
        for r in rs.iter_relocations():
            t, off = r["r_info_type"], r["r_offset"]
            sym = syms.get_symbol(r["r_info_sym"])
            if t in (R_ABS32, R_TARGET1):
                buf, o = (data, off - DATA_BASE) if loc_data else (text, off)
                v = struct.unpack_from("<I", buf, o)[0]
                if DATA_BASE <= v <= DATA_BASE + len(data) + bss:
                    to_data = True
                elif v <= len(text) + 1:
                    to_data = False
                else:
                    die(f"an absolute address 0x{v:08x} ({sym.name or '?'}) outside the module: modules can only "
                        "reach their own code and memory")
                relocs.append((1 << 31 if loc_data else 0) | (1 << 30 if to_data else 0) | o)
            elif t in PC_REL:
                shndx = sym["st_shndx"]
                if shndx == "SHN_UNDEF":
                    die(f"{sym.name}: not in the module (only the SDK and the effect's own code can be used)")
                if isinstance(shndx, int) and segs.get(e.get_section(shndx).name, 0) != (1 if loc_data else 0):
                    die(f"{sym.name}: a relative reference between code and data, which load apart")
            else:
                die(f"relocation type {t} ({sym.name}): not supported (an address built into an instruction?)")
    knobs, labels = b"", b""
    for k in inf["knobs"]:
        knobs += struct.pack("<16sfffBBBB", k["name"].encode()[:15], k["lo"], k["hi"], k["def"],
                             UNITS.index(k["unit"]), 1 if k["log"] else 0, len(k["labels"]), 0)
        labels += b"".join(struct.pack("<12s", l.encode()[:11]) for l in k["labels"])
    arena = (inf["memory"] + 63) & ~63
    nlab = len(labels) // 12
    ident, author, version = identity(inf)
    flags = (FLAG_RING_OUT if inf["ring_out"] else 0) | (FLAG_STEREO if inf.get("stereo") else 0)
    body = knobs + labels + bytes(text) + bytes(data) + b"".join(struct.pack("<I", r) for r in relocs)
    hdr = struct.pack(HDR, 0x5846534F, FORMAT, ABI, HDR_SIZE + len(body), 0, len(text), len(data), bss,
                      entry | 1, len(relocs), stack, arena, cost, flags, KINDS.index(inf["kind"]), len(inf["knobs"]),
                      nlab, 0, inf["name"].encode()[:23], ident, author, version, 0, 0)
    f = bytearray(hdr + body)
    struct.pack_into("<I", f, 12, zlib.crc32(f) & 0xFFFFFFFF)
    return bytes(f)


def load(f, code_at, ram_at):
    """the pedal's loader (drivers/modfx.c), in Python: checks the file, places and relocates it.
    Returns (code bytes, ram image, header dict, layout)."""
    import zlib
    if len(f) < HDR_SIZE:
        raise ValueError("too short")
    (magic, fmt, abi, size, crc, code_size, data_size, bss, entry, nrel, stack, arena, cost, flags, kind, nk, nlab, _,
     nm, ident, author, version, _, _) = struct.unpack_from(HDR, f)
    if magic != 0x5846534F or fmt != FORMAT or abi != ABI or size != len(f):
        raise ValueError("not a module this pedal can load (format %d, ABI %d: this one takes %d, %d)" % (fmt, abi, FORMAT, ABI)
                         if magic == 0x5846534F else "not a module")
    g = bytearray(f); struct.pack_into("<I", g, 12, 0)
    if zlib.crc32(g) & 0xFFFFFFFF != crc:
        raise ValueError("damaged (CRC)")
    o = HDR_SIZE + 32 * nk + 12 * nlab
    code = bytearray(f[o:o + code_size]); o += code_size
    data = bytearray(f[o:o + data_size]); o += data_size
    if o + 4 * nrel != size or entry >= code_size:
        raise ValueError("inconsistent sizes")
    call = ram_at + stack
    data_at = (call + CALL_SIZE + 63) & ~63
    for i in range(nrel):
        r = struct.unpack_from("<I", f, o + 4 * i)[0]
        buf = data if r >> 31 else code
        off = r & 0x3FFFFFFF
        if off + 4 > len(buf):
            raise ValueError("relocation outside the module")
        v = struct.unpack_from("<I", buf, off)[0]
        v = v - DATA_BASE + data_at if (r >> 30) & 1 else v + code_at
        struct.pack_into("<I", buf, off, v & 0xFFFFFFFF)
    lay = dict(stack_top=call, call=call, data=data_at, bss=data_at + data_size,
               arena=(data_at + data_size + bss + 63) & ~63, entry=code_at + entry)
    lay["end"] = lay["arena"] + arena
    z = lambda b: b.rstrip(b"\0").decode(errors="replace")
    return bytes(code), bytes(data), dict(name=z(nm), stack=stack, arena=arena, cost=cost, code_size=code_size, bss=bss,
                                         flags=flags, id=z(ident), author=z(author), version=version), lay


def try_module(f, blocks=96, knobs=None, x=None, outputs=None, chans=1, outputs_r=None):
    """run the module file as the pedal would (in the emulator), with only its own code and RAM mapped: what it
    costs, how deep its stack goes, and that it touches nothing else. chans 2: stereo blocks, both sides x (a stereo
    effect where the chain is still mono); outputs_r gets the right side"""
    from unicorn import UcError, UC_HOOK_CODE, UC_PROT_READ, UC_PROT_EXEC, UC_PROT_ALL
    from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC
    code, data, h, lay = load(f, MOD_CODE, MOD_RAM)
    mu = arm_cpu()
    pg = lambda n: (n + 0xFFF) & ~0xFFF
    mu.mem_map(MOD_CODE, pg(len(code)), UC_PROT_READ | UC_PROT_EXEC)
    mu.mem_write(MOD_CODE, code)
    ram = pg(lay["end"] - MOD_RAM)
    mu.mem_map(MOD_RAM, ram, UC_PROT_ALL)
    mu.mem_write(MOD_RAM, b"\xEF\xBE\xAD\xDE" * (h["stack"] // 4))   # (painted: how far down it is used)
    mu.mem_write(lay["data"], data)
    STOP = 0x00030000
    mu.mem_map(STOP, 0x1000, UC_PROT_READ | UC_PROT_EXEC)
    mu.mem_write(STOP, b"\x00\xbf" * 8)
    count = [0]
    mu.hook_add(UC_HOOK_CODE, lambda *a: count.__setitem__(0, count[0] + 1), begin=MOD_CODE, end=MOD_CODE + len(code))

    def call(op, limit=400_000_000):
        mu.reg_write(UC_ARM_REG_R0, lay["call"]); mu.reg_write(UC_ARM_REG_SP, lay["stack_top"])
        mu.reg_write(UC_ARM_REG_LR, STOP | 1); count[0] = 0
        struct.pack_into("<I", buf := bytearray(4), 0, op); mu.mem_write(lay["call"], bytes(buf))
        try:
            mu.emu_start(lay["entry"], STOP, count=limit)
        except UcError as ex:
            pc = mu.reg_read(UC_ARM_REG_PC)
            raise ValueError(f"it stopped at 0x{pc - MOD_CODE:x} in its code: {ex} (an access outside its own memory?)")
        if mu.reg_read(UC_ARM_REG_PC) != STOP:
            raise ValueError("it ran too long (stuck in a loop?)")
        return count[0], struct.unpack_from("<i", mu.mem_read(lay["call"] + 4, 4))[0]
    hdr = struct.pack("<IiiifffIIIII", 1, 0, 0, 0, 0.0, 120.0, 48000.0, h["arena"] // 4, lay["arena"], 0, 0, 0)
    mu.mem_write(lay["call"], hdr)
    _, ok = call(1)
    if ok != 1:
        raise ValueError("it refused to start (its memory?)")
    if x is None:
        t = np.arange(blocks * 32) / SR
        x = (0.5 * np.exp(-(t % 0.25) / 0.08) * np.sin(2 * np.pi * 110 * t)).astype(np.float32)
    kn = np.zeros(8, np.float32)
    if knobs is not None:
        kn[:len(knobs)] = knobs
    counts, peak = [], 0.0
    for b in range(blocks):
        mu.mem_write(lay["call"], struct.pack("<Iiiifff", 2, 0, 32, 1, 32.0 / 512.0, 120.0, 48000.0))
        mu.mem_write(lay["call"] + 40, struct.pack("<i", chans))
        xb = x[b * 32:(b + 1) * 32].tobytes()
        mu.mem_write(lay["call"] + 48, kn.tobytes() + xb)
        if chans == 2:
            mu.mem_write(lay["call"] + 336, xb)
        counts.append(call(2)[0])
        y = np.frombuffer(bytes(mu.mem_read(lay["call"] + 80, 128)), np.float32)
        yr = np.frombuffer(bytes(mu.mem_read(lay["call"] + 336, 128)), np.float32) if chans == 2 else y
        if outputs is not None:
            outputs.append(y.copy())
        if outputs_r is not None:
            outputs_r.append(yr.copy())
        if not (np.all(np.isfinite(y)) and np.all(np.isfinite(yr))):
            raise ValueError(f"its output went NaN or infinite (block {b}{', a stereo block' if chans == 2 else ''})")
        peak = max(peak, float(np.max(np.abs(y))), float(np.max(np.abs(yr))))
    st = bytes(mu.mem_read(MOD_RAM, h["stack"]))
    used = h["stack"] - next((i for i in range(0, len(st), 4) if st[i:i + 4] != b"\xEF\xBE\xAD\xDE"), len(st))
    return int(np.median(counts[blocks // 3:])), used, peak, h, lay


def cmd_build(a):
    path = os.path.abspath(a.effect)
    name = effect_name(path)
    inf = info(path)
    if not inf["ok"]:
        die("the effect doesn't start (memory, or more than 8 knobs): osfx.py info")
    elf = link_module(path, name)
    defaults = [k["def"] for k in inf["knobs"]]
    identity(inf)
    if a.unchecked:                                       # (tests: modules that misbehave on purpose)
        f = pack(elf, inf, a.stack or 4096, 0)
        out = a.output or os.path.splitext(os.path.basename(path))[0] + ".osfx"
        open(out, "wb").write(f)
        print(f"{out}: {inf['name']}, {len(f):,} bytes (not checked)")
        return
    # twice: first to measure the stack (generously sized), then with the stack it needs (+ room for interrupts)
    f = pack(elf, inf, 64 * 1024, 0)
    cost2 = 0
    try:
        cost, used, peak, _, _ = try_module(f, knobs=defaults)
        if inf["stereo"]:                                 # (and as a stereo block)
            cost2, used2, _, _, _ = try_module(f, knobs=defaults, chans=2)
            used = max(used, used2)
    except ValueError as ex:
        die(f"the module failed its check: {ex}")
    stack = a.stack or max(1024, (used + 104 + 256 + 255) & ~255)   # (104: an interrupt's frame, stacked there)
    f = pack(elf, inf, stack, cost)
    try:
        try_module(f, blocks=8, knobs=defaults)
        if inf["stereo"]:
            try_module(f, blocks=8, knobs=defaults, chans=2)
    except ValueError as ex:
        die(f"the module failed its check: {ex}")
    out = a.output or os.path.splitext(os.path.basename(path))[0] + ".osfx"
    open(out, "wb").write(f)
    _, _, h, lay = load(f, MOD_CODE, MOD_RAM)
    lo, typ, hi = (cost / k for k in INSTR_PER_PCT[::-1])
    print(f"{out}: {inf['name']} ({inf['kind']}{', stereo' if inf['stereo'] else ''}), {len(f):,} bytes; id {h['id']}"
          f" (number 0x{number(h['id']):06x}), by {h['author'] or '?'}, version {h['version']}")
    print(f"  code {h['code_size']:,} bytes (the pedal's module area); memory {lay['end'] - MOD_RAM:,} bytes "
          f"(stack {stack:,}, of which it used {used:,}; arena {h['arena']:,})")
    print(f"  {cost:,} instructions per block: about {typ:.1f} % of the DSP ({lo:.1f} to {hi:.1f} %)"
          + (f"; a stereo block {cost2:,}" if inf["stereo"] else ""))
    print(f"  checked in the emulator: it starts, plays without touching anything outside its own memory")


# ------------------------------------------------------------------------------------------------ new
TEMPLATES = {
    "drive": ('os::Kind::Drive', '''    os::Knob gain{"Gain", 0.0f, 1.0f, 0.5f};
    os::Knob tone{"Tone", 0.0f, 1.0f, 0.5f};
    os::Knob level{"Level", -24.0f, 12.0f, 0.0f, os::Unit::dB};

    os::Oversample4 up;
    os::Biquad tone_lp;
    os::Smooth pre, post;

    void init(os::Host &) { up.init(); }
    void knobs_changed()
    {
        pre.to(os::db_to_gain(os::lin(gain, 0.0f, 40.0f)));
        tone_lp.lowpass(os::exp_map(tone, 800.0f, 8000.0f), 0.7071f, fs());
        post.to(os::db_to_gain(level - 0.5f * os::lin(gain, 0.0f, 40.0f)));
    }
    void block() { pre.glide(glide_k()); post.glide(glide_k()); }
    void run(const float *x, float *y, int n)
    {
        float w[os::MAX_BLOCK];
        for (int i = 0; i < n; i++) w[i] = x[i] * pre.at(frac(i));
        up.run(w, n, [](float s) { return os::sat(s); });          // the clipping, at 4x
        for (int i = 0; i < n; i++) y[i] = tone_lp.tick(w[i]) * post.at(frac(i));
    }'''),
    "mod": ('os::Kind::Mod', '''    os::Knob rate{"Rate", 0.1f, 10.0f, 2.0f, os::Unit::Hz, os::Taper::Log};
    os::Knob depth{"Depth", 0.0f, 1.0f, 0.5f, os::Unit::Percent};

    os::Lfo lfo;

    void block() { lfo.block(rate, n(), fs()); }
    float sample(float x) { return x * (1.0f - depth * (0.5f + 0.5f * lfo.next())); }'''),
    "delay": ('os::Kind::Delay', '''    os::Knob time{"Time", 20.0f, 2000.0f, 400.0f, os::Unit::ms, os::Taper::Log, os::Glide::None};
    os::Knob feedback{"Feedback", 0.0f, 0.95f, 0.4f, os::Unit::Percent};
    os::Knob mix{"Mix", 0.0f, 1.0f, 0.4f, os::Unit::Percent};

    os::Ring line;
    float d = -1.0f, target = 0.0f;

    void init(os::Host &h) { line.init(h, 2 * 48000 + 8); }
    void block() { target = time * 0.001f * fs(); if (d < 0.0f) d = target; }
    float sample(float in)                                      // (ring_out: returns only the repeats)
    {
        float fb = ramp(feedback), level = ramp(mix);
        d += (target - d) * 0.0001f;                            // the time glides when turned
        float wet = line.read(d);
        line.push(in + fb * wet);
        return wet * level;
    }'''),
    "reverb": ('os::Kind::Reverb', '''    os::Knob decay{"Decay", 0.3f, 8.0f, 2.0f, os::Unit::None, os::Taper::Log};
    os::Knob tone{"Tone", 0.0f, 1.0f, 0.5f};
    os::Knob mix{"Mix", 0.0f, 1.0f, 0.3f, os::Unit::Percent};

    static constexpr int LINES[4] = {1559, 1877, 2269, 2647};
    os::Fdn<4> fdn;

    void init(os::Host &h) { fdn.init(h, LINES); }
    void block()
    {
        fdn.decay(decay, fs());
        os::LowPass1 lp;
        lp.set(os::exp_map(tone, 1500.0f, 12000.0f), fs());
        fdn.damp = lp.a;
    }
    void sample(float &l, float &r)                             // stereo (ring_out: in, what it's fed; out, the reverb)
    {
        float m = ramp(mix);
        fdn.tick((l + r) * 0.15f);
        l = (fdn.z[0] - fdn.z[1] + fdn.z[2] - fdn.z[3]) * m;    // two orthogonal mixes of the lines: left and right
        r = (fdn.z[0] + fdn.z[1] - fdn.z[2] - fdn.z[3]) * m;
    }
    float sample(float in)                                      // a mono block (optional: skips the right side)
    {
        fdn.tick(in * 0.3f);
        return (fdn.z[0] - fdn.z[1] + fdn.z[2] - fdn.z[3]) * ramp(mix);
    }'''),
}


def cmd_new(a):
    ident = re.sub(r"\W", "", a.name.title().replace(" ", "")) or "MyEffect"
    if ident[0].isdigit():
        ident = "Fx" + ident
    out = a.output or re.sub(r"\W+", "_", a.name.lower()).strip("_") + ".h"
    if os.path.exists(out):
        die(f"{out} exists")
    kind, body = TEMPLATES[a.kind]
    slug = lambda s: re.sub(r"[^a-z0-9]+", "-", s.lower()).strip("-") or "x"
    eid = (slug(a.author) + "." + slug(a.name))[:24].rstrip("-.")
    if not ID_RE.match(eid):
        eid = "me." + slug(a.name)[:21]
    author = re.sub(r'["\\]', "", a.author)[:15]
    ro = f'.id("{eid}").author("{author}")'
    ro += ".ring_out()" if a.kind in ("delay", "reverb") else ""
    ro += ".stereo()" if a.kind == "reverb" else ""
    sdk_rel = os.path.relpath(os.path.join(SDK, "os/osfx.h"), os.path.dirname(os.path.abspath(out)))
    open(out, "w").write(f'''/* {a.name}: an Open Stomp effect (firmware/sdk). Try it:
 *   tools/osfx.py run {out} in.wav out.wav        tools/osfx.py bench {out}
 * Its id ({eid}) is how the pedal and presets know it: keep it once it's out (a newer .version() replaces it). */
#pragma once
#include "{sdk_rel}"

struct {ident} : os::Effect<{ident}> {{
    static constexpr os::Info info = os::Info{{"{a.name}", {kind}}}
                                         {ro};
{body}
}};
OS_EFFECT({ident})
''')
    print(f"{out}: {a.name} ({a.kind}), a starting point; tools/osfx.py info {out}")


def main():
    p = argparse.ArgumentParser(prog="osfx.py", description=__doc__.split("\n")[0],
                                formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__.split("\n", 2)[2])
    sub = p.add_subparsers(dest="cmd", required=True)
    q = sub.add_parser("new"); q.add_argument("name"); q.add_argument("--kind", choices=list(TEMPLATES), default="drive")
    q.add_argument("--author", default="me", help="your name (the id starts with it)")
    q.add_argument("-o", "--output")
    q = sub.add_parser("info"); q.add_argument("effect")
    q = sub.add_parser("build"); q.add_argument("effect"); q.add_argument("-o", "--output")
    q.add_argument("--stack", type=int, default=0, help="bytes of stack (default: measured, with room to spare)")
    q.add_argument("--unchecked", action="store_true", help=argparse.SUPPRESS)
    q = sub.add_parser("run"); q.add_argument("effect"); q.add_argument("input"); q.add_argument("output")
    q.add_argument("knobs", nargs="*"); q.add_argument("--tail", type=float, default=0.0, help="seconds of silence added (to hear a tail)")
    q.add_argument("--mono", action="store_true", help="a stereo effect: play it as a mono block")
    q = sub.add_parser("compare"); q.add_argument("effect"); q.add_argument("input"); q.add_argument("ref")
    q.add_argument("knobs", nargs="*"); q.add_argument("--fit", nargs="+", default=[], metavar="KNOB")
    q.add_argument("--seconds", type=float, default=20.0, help="compare (and fit on) the first N seconds")
    q.add_argument("--evals", type=int, default=90, help="runs the fit may take")
    q = sub.add_parser("bench"); q.add_argument("effect"); q.add_argument("knobs", nargs="*")
    q.add_argument("--input", help="a recording to play (default: plucks)"); q.add_argument("--seconds", type=float, default=3.0)
    a = p.parse_args()
    {"new": cmd_new, "info": cmd_info, "build": cmd_build, "run": cmd_run, "compare": cmd_compare, "bench": cmd_bench}[a.cmd](a)


if __name__ == "__main__":
    main()
