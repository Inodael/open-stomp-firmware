#!/usr/bin/env python3
"""Talk to the Open Stomp custom firmware over its USB serial port (CDC-ACM; USB ID 3962:2000,
the pedal's own, from build 70; 1209:0001 before).

    oslink.py watch [seconds]        print status lines (default 10 s)
    oslink.py once                   print one status line
    oslink.py send "drive 0.6" ...   send commands, print the replies
    oslink.py load FILE [name]       FILE = MODEL.nam (A2-Lite submodel) or IR.wav: convert and load it
                                     into the pedal (RAM only: it plays until power-off, as "USB: <name>"
                                     in Amp > Model or Cab > IR)
    oslink.py save FILE SLOT [name]  load, then store it in slot 1..50 of its kind (survives power-off)
    oslink.py import PATH... [--dry-run]
                                     bulk import: .nam files and IR .wavs, .zip packs and folders into the next
                                     empty slots of their kind; one already saved under the same name is
                                     skipped; stops a kind when its 100 slots are full. Each zip, and each folder
                                     holding files, is a pack: with more than one file of a kind its files are
                                     named "Model | Variant" (Model = the zip / folder, Variant = the file name
                                     without the words they all share), shown on the pedal as a Model list and a
                                     Variant list (v37). A folder holding only folders / zips: each is a pack.
    oslink.py light SLOT FILE.oslt   write a model's Light amp data (tools/namlight.py) to NAM slot SLOT's last
                                     4 KB; the pedal uses it only with the model it was made for (v73)
    oslink.py slots [ir]             list the 100 NAM (or IR) slots
    oslink.py delete SLOT [ir]       empty a slot
    oslink.py flash [OFFSET]         read-only: chip id, guard counter, 16 bytes at OFFSET
    oslink.py fx                     the effect modules on the pedal (v77): factory and installed
    oslink.py fx install FILE.osfx   install a module (tools/osfx.py build makes one); the same id again replaces it
    oslink.py fx delete NUM|ID       delete an installed module; a factory one is hidden (fx restore shows it again)
    oslink.py fx restore             show every factory module again

No dependencies: finds the port through sysfs, sets raw mode with termios.
"""
import os, select, sys, termios, time
from pathlib import Path

# build 70+: the pedal's own ID (stock has no serial port on it); builds up to 69: pid.codes' test ID
IDS = {("3962", "2000"), ("1209", "0001")}


def find_port():
    for tty in sorted(Path("/sys/class/tty").glob("ttyACM*")):
        dev = (tty / "device").resolve().parent
        try:
            if ((dev / "idVendor").read_text().strip(), (dev / "idProduct").read_text().strip()) in IDS:
                return Path("/dev") / tty.name
        except OSError:
            pass
    return None


def open_port():
    p = find_port()
    if not p:
        sys.exit("Open Stomp firmware not on USB (no serial port on 3962:2000 or 1209:0001).")
    try:
        fd = os.open(p, os.O_RDWR | os.O_NOCTTY)
    except PermissionError:
        sys.exit(f"No permission for {p}: see 'USB access on Linux' in docs/guide/install.md, or use sudo once.")
    a = termios.tcgetattr(fd)
    a[0] = a[1] = a[3] = 0                     # raw: no input/output/local processing
    a[2] |= termios.CS8 | termios.CREAD | termios.CLOCAL
    a[6][termios.VMIN], a[6][termios.VTIME] = 0, 0
    termios.tcsetattr(fd, termios.TCSANOW, a)
    return fd


LIGHT_OFF, LIGHT_MAX = 0x3000, 4096                     # firmware/dsp/nam_light.h


def nam_slot_offset(i):
    """NAM slot i's (0-based) flash offset (firmware/drivers/slots.h)"""
    return 0xEE0000 + i * 0x4000 if i < 10 else 0x200000 + (i - 10) * 0x4000 if i < 50 else 0x430000 + (i - 50) * 0x4000


def lines(fd, seconds):
    buf, end = b"", time.time() + seconds
    while time.time() < end:
        if select.select([fd], [], [], 0.1)[0]:
            buf += os.read(fd, 4096)
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                yield line.decode(errors="replace").rstrip("\r")


