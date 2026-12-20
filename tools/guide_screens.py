#!/usr/bin/env python3
"""Pictures of the pedal's screen for the user guide (docs/guide/images), from the real firmware.

    cd firmware && nix develop -c sh -c 'make OUT=build build/v7-ui.bin && python3 -I ../tools/guide_screens.py'
    ... python3 -I ../tools/guide_screens.py --check     # CI: are they up to date?

It runs the firmware itself (firmware/build/v7-ui.elf, the ARM build) in the emulator the tests use (Unicorn, with
the flash chip modelled), starts it the way main() does, so every setting is at its default, and then uses the pedal
as a player would: presets made with the USB commands, the knob and the buttons through the UI's own input calls.
After each step it reads the framebuffer the UI draws into and saves it as a PNG at twice the screen's 320 x 240.
The PNGs are written by this script (zlib, no metadata), so the same firmware always gives the same bytes. The NAM
model in the slots is open-stomp-lib's test model (tests/test_nam.sh), under made-up names; the IRs are made up.
"""
import json
import math
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tests"))
import nam2os  # noqa: E402
import nuxdfu  # noqa: E402

from elftools.elf.elffile import ELFFile  # noqa: E402
from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc, UcError  # noqa: E402
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_M7  # noqa: E402

OUT = ROOT / "docs" / "guide" / "images"
FX = 0x402A8000                  # FlexSPI
FBA = 0x80000000                 # the framebuffer the UI draws into (RGB565)
STOP = 0x3FF00
BUF, SCR = 0x20230000, 0x20238000
# The slots ("Model | Variant" makes a pack, as Open Stomp Manager names them): made-up names, not real gear's.
NAM_NAMES = ("Brit Crunch | Edge", "Brit Crunch | Drive", "US Clean", "Bass Stack | Clean", "Bass Stack | Grit",
             "High Gain")
IR_NAMES = ("4x12 Vintage | Close", "4x12 Vintage | Room", "2x12 Open Back", "8x10 Bass")


