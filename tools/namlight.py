#!/usr/bin/env python3
"""Make a NAM model's Light amp data (firmware/dsp/nam_light.h): fit  y = G2 * (f(G1 * x + b) - f(b))  to the
firmware's own engine playing the model (Native), and write the "OSLT" blob for the NAM slot's last 4 KB.

    namlight.py MODEL.osnam OUT.oslt [--train a.wav ...] [--steps 1500] [--check]
    namlight.py --slot N OUT.oslt [...]        the model in the pedal's NAM slot N (over USB)

MODEL.osnam: the payload tools/nam2os.py makes (its CRC binds the blob to it: Light data only plays with the exact
model bytes it was made from, so --slot is the safe way for a model the Manager saved). The training signal is sweeps, bass
tones and pink noise at several levels, plus any --train recordings (48 kHz DI: guitar or bass played through
nothing). Needs torch and numpy; Native comes from firmware/harness/build/nam_run (make -C firmware/harness).
--check runs the blob through harness/build/light_run and prints how far it is from Native.

Write it to the pedal with tools/oslink.py light SLOT OUT.oslt. Fitting takes a minute or two on a desktop CPU."""
import argparse, os, struct, subprocess, sys, tempfile, zlib
import numpy as np

SR = 48000
HERE = os.path.dirname(os.path.abspath(__file__))
HARNESS = os.path.join(HERE, "..", "firmware", "harness", "build")
TAPS, K, R = 512, 64, 4.0
LIGHT_MAX = 4096