class Link:
    """The pedal connection, for scripts and the GUI. Every call blocks briefly; status lines (t=...)
    are kept in .status instead of being returned."""

    def __init__(self):
        self.fd = open_port()
        self.status = ""

    def close(self):
        os.close(self.fd)

    def read(self, seconds, until=()):
        out = []
        for l in lines(self.fd, seconds):
            if l.startswith("t="):
                self.status = l
                continue
            out.append(l)
            if until and l.startswith(until):
                break
        return out

    def command(self, text, until=("ok", "err"), seconds=3):
        os.write(self.fd, (text + "\n").encode())
        return self.read(seconds, until)

    def poll(self, seconds=0.3):
        self.read(seconds)
        return self.status

    def upload(self, img):
        """Send a slot image (nam2os.slot_image) into the pedal's RAM; returns the reply line."""
        import zlib
        crc = zlib.crc32(img) & 0xFFFFFFFF
        if not any(l.startswith("ready") for l in self.command(f"upload {len(img)} {crc}", ("ready", "err"), 2)):
            raise RuntimeError("pedal did not accept the upload command (firmware too old?)")
        for i in range(0, len(img), 512):
            os.write(self.fd, img[i:i + 512])
        r = self.read(5, ("ok upload", "err"))
        if not r or not r[-1].startswith("ok"):
            raise RuntimeError(r[-1] if r else "no reply after the upload")
        return r[-1]

    def fx_list(self):
        """v77: every module the pedal knows: a list of dicts (fxinfo's fields, strings decoded)"""
        from urllib.parse import unquote
        r = self.command("fxlist", ("fxlist", "err", "? fxlist"), 6)
        if not r or not r[-1].startswith("fxlist"):           # (a long status burst at the port's opening: once more)
            r = self.command("fxlist", ("fxlist", "err", "? fxlist"), 6)
        if not r or not r[-1].startswith("fxlist"):
            raise RuntimeError("the pedal doesn't know fxlist (firmware before build 77?)")
        n = int(dict(t.split("=", 1) for t in r[-1].split()[1:] if "=" in t)["n"])
        out = []
        for i in range(n):
            r = self.command(f"fxinfo {i}", ("fxinfo", "err"), 3)
            d = {k: unquote(v) for k, v in (t.split("=", 1) for t in r[-1].split()[1:] if "=" in t)} if r else {}
            out.append(d)
        return out

    def fx_install(self, data):
        import zlib
        crc = zlib.crc32(data) & 0xFFFFFFFF
        r = self.command(f"fxput {len(data)} {crc}", ("ready", "err"), 2)
        if not r or not r[-1].startswith("ready"):
            raise RuntimeError(r[-1] if r else "no reply to fxput")
        for i in range(0, len(data), 512):
            os.write(self.fd, data[i:i + 512])
        r = self.read(10, ("ok fxput", "err"))
        if not r or not r[-1].startswith("ok"):
            raise RuntimeError(r[-1] if r else "no reply after the module")
        return r[-1]

    def save(self, slot):
        r = self.command(f"save {slot}", ("ok saved", "err"), 10)
        if not r or not r[-1].startswith("ok"):
            raise RuntimeError(r[-1] if r else "no reply after save")
        return r[-1]

    def delete(self, slot, kind="nam"):
        r = self.command(f"delete {slot}" + (" ir" if kind == "ir" else ""), ("ok", "err"), 5)
        if not r or not r[-1].startswith("ok"):
            raise RuntimeError(r[-1] if r else "no reply after delete")
        return r[-1]

    def flashread(self, offset, n):
        """n bytes of the pedal's flash at offset (firmware v66+; n <= 65536)."""
        import base64
        os.write(self.fd, f"flashread {offset} {n}\n".encode())
        text, end = "", time.time() + 5 + n / 20000
        for l in lines(self.fd, end - time.time()):
            if l.startswith("t="):
                continue
            if l.startswith("err"):
                raise RuntimeError(l)
            text += l.strip() + " "
            tok = text.split()
            if len(tok) > 3 and tok[0] == "flashread":
                data = base64.b64decode("".join(tok[3:]) + "===")
                if len(data) >= n:
                    return data[:n]
        raise RuntimeError("no complete reply to flashread (firmware too old?)")

    def nam_slot(self, slot):
        """NAM slot SLOT's (1-based) model payload as the pedal holds it, checked; None when empty."""
        import struct, zlib
        off = nam_slot_offset(slot - 1)
        h = self.flashread(off, 72)
        if h[:4] != b"OSSB" or struct.unpack_from("<I", h, 8)[0] != 1:
            return None
        n, crc = struct.unpack_from("<II", h, 12)
        if not 0 < n <= LIGHT_OFF - 72:
            return None
        p = self.flashread(off + 72, n)
        if zlib.crc32(p) & 0xFFFFFFFF != crc:
            raise RuntimeError(f"slot {slot}: the model read back doesn't match its CRC")
        return p

    def datawrite(self, offset, data):
        """Write whole 4 KB sectors of the pedal's data area (firmware v67+); returns the reply line."""
        import zlib
        crc = zlib.crc32(data) & 0xFFFFFFFF
        if not any(l.startswith("ready") for l in self.command(f"datawrite {offset} {len(data)} {crc}", ("ready", "err"), 2)):
            raise RuntimeError("pedal did not accept the datawrite command (firmware too old?)")
        for i in range(0, len(data), 512):
            os.write(self.fd, data[i:i + 512])
        r = self.read(10, ("ok datawrite", "err"))
        if not r or not r[-1].startswith("ok"):
            raise RuntimeError(r[-1] if r else "no reply after the datawrite")
        return r[-1]

    def slots(self, kind="nam"):
        """{slot number: name or None} for kind "nam" or "ir"."""
        out = {}
        for l in self.command("slots" + (" ir" if kind == "ir" else ""), ("ok slots", "err")):
            n, _, name = l.partition(" ")
            if n.isdigit():
                out[int(n)] = None if name == "(empty)" else name
        return out