class Pedal:
    """The firmware in the emulator, started as main() starts it (no audio, no USB: the UI, the presets, the flash)."""

    def __init__(self, elf_path, nam_path, tiny=False):
        elf = ELFFile(open(elf_path, "rb"))
        tab = elf.get_section_by_name(".symtab")
        self.sym = {s.name: s["st_value"] for s in tab.iter_symbols()}
        self.size = {s.name: s["st_size"] for s in tab.iter_symbols()}
        self.flash = bytearray(nuxdfu.stand_in())
        mu = self.mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
        for base, size in ((0, 0x40000), (0x20000000, 0x40000), (0x20200000, 0x80000), (0x40000000, 0x10000000),
                           (0xE0000000, 0x100000), (0x9C000000, 0x100000), (0x80000000, 0x200000),
                           (0x80400000, 0x1C00000), (0x600C0000, 0x40000), (0x80200000, 0x100000)):
            mu.mem_map(base, size)
        for seg in elf.iter_segments():
            if seg["p_type"] == "PT_LOAD" and seg["p_filesz"]:
                mu.mem_write(seg["p_paddr"], seg.data())
        for sec in elf.iter_sections():
            if sec.name == ".data":
                mu.mem_write(sec["sh_addr"], sec.data())
            if sec.name in (".bss", ".usbram"):
                mu.mem_write(sec["sh_addr"], bytes(sec["sh_size"]))
        mu.mem_write(0xE000ED88, struct.pack("<I", 0xF << 20))
        self.st = {"lut": list(struct.unpack_from("<64I", self.flash, 0x80)), "unlocked": False, "key": False,
                   "wel": False, "rx": bytearray(), "need": 0, "tx": bytearray(), "prog": None, "cyc": 0}
        mu.mem_write(STOP, b"\x00\xbf\x00\xbf")
        mu.hook_add(UC_HOOK_MEM_READ, self._read, begin=0xE0001004, end=0xE0001007)
        mu.hook_add(UC_HOOK_MEM_READ, self._read, begin=FX, end=FX + 0x17F)
        mu.hook_add(UC_HOOK_MEM_WRITE, self._write, begin=FX, end=FX + 0x400)
        mu.hook_add(UC_HOOK_CODE, lambda uc, a, s, d: uc.emu_stop(), begin=STOP, end=STOP)
        self.usb_host = False
        self.usb_biggest = 0                                  # the longest single write (the reply buffer's use)
        self.usb_out = bytearray()                            # what the firmware writes to USB (tools/pedal_pty.py)
        for name, fn in (("usb_write", self._usb_write), ("usb_connected", self._usb_connected)):
            at = self.sym[name] & ~1                          # (hooks first: later ones miss code already translated)
            mu.hook_add(UC_HOOK_CODE, fn, begin=at, end=at)
        import thumb_it  # (Unicorn's IT-block bug: tests/thumb_it.py)
        thumb_it.install(mu, elf, default=False)
        for i in range((self.sym["__init_array_end"] - self.sym["__init_array_start"]) // 4):
            self.call_addr(self.rd(self.sym["__init_array_start"] + 4 * i))
        self.looper = (0, 0, 0, 0, 140, 0)
        self.dsp = None
        self.drums = (0, 0, 100, 1, 16, 4, 0)
        self.boot(nam_path, tiny)

    # ---- the emulator ----
    def rd(self, a):
        return struct.unpack("<I", self.mu.mem_read(a, 4))[0]

    def wr(self, a, v):
        self.mu.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))

    def setf(self, name, v):
        self.mu.mem_write(self.sym[name], struct.pack("<f", v))

    def getf(self, name):
        return struct.unpack("<f", self.mu.mem_read(self.sym[name], 4))[0]

    def call_addr(self, addr, *args):
        mu = self.mu
        for i, v in enumerate(args):
            mu.reg_write(UC_ARM_REG_R0 + i, v & 0xFFFFFFFF)
        mu.reg_write(UC_ARM_REG_SP, 0x2003F000)
        mu.reg_write(UC_ARM_REG_LR, STOP | 1)
        try:
            mu.emu_start(addr | 1, STOP, timeout=60_000_000)
        except UcError as e:
            sys.exit(f"{addr:#x}: {e} at pc {mu.reg_read(UC_ARM_REG_PC):#x}")
        if mu.reg_read(UC_ARM_REG_PC) != STOP:
            sys.exit(f"{addr:#x}: did not return")
        r = mu.reg_read(UC_ARM_REG_R0)
        return r - (1 << 32) if r & 0x80000000 else r

    def state(self):                                        # ui_state(): "perf", "home:2", ...
        return bytes(self.mu.mem_read(self.call("ui_state"), 24)).split(b"\0")[0].decode()

    def perf(self):                                         # #79: the Performance Home, the knob hidden (HOME goes
        for _ in range(6):                                  # back a step, and toggles it with the chain view: build 145)
            if self.state() == "perf":
                break
            self.call("ui_home_button")
        assert self.state() == "perf", self.state()
        self.tick()

    def call(self, name, *args):
        assert len(args) <= 4, name
        if name not in self.sym:
            sys.exit(f"the firmware has no {name}() any more: update tools/guide_screens.py")
        return self.call_addr(self.sym[name], *args)

    def _usb_write(self, uc, a, size, d):                  # usb_write(s): kept, and returned from
        raw = bytes(uc.mem_read(uc.reg_read(UC_ARM_REG_R0), 4096))
        self.usb_out += raw[:raw.index(0)]
        self.usb_biggest = max(self.usb_biggest, raw.index(0))
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    def _usb_connected(self, uc, a, size, d):              # usb_connected(): only for tools/pedal_pty.py
        uc.reg_write(UC_ARM_REG_R0, int(self.usb_host))
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    def _read(self, uc, acc, a, size, v, d):
        st = self.st
        if a == 0xE0001004:
            st["cyc"] += 100_000
            self.wr(a, st["cyc"])
        elif a == FX + 0xE0:
            self.wr(a, 3)
        elif a == FX:
            self.wr(a, self.rd(a) & ~1)
        elif a == FX + 0x14:
            self.wr(a, (1 << 6 if st["prog"] is not None else 0) | (1 << 5 if len(st["rx"]) >= 8 else 0))
        elif a == FX + 0xF0:
            self.wr(a, (len(st["rx"]) + 7) // 8)
        elif FX + 0x100 <= a < FX + 0x180:
            i = a - (FX + 0x100)
            self.wr(a, int.from_bytes(bytes(st["rx"][i:i + 4]).ljust(4, b"\0"), "little"))

    def _write(self, uc, acc, a, size, v, d):
        st = self.st
        if a == FX + 0x18:
            st["key"] = v == 0x5AF05AF0
        elif a == FX + 0x1C:
            if st["key"]:
                st["unlocked"] = v == 2
            st["key"] = False
        elif FX + 0x200 <= a < FX + 0x300 and st["unlocked"]:
            st["lut"][(a - FX - 0x200) // 4] = v
        elif a == FX + 0xB0 and v & 1:
            self._execute()
        elif a == FX + 0x14:
            if v & (1 << 6) and st["prog"] is not None:
                st["tx"] += bytes(self.mu.mem_read(FX + 0x180, 8))
                if len(st["tx"]) >= st["need"]:
                    addr, wel = st["prog"]
                    if wel:
                        page = addr & ~0xFF
                        for i, b in enumerate(st["tx"][:st["need"]]):
                            self.flash[page + ((addr - page + i) & 0xFF)] &= b
                    st["wel"], st["prog"] = False, None
            if v & (1 << 5):
                del st["rx"][:8]
        elif a == FX + 0xB8 and v & 1:
            st["rx"] = bytearray()

    def _execute(self):
        st = self.st
        addr, ipcr1 = self.rd(FX + 0xA0), self.rd(FX + 0xA4)
        seq, size = (ipcr1 >> 16) & 0xF, ipcr1 & 0xFFFF
        cmd = st["lut"][seq * 4] & 0xFF
        if cmd == 0x06:
            st["wel"] = True
        elif cmd == 0x05:
            st["rx"] += bytes([2 if st["wel"] else 0] * max(size, 1))
        elif cmd == 0x35:
            st["rx"] += bytes([2] * max(size, 1))
        elif cmd == 0x9F:
            st["rx"] += bytes([0x5E, 0x40, 0x18, 0x00])[:size]
        elif cmd == 0x0B:
            st["rx"] += self.flash[addr:addr + size]
        elif cmd == 0x20:
            if st["wel"]:
                self.flash[addr & ~0xFFF:(addr & ~0xFFF) + 0x1000] = b"\xff" * 0x1000
            st["wel"] = False
        elif cmd == 0x02:
            st["need"], st["tx"], st["prog"] = size, bytearray(), (addr, st["wel"])

    # ---- the pedal ----
    def boot(self, nam_path, tiny):
        s = self.sym
        if tiny:
            self.wr(s["hw_model"], 3)
            self.wr(s["tiny"], 1)
        assert self.call("lcd_framebuffer_on")                # main(): draw off-screen; find the fonts
        assert self.call("res_ok"), "the fonts aren't where the firmware looks for them"
        assert self.call("flash_init") == 0
        self.wr(s["flash_ok"], 1)
        if "fxreg_build" in s:                                # v77: the effect types the pedal knows (its module store
            for a in range(0x700000, 0x900000, 0x1000):        # starts empty here)
                self.flash[a:a + 0x1000] = b"\xff" * 0x1000
            self.call("fxreg_build")
        self.slots(nam_path)
        self.call("scan_slots", s["pk_nam"])
        self.call("scan_slots", s["pk_ir"])
        self.call("x_init")                                   # main(): the copies, then the keys' defaults
        for k in range(self.size["keys"] // 20):              # keys[]: {key, v, lo, hi, od}: 20 bytes
            v = self.rd(s["keys"] + 20 * k + 4)
            self.mu.mem_write(s["key_default"] + 4 * k, bytes(self.mu.mem_read(v, 4)))
        self.wr(s["keys_ready"], 1)
        self.call("scenes_reset")
        self.call("bind_init")
        self.call("settings_defaults")
        self.call("presets_scan")
        self.call("settings_load")
        self.call("midi_masks")
        self.call("groups_order")
        self.call("cc_rows_build")
        self.call("pd_rebuild")                               # (build 124: Settings > Expression Pedal)
        self.call("ublk_build")
        self.call("ui_init", s["ublk"], self.size["ublk"] // (self.size["blocks"] // 8))
        self.call("ui_set_presets", s["ui_p"])
        self.call("ui_set_scene_go", s["scene_dial"])
        self.call("ui_set_chain", s["chain_pos"])
        self.call("ui_set_settings", s["groups"], self.size["groups"] // 36)   # (build 104: every group; struct ui_group 36 bytes)
        self.call("ui_set_defaults", s["set_isdef"])
        self.call("pp_init")                                  # (build 122: the Preset page's groups)
        self.call("ui_set_preset_page", s["preset_page"], 5)   # (build 125: the page, the CC editor, Add a Pedal, Calibrate, Footswitch)
        self.call("ui_set_press_hook", s["xk_press"])         # (build 123: Add Control's press)
        if tiny:
            self.call("ui_set_menu", s["menu_page"])
        self.call("ui_set_info", s["info_line"])
        self.call("prefs_apply")
        self.call("theme_apply")
        self.call("ui_input", 0, 0, 0)
        self.tick()

    def slots(self, nam_path):
        """Amp models and cab IRs, as Open Stomp Manager saves them ("Model | Variant" makes a pack)."""
        o = json.loads(Path(nam_path).read_text())
        for i, name in enumerate(NAM_NAMES):
            blob, _, loud, _ = nam2os.build_blob(o, name)
            self.save_slot(nam2os.SLOT_KIND_NAM, i, nam2os.slot_image(nam2os.SLOT_KIND_NAM, blob, name, loud))
        for i, (name, tone) in enumerate(zip(IR_NAMES, (0.86, 0.9, 0.8, 0.84))):
            n = 2048                                          # a decaying, filtered click: enough to load and show
            h = [(tone ** (k / 8)) * math.cos(k * 0.7) for k in range(n)]
            blob = b"OSIR" + struct.pack("<IIf", 1, n, 48000.0) + struct.pack(f"<{n}f", *h)
            self.save_slot(nam2os.SLOT_KIND_IR, i, nam2os.slot_image(nam2os.SLOT_KIND_IR, blob, name, -20.0))

    def save_slot(self, kind, i, img):
        self.mu.mem_write(BUF, img)
        r = self.call("slot_save", kind, i, BUF, len(img))
        assert r == 0, f"slot_save({kind}, {i}): {r}"

    def cmd(self, text):
        """A USB command, as Open Stomp Manager sends it (the reply is ignored)."""
        self.mu.mem_write(BUF, text.encode() + b"\0")
        self.call("command", BUF)
        self.tick()

    def tick(self):
        """What the main loop does for the screen between inputs."""
        s = self.sym
        self.call("chain_normalize")                          # (the main loop: positions -> the chain; the
        self.call("chain_poll")                               # screen told a Free chain's, adding blocks)
        if self.rd(s["preset_settle"]):
            self.call("preset_settled")
        for pk in ("pk_nam", "pk_ir"):
            self.call("pk_groups", s[pk])
            self.call("pk_rows_in", s[pk])
            self.call("pk_rows_out", s[pk])
        if "tv_poll" in s:
            self.call("tv_poll")                              # v77: the effect blocks' Type rows
        self.mu.mem_write(SCR, struct.pack("<BBBxHHH", *self.looper))
        self.call("ui_set_looper", SCR)
        run, beat, bpm, pat, steps, per_beat, now = self.drums
        self.mu.mem_write(SCR + 64, struct.pack("<BBHBBBBI", run, beat, bpm, pat, steps, per_beat, now, s["drums_mark"] | 1))
        self.call("ui_set_drums", SCR + 64)
        self.call("theme_apply")
        self.call("prefs_apply")
        self.mu.mem_write(SCR + 128, struct.pack("<iiBBBBBBxx", 78, 3950, 0, 0, 0, 0, 0, 0))   # on battery, 78 %
        self.call("ui_power", SCR + 128)
        self.call("ui_refresh")
        self.call("ui_footer", self.dsp_load())

    def dsp_load(self):
        """A DSP load to show: about what the pedal shows for these blocks (Amp ~50 %, Cab ~20 %, the rest little)."""
        if self.dsp is not None:
            return self.dsp
        on = lambda k: k in self.sym and self.getf(k) > 0.5
        return 40 + 480 * on("amp_on") + 180 * on("cab_on") + 60 * on("rev_on") + 30 * on("drive_on")

    def ui(self, turn=0, press=0, back=0, n=1):
        for _ in range(n):
            self.call("ui_input", turn, press, back)
            self.tick()

    def png(self):
        fb = bytes(self.mu.mem_read(FBA, 320 * 240 * 2))
        rgb = bytearray()
        for (p,) in struct.iter_unpack("<H", fb):
            rgb += bytes((((p >> 11) & 31) * 255 // 31, ((p >> 5) & 63) * 255 // 63, (p & 31) * 255 // 31))
        return png(320, 240, bytes(rgb))


def png(w, h, rgb, scale=2):
    rows = []
    for y in range(h):
        line = rgb[y * w * 3:(y + 1) * w * 3]
        wide = b"".join(line[x * 3:x * 3 + 3] * scale for x in range(w))
        rows.extend([b"\0" + wide] * scale)

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    head = struct.pack(">IIBBBBB", w * scale, h * scale, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")


# Instances (main.c chain_name): the eight, then the copies, then the Wah.
GATE, DRIVE, AMP, CAB, EQ, MOD, DELAY, REV, DRIVE2, DRIVE3, EQ2, EQ3, MOD2, MOD3, DELAY2, DELAY3, REV2, WAH, SPLIT = range(19)
THEMES = ("midnight", "graphite", "ocean", "forest", "ember", "violet", "amber-terminal", "slate")


def presets(p):
    """The presets in the pictures, made as a player would: a new preset in an empty slot, its blocks set, saved."""
    def make(slot, name, free, chain, keys):
        assert p.call("p_create", slot - 1, free) == 0, f"p_create {slot}"
        if chain:
            p.cmd("chain " + ",".join(chain))
        for k, v in keys.items():
            p.cmd(f"{k} {v}")
        p.cmd(f"preset_save {slot} {name}")

    # od_type: Drive, Red Comp, RS Comp, Yellow Dist, Boost RC, Boost AC, Red Drive, Cruncher, Face Fuzz, ST Drive;
    # mod_type: Chorus .. Detune (8); delay_type: Digital, Analog, Tape, Mod, Reverse; rev_type: Room, Hall, Plate,
    # Spring, Shimmer; eq_type: Parametric, Graphic 6, Graphic 10; amp_model / cab_ir: the slot (0 = the first)
    make(1, "Clean Sparkle", 0, None, {"amp_model": 2, "cab_ir": 2, "drive": 0, "eq": 1, "eq_treble": 3, "mod": 1,
                                        "mod_type": 0, "delay": 1, "delay_ms": 420, "rev": 1, "rev_type": 2})
    make(2, "Bass Grit", 0, None, {"amp_model": 4, "cab_ir": 3, "od_type": 9, "eq": 1, "eq_type": 1, "eq6_500": -3,
                                    "eq6_2.5k": 2})
    make(3, "Crunch Rhythm", 0, None, {"amp_model": 0, "cab_ir": 0, "od_type": 4, "rev": 1, "rev_type": 0})
    make(4, "Big Lead", 1, ["wah", "gate", "drive", "drive2", "amp", "cab", "eq", "mod", "delay", "delay2", "rev"],
         {"wah": 0, "drive2": 1, "eq": 1, "mod": 1, "delay": 1, "rev": 1, "od_type": 6, "drive2_type": 4, "amp_model": 1, "cab_ir": 0, "eq_mid": 3, "eq_mid_hz": 900,
          "eq_lcut": 80, "eq_hcut": 7500, "mod_type": 8, "delay_type": 2, "delay_ms": 380, "delay2": 0,
          "delay2_type": 0, "rev_type": 1})
    make(7, "Ambient Swell", 1, ["gate", "amp", "cab", "mod", "delay", "rev"],
         {"mod": 1, "delay": 1, "rev": 1, "amp_model": 2, "cab_ir": 2, "mod_type": 0, "delay_type": 3, "delay_ms": 520, "rev_type": 4})
    make(8, "Fuzz Lead", 0, None, {"amp_model": 5, "cab_ir": 1, "od_type": 8, "delay": 1, "delay_type": 1})


def screens(elf, nam):
    """Every picture: name -> PNG bytes."""
    out = {}
    p = Pedal(elf, nam)

    def shot(name):
        p.tick()
        out[name] = p.png()

    def perf():
        p.perf()

    def home():                                             # the chain view: its strip pressed (as a player opens it)
        perf()
        p.ui(press=1); p.ui(turn=30); p.ui(press=1)
        p.tick()

    def load(n):
        p.cmd(f"preset {n}")
        home()
        p.ui(turn=-30)                                      # (the preset's name selected, as after loading it)

    def page(b):                                            # a block's page, as pressing it on Home opens it
        p.call("ui_home_button")
        p.call("ui_select", b)
        p.ui(press=1)

    presets(p)

    # #79: the Performance Home, its knob on the chain strip
    p.cmd("preset 4"); perf(); shot("home-performance")
    p.ui(press=1); p.ui(turn=30); shot("home-performance-chain")

    # Home: a free chain, a fixed one, and moving around
    load(4)
    shot("home")
    p.call("ui_select", AMP); shot("home-block-selected")
    p.call("ui_hold"); p.ui(turn=-1); shot("home-moving"); p.ui(back=1)
    load(1)
    shot("home-fixed")
    load(7)
    shot("home-free-6")

    # a block's page
    load(4)
    page(DRIVE); shot("odfx-page")
    p.ui(turn=1); p.ui(press=1); p.ui(turn=6); shot("odfx-editing"); p.ui(press=1)   # (build 154: the first dial)
    page(AMP); shot("amp-page")
    p.ui(turn=3); shot("amp-normalize")                    # (#98: the knob on Normalize: the line under the dials)
    def dset(name, v):                                     # (build 154: a setting, applied)
        p.setf(name, v); p.call("prefs_apply")
    dset("s_dial_pos", 1); page(AMP); shot("amp-page-dials-bottom"); dset("s_dial_pos", 0)
    dset("s_dials", 1); page(AMP); shot("amp-page-sliders"); dset("s_dials", 0)
    page(CAB); shot("cab-page")
    page(EQ); shot("eq-parametric")
    page(MOD); shot("mod-detune")
    page(DELAY); shot("delay-tape")
    load(7)
    page(REV); shot("reverb-shimmer")
    load(2)
    p.cmd("eq_type 2")
    for k, v in (("eq10_62", 3), ("eq10_125", 2), ("eq10_500", -2), ("eq10_2k", 2), ("eq10_4k", 3), ("eq10_8k", 4)):
        p.cmd(f"{k} {v}")
    page(EQ); shot("eq-graphic10")
    home()
    p.call("ui_page_button", p.sym["geq_block"]); shot("global-eq")

    # presets and scenes
    load(4)
    home(); p.ui(turn=-30); p.ui(press=1); shot("presets"); p.ui(back=1)
    home(); p.call("ui_save_button"); p.tick(); p.ui(turn=1); shot("save-list")
    p.call("ui_save_button"); p.tick(); shot("name-page"); p.ui(back=1); p.ui(back=1)
    home(); p.ui(turn=-30); p.ui(turn=1); p.ui(press=1); shot("preset-page"); home()

    # build 124 (#66): Settings > Expression Pedal: a MIDI pedal (CC 11, two states, a button on CC 64 stepping
    # through them) and a MIDI footswitch (a note); the pedal's page
    def setfa(name, i, v):
        p.mu.mem_write(p.sym[name] + 4 * i, struct.pack("<f", v))
    setfa("s_pd", 0, 3 + 128 + 11); setfa("s_pn", 0, 2); setfa("s_pb", 0, 3 + 128 + 64); setfa("s_pa", 0, 0)
    setfa("s_pd", 1, 2); setfa("s_pb", 2, 3 + 4096 + 128 + 60); setfa("s_pa", 2, 1)
    for c in ("cc set g 128 delay_mix", "cc set g 128 rev_mix 20 60", "cc set g 129 volume_pedal", "cc set g 162 mod"):
        p.cmd(c)
    p.call("pd_rebuild")
    p.mu.mem_write(p.sym["pdr"], struct.pack("<f", 0.57))   # (pdr[0].pos: the pedal moved)
    p.call("ui_sys_button"); p.call("ui_settings_at", p.sym["exp_rows"], 0, 1); shot("settings-expression")
    p.ui(press=1); shot("pedal-page"); p.ui(turn=6); shot("pedal-page-2")
    # build 125: its Calibrate, rocked from CC 4 to CC 121 (pdr[0].raw: 72, now)
    p.call("ui_settings_at", p.sym["pd_rows"], 0, 3); p.ui(press=1)
    p.mu.mem_write(p.sym["pdr"] + 12, struct.pack("<i", 72))
    p.mu.mem_write(p.sym["pc_lo"], struct.pack("<i", 4)); p.mu.mem_write(p.sym["pc_hi"], struct.pack("<i", 121))
    shot("pedal-calibrate"); p.ui(back=1)
    for i in range(2):
        setfa("s_pd", i, 0); setfa("s_pn", i, 1); setfa("s_pb", 2 * i, 0); setfa("s_pa", 2 * i, 1)
    p.cmd("cc clear g"); p.call("pd_rebuild"); home()
    p.cmd("scene 3"); p.cmd("delay2 1"); p.cmd("mod 0")
    home(); shot("home-scene-3")
    p.cmd("scene 1")

    # footswitch modes
    load(1)
    for mode, name in ((0, "mode-presets"), (2, "mode-stomp")):
        p.setf("s_fs_mode", mode); home(); shot(name)
    p.setf("s_fs_mode", 0)

    # the tuner, the looper, the drums
    p.call("tuner_set", 1)
    p.call("ui_tuner_open")
    for name, note, cents, hz in (("tuner", 28, -0.6, 41.19), ("tuner-flat", 33, -7.4, 54.76)):
        p.mu.mem_write(SCR + 192, struct.pack("<BBhfffB3x", 1, 1, note, cents, hz, 440.0, 0))
        p.call("ui_tuner_draw", SCR + 192, 1000)
        out[name] = p.png()
    p.call("tuner_set", 0)
    load(4)
    p.call("chord_fire", 1)
    p.setf("s_loop_on", 1)
    p.looper = (1, 0, 160, 7, 140, 74); shot("looper-recording")
    p.looper = (2, 0, 96, 7, 140, 74); shot("looper-playing")
    home()
    p.looper = (0, 0, 0, 0, 140, 0); p.setf("s_loop_on", 0)
    p.call("chord_fire", 0)
    p.setf("s_dr_run", 1)
    p.drums = (1, 2, 100, 1, 16, 4, 4); p.setf("s_dr_pat", 1); shot("drums")
    p.drums = (1, 2, 100, 10, 12, 3, 3); p.setf("s_dr_pat", 10); shot("drums-blues")
    p.drums = (0, 0, 100, 1, 16, 4, 0); p.setf("s_dr_pat", 1); p.setf("s_dr_run", 0)
    home()

    # the themes
    load(4)
    for i, name in enumerate(THEMES):
        p.setf("set_theme", i); home(); shot(f"theme-{name}")
    p.setf("set_theme", 0)

    # build 92 (#19): the Mixer and the level meters (Settings > Display > Level meters): peaks as the audio interrupt
    # leaves them, read twice 0.3 s apart (a louder moment first: the peak-hold ticks above the bars)
    def meters(db, ms=50000):
        p.call("meters_poll", ms - 1000)                     # (the main loop's first pass: the meters at rest)
        p.setf("s_meters", 1); p.call("meters_poll", ms - 500)
        for t, lift in ((ms, 4.0), (ms + 300, 0.0)):
            for k, v in db.items():
                p.mu.mem_write(p.sym["mtr_pk"] + 4 * k, struct.pack("<f", 10 ** ((v + lift) / 20) if v > -90 else 0.0))
            p.call("meters_poll", t)
    hdr = (ROOT / "firmware/dsp/os_dsp.h").read_text()     # (os_dsp.h DSP_INST = DSP_BLOCKS + DSP_NX: build 139 21)
    INST = sum(int(re.search(rf"#define {d}\s+(\d+)", hdr).group(1)) for d in ("DSP_BLOCKS", "DSP_NX"))
    # (DSP_MTR_CHAIN = 2 * INST, then
    IN, PLAY, LOOP, DRUMS = 2 * INST + 1, 2 * INST + 2, 2 * INST + 3, 2 * INST + 4   # main.c's MTR_IN ..)
    chain = {0: (-14, -15), 2: (-15, -9), 3: (-9, -13), 5: (-13, -12), 6: (-12, -10), 7: (-10, -7)}   # gate amp cab mod delay rev
    lv = {IN: -14, 2 * INST: -7, PLAY: -21, LOOP: -99, DRUMS: -17}
    for i, (a_, b_) in chain.items():
        lv[2 * i], lv[2 * i + 1] = a_, b_
    load(7)
    p.cmd("p_vol -3"); p.cmd("preset_save 7 Ambient Swell")
    meters(lv); home(); shot("home-meters")
    page(AMP); shot("block-meters")
    p.call("ui_page_button", p.sym["mixer_page"]); shot("mixer")
    p.setf("s_meters", 0); p.call("meters_poll", 51000)
    p.call("ui_page_button", p.sym["mixer_page"]); home()

    # last (its slot would show in the other pictures' footers): a new, empty Free chain
    assert p.call("p_create", 9, 1) == 0
    p.dsp = 40
    home(); p.ui(turn=-30); shot("home-free-empty")
    p.ui(turn=30); p.ui(press=1); p.ui(turn=5); shot("add-block-list")
    p.ui(back=1)

    # build 83: the Split (made after the others too: its slot in no other picture's footer)
    assert p.call("p_create", 11, 1) == 0
    p.cmd("chain gate,amp,cab,split,delay,delay2,rev")
    for k, v in (("gate", 1), ("amp", 1), ("cab", 1), ("split", 1), ("delay", 1), ("delay2", 1), ("rev", 1),
                 ("row_delay", 1), ("row_delay2", 2), ("delay_type", 2), ("delay_ms", 350), ("delay2_k4", 520),
                 ("rev_type", 1), ("amp_model", 1), ("cab_ir", 0)):
        p.cmd(f"{k} {v}")
    p.cmd("preset_save 12 Wide Delays")
    p.dsp = None
    p.cmd("preset 12"); perf(); shot("home-performance-split")
    load(12); p.call("ui_select", SPLIT); shot("home-split-tile")
    p.ui(press=1); shot("home-split-view")
    p.ui(turn=-2); p.ui(press=1); shot("split-page")
    page(DELAY2); p.ui(turn=30); p.ui(turn=-2); shot("split-path-row")
    home()

    # build 104: Settings: the cards, a card's page, MIDI > Incoming with a mapping, Developer > Pin Monitor
    home(); p.call("ui_sys_button"); shot("settings-home")
    p.ui(press=1); shot("settings-footswitches"); p.ui(back=1)
    p.cmd("cc set g 20 delay_mix 20 80"); p.call("cc_rows_build")
    p.ui(turn=6); p.ui(press=1); p.ui(turn=2); p.ui(press=1); p.ui(turn=30); shot("settings-midi-incoming")
    p.cmd("cc clear g"); p.ui(back=1); p.ui(back=1)
    p.ui(turn=30); p.ui(press=1); p.ui(press=1); p.call("pins_poll", 1000); p.call("pins_poll", 2000); shot("settings-pin-monitor")
    home()
    # the Tiny Stomp: its menu instead of the buttons
    t = Pedal(elf, nam, tiny=True)
    presets(t)
    t.cmd("preset 4"); t.perf(); t.ui(press=1); t.ui(turn=-30)
    t.tick(); out["tiny-home"] = t.png()
    t.ui(press=1)
    t.tick(); out["tiny-menu"] = t.png()
    return out


def main():
    check = "--check" in sys.argv[1:]
    elf = ROOT / "firmware" / "build" / "v7-ui.elf"
    if not elf.exists():
        sys.exit(f"no {elf}: build the firmware first (cd firmware && make OUT=build build/v7-ui.bin)")
    nam = subprocess.run([str(ROOT / "tests" / "test_nam.sh")], capture_output=True, text=True, check=True).stdout.strip()
    pics = screens(elf, nam)
    if "--to" in sys.argv:                                   # (trying it out: write them somewhere else)
        to = Path(sys.argv[sys.argv.index("--to") + 1])
        to.mkdir(parents=True, exist_ok=True)
        for name, img in pics.items():
            (to / f"{name}.png").write_bytes(img)
        print(f"{len(pics)} pictures in {to}")
        return
    OUT.mkdir(parents=True, exist_ok=True)
    stale = []
    for name, img in pics.items():
        dst = OUT / f"{name}.png"
        if dst.exists() and dst.read_bytes() == img:
            continue
        stale.append(name)
        if not check:
            dst.write_bytes(img)
    extra = sorted(f.name for f in OUT.glob("*.png") if f.stem not in pics)
    if check:
        if stale or extra:
            print("docs/guide/images is out of date: run tools/guide_screens.py", file=sys.stderr)
            for n in stale:
                print(f"  changed or missing: {n}.png", file=sys.stderr)
            for f in extra:
                print(f"  not drawn any more: {f}", file=sys.stderr)
            sys.exit(1)
        print(f"docs/guide/images: all {len(pics)} pictures up to date")
    else:
        print(f"docs/guide/images: {len(stale)} of {len(pics)} written" + (f"; not drawn any more: {', '.join(extra)}" if extra else ""))


if __name__ == "__main__":
    main()