def test_signal():
    """Sweeps, bass tones and pink noise at several levels (as open-stomp-lib's optimise::test_signal)."""
    rng = np.random.default_rng(1)
    db = lambda d: 10 ** (d / 20)
    parts = []
    def add(s, gap):
        s = s.copy(); n = 480; g = np.linspace(0, 1, n); s[:n] *= g; s[-n:] *= g[::-1]
        parts.append(s); parts.append(np.zeros(gap))
    t = np.arange(int(4 * SR)) / SR; L = 4 / np.log(1000)
    sweep = np.sin(2 * np.pi * 20 * L * (np.exp(t / L) - 1))
    for d in (-36, -24, -12, -6): add(sweep * db(d), SR * 6 // 10)
    t1 = np.arange(SR) / SR
    for f in (41.2, 55.0, 73.4, 98.0, 196.0):
        for d in (-24, -12, -6): add(np.sin(2 * np.pi * f * t1) * db(d), SR * 3 // 10)
    for d in (-30, -18, -6):
        n = 3 * SR; X = np.fft.rfft(rng.standard_normal(n)); f = np.fft.rfftfreq(n, 1 / SR)
        X *= np.where(f >= 20, 1 / np.sqrt(np.maximum(f, 1)), 0); p = np.fft.irfft(X, n); p /= p.std()
        add(p * db(d) * 0.5, SR // 2)
    return np.concatenate(parts).astype(np.float32)


def run(tool, args):
    exe = os.path.join(HARNESS, tool)
    if not os.path.exists(exe):
        sys.exit(f"{exe} missing: make -C firmware/harness build/{tool}")
    subprocess.run([exe] + args, check=True, capture_output=True)


def native(osnam, x, tmp):
    xin, out = os.path.join(tmp, "in.f32"), os.path.join(tmp, "native.f32")
    x.astype("<f4").tofile(xin)
    run("nam_run", [osnam, xin, out])
    return np.fromfile(out, dtype="<f4")


def fit(x, t, steps, log=print):
    import torch
    torch.manual_seed(0)
    X, T = torch.from_numpy(x), torch.from_numpy(t)

    def fir(x, h):
        n = 1 << (x.shape[-1] + h.shape[0] - 1).bit_length()
        return torch.fft.irfft(torch.fft.rfft(x, n) * torch.fft.rfft(h, n), n)[..., :x.shape[-1]]

    knots = torch.linspace(-R, R, K + 1)

    def interp(u, v):
        u = u.clamp(-R, R)
        i = torch.searchsorted(knots, u.detach().contiguous(), right=True).clamp(1, K)
        k0, k1 = knots[i - 1], knots[i]
        return v[i - 1] + (v[i] - v[i - 1]) * (u - k0) / (k1 - k0)

    g1 = torch.nn.Parameter(torch.zeros(TAPS)); g2 = torch.nn.Parameter(torch.zeros(TAPS))
    with torch.no_grad(): g1[0] = 0.5; g2[0] = 1.0
    v = torch.nn.Parameter(torch.tanh(knots.clone())); b = torch.nn.Parameter(torch.zeros(()))

    def pre(x):
        return interp(fir(x, g1) + b, v) - interp(b.reshape(1), v)

    def stft(x, n):
        return torch.stft(x, n, n // 4, window=torch.hann_window(n), return_complex=True).abs()

    opt = torch.optim.Adam([g1, g2, v, b], lr=2e-3)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, steps)
    seg, warm, B = 24000, 1024, 16
    for step in range(steps):
        idx = torch.randint(warm, len(X) - seg, (B,))
        xb = torch.stack([X[i - warm:i + seg] for i in idx]); tb = torch.stack([T[i:i + seg] for i in idx])
        y = fir(pre(xb), g2)[:, warm:]
        esr = ((y - tb) ** 2).sum() / ((tb ** 2).sum() + 1e-12)
        spec = sum((torch.log(stft(y, n) + 1e-5) - torch.log(stft(tb, n) + 1e-5)).abs().mean() for n in (256, 1024, 4096))
        loss = esr + 0.1 * spec
        opt.zero_grad(); loss.backward(); opt.step(); sched.step()
        if step % 250 == 0 or step == steps - 1:
            log(f"  step {step:5d}  loss {loss.item():.4f}  esr {esr.item():.4f}")
    # G2 is linear in its taps: least squares on the whole signal (Toeplitz normal equations), if it is better
    import scipy.linalg
    with torch.no_grad():
        z = pre(X[None])[0].double().numpy(); tt = t.astype(np.float64)
        n = 1 << (2 * len(z)).bit_length()
        Z = np.fft.rfft(z, n)
        r = np.fft.irfft(Z * np.conj(Z), n)[:TAPS]; p = np.fft.irfft(np.fft.rfft(tt, n) * np.conj(Z), n)[:TAPS]
        r[0] *= 1 + 1e-6
        h = scipy.linalg.solve_toeplitz(r, p)
        e = lambda g: float(((np.fft.irfft(Z * np.fft.rfft(g, n), n)[:len(z)] - tt) ** 2).sum())
        if e(h) < e(g2.detach().double().numpy()):
            g2.copy_(torch.from_numpy(h).float())
        return g1.detach().numpy(), g2.detach().numpy(), v.detach().numpy(), float(b)


def q16(g):
    s = float(np.abs(g).max()) / 32767.0 or 1.0
    return np.clip(np.round(g / s), -32767, 32767).astype("<i2"), s


def blob(model_crc, g1, g2, v, b):
    q1, s1 = q16(g1); q2, s2 = q16(g2)
    body = struct.pack("<I2H4fI", model_crc, len(q1), len(q2), s1, s2, R, b, len(v) - 1)
    body += np.asarray(v, "<f4").tobytes() + q1.tobytes() + q2.tobytes()
    n = 16 + len(body)
    assert n <= LIGHT_MAX
    return b"OSLT" + struct.pack("<3I", 1, n, zlib.crc32(body) & 0xFFFFFFFF) + body


def null_db(y, t):
    return 10 * np.log10(((y - t) ** 2).sum() / (t ** 2).sum())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("model", nargs="?"); ap.add_argument("out"); ap.add_argument("--slot", type=int)
    ap.add_argument("--train", nargs="*", default=[]); ap.add_argument("--steps", type=int, default=1500)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    if (a.model is None) == (a.slot is None):
        sys.exit("give MODEL.osnam or --slot N")
    if a.slot:
        sys.path.insert(0, HERE)
        import oslink
        link = oslink.Link()
        try:
            payload = link.nam_slot(a.slot)
        finally:
            link.close()
        if payload is None:
            sys.exit(f"NAM slot {a.slot} is empty")
    else:
        payload = open(a.model, "rb").read()
    x = [test_signal()]
    for w in a.train:
        import soundfile as sf
        d, sr = sf.read(w, dtype="float32")
        if sr != SR: sys.exit(f"{w}: {sr} Hz, not 48 kHz")
        x += [d if d.ndim == 1 else d[:, 0], np.zeros(SR // 4, np.float32)]
    x = np.concatenate(x).astype(np.float32)
    with tempfile.TemporaryDirectory() as tmp:
        a.model = os.path.join(tmp, "model.osnam")
        open(a.model, "wb").write(payload)
        t = native(a.model, x, tmp)
        g1, g2, v, b = fit(x, t, a.steps)
        data = blob(zlib.crc32(payload) & 0xFFFFFFFF, g1, g2, v, b)
        open(a.out, "wb").write(data)
        print(f"{a.out}: {len(data)} bytes")
        if a.check:
            xin, out = os.path.join(tmp, "in.f32"), os.path.join(tmp, "light.f32")
            x.astype("<f4").tofile(xin)
            run("light_run", [a.model, a.out, xin, out])
            print(f"light vs native on the training signal: {null_db(np.fromfile(out, '<f4'), t):.1f} dB")


if __name__ == "__main__":
    main()