def ir_image(wav_bytes, name):
    """(slot image, info) for a cab IR .wav; raises ValueError if it can't be used."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import ir2os
    import nam2os
    blob, info = ir2os.convert(wav_bytes)
    return nam2os.slot_image(nam2os.SLOT_KIND_IR, blob, name[:47], info["gain_db"]), info


def file_image(path, name=None, data=None):
    """(slot image, kind, name, description) for a .nam or .wav file (data: its bytes, e.g. from a zip)."""
    import json
    path = Path(path)
    raw = data if data is not None else path.read_bytes()
    if path.suffix.lower() == ".wav":
        name = (name or path.stem)[:47]
        img, info = ir_image(raw, name)
        lead = f", {info['skip'] / 48:.1f} ms of silence trimmed" if info.get("skip") else ""
        return img, "ir", name, f"IR {info['len']} samples ({info['ms']:.0f} ms), level {info['gain_db']:+.1f} dB{lead}"
    img, name, loud, info = nam_image(json.loads(raw.decode("utf-8")), name, path.stem)
    return img, "nam", name, f"A2-Lite C={info['C']} layers={info['L']}, loudness {loud:.1f} dB"


def nam_image(nam_json, name=None, fallback="model"):
    """(slot image, name, loudness, info) for a parsed .nam; raises ValueError if it can't run."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import nam2os
    try:
        blob, short, loud, info = nam2os.build_blob(nam_json, name, fallback)
    except SystemExit as e:                                  # nam2os reports refusals with sys.exit
        raise ValueError(str(e)) from None
    name = (name or short)[:47]                              # (the header holds 47; the model blob its own 31)
    return nam2os.slot_image(nam2os.SLOT_KIND_NAM, blob, name, loud), name, loud, info


SLOTS = 100                                                  # per kind (firmware/drivers/slots.h; 50 before v38)


EXTS = (".nam", ".wav")


def _clean(s):
    """A name the pedal can show: ASCII, '_' as spaces, single spaces, no '|' (the Model / Variant separator)."""
    s = "".join(c if 32 <= ord(c) < 127 else "?" for c in s).replace("_", " ").replace("|", "/")
    return " ".join(s.split())


def _tokens(s):
    import re
    return [t for t in re.split(r"[\s\-_.,()\[\]]+", s) if t]


def _cut_words(s, n):
    """s cut to n characters, at a word boundary if that keeps at least half."""
    if len(s) <= n:
        return s
    c = s[:n + 1].rsplit(" ", 1)[0].rstrip()
    return c if len(c) >= n // 2 else s[:n].rstrip()


def _shorten(v, n):
    """v in n characters: its last words (the mic, the setting: what tells variants apart) kept whole, the middle
    cut ("Gain 10 Ultra Lo..MD 421")."""
    if len(v) <= n:
        return v
    w, tail = v.split(" "), ""
    while len(w) > 1 and len(" ".join([w[-1]] + ([tail] if tail else []))) <= n // 2:
        tail = " ".join([w.pop()] + ([tail] if tail else []))
        if len(tail) >= 6:
            break
    if not tail:
        return v[:n].rstrip()
    return _cut_words(" ".join(w), n - len(tail) - 2).rstrip(" -") + ".." + tail


def pack_names(model, variants):
    """Names for a pack's files: one file -> its own name; more -> "Model | Variant", the variants without the
    words they all start or end with (or that repeat the model's name), 47 characters at most in all, unique after
    any cutting (the model is cut, the same for the whole pack, only as far as its longest variant needs)."""
    model = _clean(model).rstrip(" -.,:;") or _clean(model)   # "Ampeg SVT - DI - 4x10 - 8x10 -": no trailing " -"
    if len(variants) == 1:
        return [_clean(variants[0])[:47]]
    toks = [_tokens(_clean(v)) for v in variants]
    k = 0                                                     # words every variant starts with
    while all(len(t) > k + 1 for t in toks) and len({t[k].lower() for t in toks}) == 1:
        k += 1
    e = 0                                                     # and words they all end with ("lite")
    while all(len(t) > k + e + 1 for t in toks) and len({t[-1 - e].lower() for t in toks}) == 1:
        e += 1
    toks = [t[:len(t) - e] for t in toks]
    mt = [t.lower() for t in _tokens(model)]
    vs = []
    for t in toks:
        t = t[k:]
        while len(t) > 1 and t[0].lower() in mt:             # "Twin Clean G3" in model "Twin": "Clean G3"
            t = t[1:]
        vs.append(" ".join(t) or "Default")
    # 44 characters for "Model" + "Variant" (+ " | "): the model (the same for the whole pack, or it would split)
    # gives way to the longest variant down to 16; a variant still too long is cut
    m = _cut_words(model, max(16, 44 - max(len(v) for v in vs)))
    room = 44 - len(m)
    out, seen = [], set()
    for v in vs:
        v, n = _shorten(v, room), 1                           # unique after cutting: " 2", " 3", ...
        base = v
        while v.lower() in seen:
            n += 1
            v = base[:room - len(f" {n}")].rstrip() + f" {n}"
        seen.add(v.lower())
        out.append(f"{m} | {v}")
    return out


def collect(paths):
    """[(model name, [(display path, rel name, bytes loader)])]: each zip, folder of files, or file is a pack."""
    import zipfile
    packs = []

    def zip_pack(zpath, data=None):
        import io
        z = zipfile.ZipFile(io.BytesIO(data) if data is not None else zpath)
        mem = [n for n in z.namelist() if n.lower().endswith(EXTS) and "__MACOSX" not in n
               and not Path(n).name.startswith(".")]
        parts = [Path(n).parts for n in mem]
        top = {p[0] for p in parts if len(p) > 1}             # "Pack/x.nam" for every member: drop "Pack/"
        strip = 1 if len(top) == 1 and all(len(p) > 1 for p in parts) else 0
        files = [(f"{zpath.name}:{n}", " ".join(Path(*Path(n).parts[strip:]).with_suffix("").parts),
                  (lambda n=n: z.read(n))) for n in sorted(mem)]
        if files:
            packs.append((Path(zpath.name).stem if strip == 0 else list(top)[0], files))

    def dir_pack(d):
        files = sorted(f for f in d.rglob("*") if f.suffix.lower() in EXTS and not f.name.startswith("."))
        if files:
            packs.append((d.name, [(str(f), " ".join(f.relative_to(d).with_suffix("").parts),
                                    (lambda f=f: f.read_bytes())) for f in files]))

    for p in map(Path, paths):
        if p.is_dir():
            direct = [f for f in p.iterdir() if f.suffix.lower() in EXTS]
            if direct:
                dir_pack(p)                                   # the folder is a pack
                for z in sorted(p.rglob("*.zip")):
                    zip_pack(z)
            else:                                             # a folder of packs: each subfolder / zip
                for sub in sorted(p.iterdir()):
                    if sub.is_dir():
                        for z in sorted(sub.rglob("*.zip")):
                            zip_pack(z)
                        dir_pack(sub)
                    elif sub.suffix.lower() == ".zip":
                        zip_pack(sub)
        elif p.suffix.lower() == ".zip":
            zip_pack(p)
        elif p.suffix.lower() in EXTS:
            packs.append((p.stem, [(str(p), p.stem, (lambda p=p: p.read_bytes()))]))
        else:
            print(f"skip {p}: not a .nam / .wav file, a .zip or a folder")
    return packs


def import_files(paths, dry_run=False):
    """Bulk import (see the module doc). Returns the number saved."""
    plan = []                                                 # (display, name, loader, kind)
    for model, files in collect(paths):
        for kind, ext in (("nam", ".nam"), ("ir", ".wav")):   # a pack's NAMs and its IRs are named apart
            fs = [f for f in files if f[0].lower().endswith(ext)]
            if fs:
                plan += [(f[0], n, f[2], kind) for f, n in zip(fs, pack_names(model, [f[1] for f in fs]))]
    if not plan:
        sys.exit("nothing to import")
    link = None if dry_run else Link()
    have = {k: (link.slots(k) if link else {}) for k in ("nam", "ir")}
    for kind in ("nam", "ir"):
        need = sum(1 for p in plan if p[3] == kind and p[1] not in have[kind].values())
        free = sum(1 for n in range(1, SLOTS + 1) if have[kind].get(n) is None)
        if need > free:
            print(f"note: {need} {kind.upper()} files to import, {free} free {kind.upper()} slots: the last "
                  f"{need - free} won't fit")
    saved = skipped = failed = 0
    for disp, want, load, kind in plan:
        try:
            img, kind, name, desc = file_image(Path(disp.split(":")[-1]), want, load())
        except (ValueError, OSError, UnicodeDecodeError) as e:
            print(f"FAIL  {disp}: {e}")
            failed += 1
            continue
        slots = have[kind]
        if name in slots.values():
            print(f"skip  {disp}: '{name}' is already in {kind.upper()} slot "
                  f"{next(n for n, v in slots.items() if v == name)}")
            skipped += 1
            continue
        free = next((n for n in range(1, SLOTS + 1) if slots.get(n) is None), None)
        if free is None:
            print(f"FULL  {disp}: all {SLOTS} {kind.upper()} slots are used (oslink.py delete N{' ir' if kind == 'ir' else ''})")
            failed += 1
            continue
        print(f"{'would save' if dry_run else 'save'} {disp} -> {kind.upper()} slot {free}: {name} ({desc})", flush=True)
        if not dry_run:
            try:
                link.upload(img)
                link.save(free)
            except RuntimeError as e:
                print(f"FAIL  {disp}: {e}")
                failed += 1
                continue
        slots[free] = name
        saved += 1
    print(f"{saved} {'to save' if dry_run else 'saved'}, {skipped} already there, {failed} failed")
    return saved


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "watch"
    if cmd == "import":
        args = [a for a in sys.argv[2:] if a != "--dry-run"]
        import_files(args, dry_run="--dry-run" in sys.argv)
        return
    fd = open_port()
    if cmd == "watch":
        for l in lines(fd, float(sys.argv[2]) if len(sys.argv) > 2 else 10):
            print(l, flush=True)
    elif cmd == "once":
        for l in lines(fd, 3):
            if l.startswith("t="):
                print(l)
                break
    elif cmd in ("load", "save"):
        os.close(fd)
        slot = int(sys.argv[3]) if cmd == "save" else None
        name_arg = sys.argv[4] if cmd == "save" and len(sys.argv) > 4 else sys.argv[3] if cmd == "load" and len(sys.argv) > 3 else None
        if slot is not None and not 1 <= slot <= SLOTS:
            sys.exit(f"slot must be 1..{SLOTS}")
        try:
            img, kind, name, desc = file_image(sys.argv[2], name_arg)
        except ValueError as e:
            sys.exit(f"can't use {sys.argv[2]}: {e}")
        print(f"{name}: {desc}, {len(img)} bytes")
        link = Link()
        try:
            print(link.upload(img))
            if slot is not None:
                print(link.save(slot))
        except RuntimeError as e:
            sys.exit(str(e))
        return
    elif cmd == "light":
        os.close(fd)
        if len(sys.argv) < 4:
            sys.exit("usage: oslink.py light SLOT FILE.oslt")
        slot, data = int(sys.argv[2]), open(sys.argv[3], "rb").read()
        if not 1 <= slot <= SLOTS:
            sys.exit(f"slot must be 1..{SLOTS}")
        if data[:4] != b"OSLT" or len(data) > LIGHT_MAX:
            sys.exit(f"{sys.argv[3]}: not Light data (tools/namlight.py makes it)")
        link = Link()
        try:
            import zlib
            model = link.nam_slot(slot)
            if model is None:
                sys.exit(f"NAM slot {slot} is empty")
            if data[16:20] != (zlib.crc32(model) & 0xFFFFFFFF).to_bytes(4, "little"):
                sys.exit(f"{sys.argv[3]} was made for another model than the one in slot {slot} "
                         f"(make it from the slot: tools/namlight.py --slot {slot} OUT.oslt)")
            print(link.datawrite(nam_slot_offset(slot - 1) + LIGHT_OFF, data + b"\xff" * (LIGHT_MAX - len(data))))
        except RuntimeError as e:
            sys.exit(str(e))
        return
    elif cmd == "fx":
        os.close(fd)
        link = Link()
        sub = sys.argv[2] if len(sys.argv) > 2 else "list"
        kinds = {"1": "OD/FX", "5": "Mod", "6": "Delay", "7": "Reverb"}
        try:
            if sub == "install":
                print(link.fx_install(Path(sys.argv[3]).read_bytes()))
            elif sub in ("delete", "restore"):
                arg = sys.argv[3] if sub == "delete" else ""
                if sub == "delete" and not arg.isdigit():
                    hit = [m for m in link.fx_list() if m.get("id") == arg and m.get("where") in ("installed", "factory")]
                    if not hit:
                        sys.exit(f"no module {arg!r} on the pedal")
                    arg = hit[-1]["num"]
                r = link.command(f"fx{'del ' + arg if sub == 'delete' else 'restore'}", ("ok", "err"), 10)
                print(r[-1] if r else "no reply")
            else:
                for m in link.fx_list():
                    st = " stereo" if int(m.get("flags", 0)) & 2 else ""
                    print(f"{kinds.get(m.get('kind'), m.get('kind')):7s} {m.get('name', ''):24s} {m.get('where', ''):9s} "
                          f"v{m.get('ver', '?'):3s} {m.get('id', ''):24s} num {m.get('num', ''):>8s} val {m.get('val', ''):>8s} "
                          f"{int(m.get('size', 0)):6,} B{st}")
        except RuntimeError as e:
            sys.exit(str(e))
        return
    elif cmd in ("slots", "delete", "flash"):
        args = sys.argv[2:]
        if cmd == "flash" and args:
            args = [str(int(args[0], 0))]                 # firmware takes decimal; accept 0x...
        os.write(fd, (" ".join([cmd] + args) + "\n").encode())
        for l in lines(fd, 3 if cmd != "delete" else 5):
            if not l.startswith("t="):
                print(l)
                if l.startswith(("ok", "err", "flash id")):
                    break
    elif cmd == "send":
        for c in sys.argv[2:]:
            os.write(fd, (c + "\n").encode())
            for l in lines(fd, 0.6):
                if not l.startswith("t="):
                    print(l)
    os.close(fd)


if __name__ == "__main__":
    main()
