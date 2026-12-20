"""Run the firmware's real flash driver and slot store against an emulated FlexSPI + NOR flash.

    python3 -I tests/emu_flash.py firmware/build/v7-ui.elf [flash-image.bin]

The FlexSPI model implements what the driver uses (LUT with key/lock, IP commands, TX/RX FIFOs with
an 8-byte watermark, STS0 idle, MCR0 soft reset). The NOR model follows the chip's rules: commands
taken from the LUT (0x06 WREN, 0x05 status, 0x9F JEDEC, 0x0B read, 0x20 4K erase, 0x02 page
program); erase/program need WEL; erase sets FF; program only clears bits and wraps in its page.
Every erase/program is logged. The flash starts as the pedal's image (logs/current-flash.bin), or without it (the
owner's read-back, private) as a stand-in: erased, with a boot literal and a unit config (nuxdfu.stand_in). The two
checks against SORAN's own flash tables need images/app1_master.bin (vendor, private) and are skipped without it.
"""
import os
import re
import struct
import sys
import zlib
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import (UC_ARCH_ARM, UC_HOOK_BLOCK, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS,
                     UC_MODE_THUMB, Uc, UcError)
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R3, UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_M7

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import nam2os  # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parent))

FX = 0x402A8000
elf_path = sys.argv[1]
image_path = sys.argv[2] if len(sys.argv) > 2 else "logs/current-flash.bin"
# the NAM model saved into slots (an A2 SlimmableContainer): open-stomp-lib's test model, which tests/run_all.sh
# downloads (at a pinned commit, checked) and passes as OS_TEST_NAM
TEST_NAM = os.environ.get("OS_TEST_NAM") or sys.exit("emu_flash needs an A2 .nam model: set OS_TEST_NAM "
                                                     "(tests/run_all.sh downloads open-stomp-lib's test model)")
if len(sys.argv) > 2 or Path(image_path).exists():
    FLASH0 = bytearray(Path(image_path).read_bytes())
else:
    import nuxdfu  # noqa: E402  (tools/: a stand-in for the pedal's flash)
    FLASH0 = bytearray(nuxdfu.stand_in())
    print("note: no logs/current-flash.bin: the flash starts as a stand-in (erased, boot literal, unit config)")
assert len(FLASH0) == 0x1000000
flash = bytearray(FLASH0)
if Path("images/app1_master.bin").exists():
    _IMG = Path("images/app1_master.bin").read_bytes()
    STOCK_LUT = list(struct.unpack_from("<32I", _IMG, 0x2FD1C))    # stock's generic table
    STOCK_LIVE = list(struct.unpack_from("<32I", _IMG, 0x2FF1C))   # the quad table stock runs (live capture)
else:
    STOCK_LUT = STOCK_LIVE = None                                    # (SORAN's image: private)

elf = ELFFile(open(elf_path, "rb"))
sym = {s.name: s["st_value"] for s in elf.get_section_by_name(".symtab").iter_symbols()}
mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
for base, size in ((0, 0x40000), (0x20000000, 0x40000), (0x20200000, 0x80000), (0x40000000, 0x10000000),
                   (0xE0000000, 0x100000), (0x9C000000, 0x100000),   # the LCD's DBI window (ui_message)
                   (0x80000000, 0x200000), (0x80400000, 0x1C00000)):   # SDRAM (v34: the delay line; v45: the looper)
    mu.mem_map(base, size)
mu.mem_map(0x600C0000, 0x40000)                         # v48: the resource area (fonts), read in place (v68: 0x600C0000)
mu.mem_map(0x80200000, 0x100000)                        # v48: the tuner's SDRAM (also the Bluetooth rings)
for seg in elf.iter_segments():
    if seg["p_type"] == "PT_LOAD" and seg["p_filesz"]:
        mu.mem_write(seg["p_paddr"], seg.data())
for sec in elf.iter_sections():
    if sec.name == ".data":
        mu.mem_write(sec["sh_addr"], sec.data())
    if sec.name in (".bss", ".usbram"):
        mu.mem_write(sec["sh_addr"], bytes(sec["sh_size"]))
mu.mem_write(0xE000ED88, struct.pack("<I", 0xF << 20))

rd = lambda a: struct.unpack("<I", mu.mem_read(a, 4))[0]
wr = lambda a, v: mu.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))

st = {"lut": [0] * 64, "lut_unlocked": False, "lutkey": False, "wel": False, "rx": bytearray(),
      "tx_need": 0, "tx": bytearray(), "tx_cmd": None, "intr": 0, "ops": [], "lut_locked_writes": 0,
      "cyc": 0, "cmds": 0}
LUT_OPS = {0x01: "CMD", 0x02: "ADDR", 0x0C: "DUMMY", 0x09: "READ", 0x08: "WRITE", 0x00: "STOP"}


def decode(seq):
    ins = []
    for w in st["lut"][seq * 4:seq * 4 + 4]:
        for half in (w & 0xFFFF, w >> 16):
            op, opr = (half >> 10) & 0x3F, half & 0xFF
            if op == 0 and opr == 0:
                return ins
            ins.append((LUT_OPS.get(op, f"op{op:#x}"), opr))
    return ins


def execute():
    st["cmds"] += 1
    addr, ipcr1 = rd(FX + 0xA0), rd(FX + 0xA4)
    seq, size = (ipcr1 >> 16) & 0xF, ipcr1 & 0xFFFF
    ins = decode(seq)
    if not ins or ins[0][0] != "CMD":
        raise AssertionError(f"sequence {seq} has no command: {ins}")
    cmd = ins[0][1]
    kinds = [k for k, _ in ins]
    if cmd == 0x06:
        st["wel"] = True
    elif cmd == 0x05:
        st["rx"] += bytes([(2 if st["wel"] else 0)] * max(size, 1))
    elif cmd == 0x35:
        st["rx"] += bytes([0x02] * max(size, 1))                  # SR2: QE set, as stock leaves it
    elif cmd == 0x9F:
        st["rx"] += bytes([0x5E, 0x40, 0x18, 0x00])[:size]
    elif cmd == 0x0B:
        assert "ADDR" in kinds and ("DUMMY", 8) in ins, ins
        st["rx"] += flash[addr:addr + size]
    elif cmd == 0x20:
        assert "ADDR" in kinds
        st["ops"].append(("erase", addr, 0x1000, st["wel"]))
        if st["wel"]:
            a = addr & ~0xFFF
            flash[a:a + 0x1000] = b"\xff" * 0x1000
        st["wel"] = False
    elif cmd == 0x02:
        assert "WRITE" in kinds
        st["tx_need"], st["tx"], st["tx_cmd"] = size, bytearray(), (addr, st["wel"])
    else:
        raise AssertionError(f"unexpected flash command {cmd:#x} (seq {seq})")


def finish_program():
    addr, wel = st["tx_cmd"]
    data = st["tx"][:st["tx_need"]]
    st["ops"].append(("program", addr, len(data), wel))
    if wel:
        page = addr & ~0xFF
        for i, b in enumerate(data):
            a = page + ((addr - page + i) & 0xFF)
            flash[a] &= b
    st["wel"] = False
    st["tx_cmd"] = None


def on_read(uc, acc, a, size, v, d):
    if a == 0xE0001004:
        st["cyc"] += 100_000
        wr(a, st["cyc"])
    elif a == FX + 0xE0:
        wr(a, 3)                                            # STS0: idle
    elif a == FX + 0x00:
        wr(a, rd(a) & ~1)                                   # MCR0 soft reset done
    elif a == FX + 0x14:
        f = st["intr"]
        if st["tx_cmd"] is not None:
            f |= 1 << 6                                     # IPTXWE: room in TX FIFO
        if len(st["rx"]) >= 8:
            f |= 1 << 5                                     # IPRXWA
        wr(a, f)
    elif a == FX + 0xF0:
        wr(a, (len(st["rx"]) + 7) // 8)                     # IPRXFSTS.FILL (64-bit entries)
    elif FX + 0x100 <= a < FX + 0x180:
        i = a - (FX + 0x100)
        wr(a, int.from_bytes(bytes(st["rx"][i:i + 4]).ljust(4, b"\0"), "little"))


def on_write(uc, acc, a, size, v, d):
    if a == FX + 0x18:
        st["lutkey"] = v == 0x5AF05AF0
    elif a == FX + 0x1C:
        if st["lutkey"]:
            st["lut_unlocked"] = v == 2
        st["lutkey"] = False
    elif FX + 0x200 <= a < FX + 0x300:
        i = (a - FX - 0x200) // 4
        if st["lut_unlocked"]:
            st["lut"][i] = v
        else:
            st["lut_locked_writes"] += 1
    elif a == FX + 0xB0 and v & 1:
        execute()
    elif a == FX + 0x14:
        if v & (1 << 6) and st["tx_cmd"] is not None:     # push 8 bytes from TFDR
            st["tx"] += bytes(mu.mem_read(FX + 0x180, 8))
            if len(st["tx"]) >= st["tx_need"]:
                finish_program()
        if v & (1 << 5):                                    # pop 8 bytes
            del st["rx"][:8]
    elif a == FX + 0xB8 and v & 1:
        st["rx"] = bytearray()
    elif a == FX + 0xBC and v & 1:
        pass


STOP = 0x3FF00
mu.mem_write(STOP, b"\x00\xbf\x00\xbf")
# (only where on_read does something: a hook on every read sends each load through Python, ~10x slower)
mu.hook_add(UC_HOOK_MEM_READ, on_read, begin=0xE0001004, end=0xE0001007)
mu.hook_add(UC_HOOK_MEM_READ, on_read, begin=FX, end=FX + 0x17F)
mu.hook_add(UC_HOOK_MEM_WRITE, on_write, begin=FX, end=FX + 0x400)
mu.hook_add(UC_HOOK_CODE, lambda uc, a, s, d: uc.emu_stop() if a == STOP else None, begin=STOP, end=STOP)
import thumb_it  # noqa: E402  (Unicorn's IT-block bug)
thumb_it.install(mu, elf, default=False)       # (not needed here: tests/thumb_it.py)
# boot LUT (FCFB) as the boot ROM leaves it
fcfb = struct.unpack_from("<64I", FLASH0, 0x80)
st["lut"] = list(fcfb)


def call(name, *args):
    regs = [UC_ARM_REG_R0 + i for i in range(4)]
    for r, v in zip(regs, args):
        mu.reg_write(r, v & 0xFFFFFFFF)
    sp = 0x2003F000 - ((4 * max(0, len(args) - 4) + 7) & ~7)      # (AAPCS: a 5th argument on goes on the stack)
    for i, v in enumerate(args[4:]):
        mu.mem_write(sp + 4 * i, struct.pack("<I", v & 0xFFFFFFFF))
    mu.reg_write(UC_ARM_REG_SP, sp)
    mu.reg_write(UC_ARM_REG_LR, STOP | 1)
    try:
        mu.emu_start(sym[name] | 1, STOP, timeout=60_000_000)     # (a hang guard: no count=, tests/thumb_it.py)
    except UcError as e:
        regs = " ".join(f"r{i}={mu.reg_read(UC_ARM_REG_R0 + i):#x}" for i in range(4))
        sp = mu.reg_read(UC_ARM_REG_SP)
        code = [hex(w) for w in struct.unpack("<128I", mu.mem_read(sp, 512)) if 0x200 < w < 0x30000 and w & 1][:12]
        sys.exit(f"{name}: {e} at pc {mu.reg_read(UC_ARM_REG_PC):#x} lr {mu.reg_read(UC_ARM_REG_LR):#x} {regs}; "
                 f"code addresses on the stack: {' '.join(code)}")
    if mu.reg_read(UC_ARM_REG_PC) != STOP:
        sys.exit(f"{name}: did not return within 60 s (pc {mu.reg_read(UC_ARM_REG_PC):#x})")
    r = mu.reg_read(UC_ARM_REG_R0)
    return r - (1 << 32) if r & 0x80000000 else r


for i in range((sym["__init_array_end"] - sym["__init_array_start"]) // 4):
    mu.reg_write(UC_ARM_REG_SP, 0x2003F000)
    mu.reg_write(UC_ARM_REG_LR, STOP | 1)
    mu.emu_start(rd(sym["__init_array_start"] + 4 * i) | 1, STOP, timeout=10_000_000)

# v35: the UI draws into the SDRAM framebuffer and lcd.c sends only changed pixels, by DMA (eDMA channel 0). A panel
# model (window, RAMWR) and a DMA model (lcd.c's one-minor-loop software start); after every UI call the sends are
# run to the end and the panel must equal the framebuffer: nothing changed is ever left unsent.
TCD0 = 0x400E9000
panel = {"cmd": None, "args": [], "x0": 0, "x1": 319, "y0": 0, "y1": 239, "x": 0, "y": 0, "px": bytearray(320 * 240 * 2),
         "done": False, "dma": [0, 0], "checks": 0, "bad": []}


def panel_pixel(v):
    if panel["y"] <= panel["y1"]:
        o = 2 * (panel["y"] * 320 + panel["x"])
        panel["px"][o:o + 2] = struct.pack("<H", v)
    panel["x"] += 1
    if panel["x"] > panel["x1"]:
        panel["x"] = panel["x0"]; panel["y"] += 1


def on_lcd(uc, acc, a, size, v, d):
    if a == 0x9C020000:
        panel["cmd"], panel["args"] = v & 0xFF, []
        if panel["cmd"] == 0x2C:
            panel["x"], panel["y"] = panel["x0"], panel["y0"]
    elif a == 0x9C000000:
        if panel["cmd"] == 0x2C and size == 2:
            panel_pixel(v & 0xFFFF)
        else:
            panel["args"].append(v & 0xFF)
            g = panel["args"]
            if panel["cmd"] == 0x2A and len(g) == 4: panel["x0"], panel["x1"] = g[0] << 8 | g[1], g[2] << 8 | g[3]
            if panel["cmd"] == 0x2B and len(g) == 4: panel["y0"], panel["y1"] = g[0] << 8 | g[1], g[2] << 8 | g[3]


def on_dma(uc, acc, a, size, v, d):
    if a == TCD0 + 0x1C and v & 1:
        r16 = lambda x: struct.unpack("<H", uc.mem_read(x, 2))[0]
        sa, nb, da, doff = rd(TCD0), rd(TCD0 + 8), rd(TCD0 + 0x10), r16(TCD0 + 0x14)
        assert r16(TCD0 + 6) == 0x101 and r16(TCD0 + 4) == 2 and r16(TCD0 + 0x16) == 1, "DMA TCD as lcd.c sets it"
        data = bytes(uc.mem_read(sa, nb))
        if da == 0x9C000000 and doff == 0:
            assert panel["cmd"] == 0x2C, "DMA to the panel outside a RAMWR"
            if panel["x0"] == 0 and panel["x1"] == 319 and panel["x"] == 0 and panel["y"] + nb // 640 <= 240 and nb % 640 == 0:
                o = 640 * panel["y"]                        # whole lines (what lcd.c sends): one copy
                panel["px"][o:o + nb] = data
                panel["y"] += nb // 640
            else:
                for k in range(0, nb, 2): panel_pixel(data[k] | data[k + 1] << 8)
        else:
            uc.mem_write(da, data)
        panel["dma"][0] += 1; panel["dma"][1] += nb // 2
        panel["done"] = True
    elif a == 0x400E801C and v == 0:
        panel["done"] = False


def on_dma_read(uc, acc, a, size, v, d):
    if panel["done"]:
        uc.mem_write(a, struct.pack("<H", (struct.unpack("<H", uc.mem_read(a, 2))[0] & ~1) | 0x80))


mu.hook_add(UC_HOOK_MEM_WRITE, on_lcd, begin=0x9C000000, end=0x9C020003)
mu.hook_add(UC_HOOK_MEM_WRITE, on_dma, begin=0x400E8000, end=0x400E9020)
mu.hook_add(UC_HOOK_MEM_READ, on_dma_read, begin=TCD0 + 0x1C, end=TCD0 + 0x1D)

ok = True


_call_raw = call
SLOW = float(os.environ.get("EMU_SLOW", "0")); _slow = {}             # EMU_SLOW=0.5: print calls over 0.5 s (finding slow spots)


def _call(name, *args):
    if not SLOW:
        return _call_raw(name, *args)
    import time as _t, traceback as _tb
    if "blocks" not in _slow:                              # count basic blocks run, by function
        funcs = sorted((x["st_value"] & ~1, x["st_size"], x.name) for x in elf.get_section_by_name(".symtab").iter_symbols()
                       if x["st_info"]["type"] == "STT_FUNC" and x["st_size"])
        _slow["funcs"] = funcs; _slow["blocks"] = {}
        mu.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, d: _slow["blocks"].__setitem__(a, _slow["blocks"].get(a, 0) + 1))
    _slow["blocks"].clear()
    t0 = _t.time(); r = _call_raw(name, *args); dt = _t.time() - t0
    if dt > SLOW:
        line = next((f.lineno for f in reversed(_tb.extract_stack()) if f.filename.endswith("emu_flash.py")
                     and f.name == "<module>"), "?")
        import bisect
        by = {}
        for a, n in _slow["blocks"].items():
            i = bisect.bisect_right(_slow["funcs"], (a, 1 << 40, "")) - 1
            f = _slow["funcs"][i] if i >= 0 and _slow["funcs"][i][0] <= a < _slow["funcs"][i][0] + _slow["funcs"][i][1] else (0, 0, hex(a))
            by[f[2]] = by.get(f[2], 0) + n
        top = ", ".join(f"{k} {v}" for k, v in sorted(by.items(), key=lambda kv: -kv[1])[:5])
        print(f"SLOW  {dt:6.2f} s  {name}{args}  (line {line})  blocks: {top}", flush=True)
    return r


def call(name, *args):                                     # (UI calls: then the panel check above)
    r = _call(name, *args)
    if name.startswith("ui_") and name != "ui_state" and panel["checks"] >= 0:
        for _ in range(200):
            if _call("lcd_idle"): break
            _call("lcd_flush")
        panel["checks"] += 1
        if bytes(mu.mem_read(0x80000000, 320 * 240 * 2)) != bytes(panel["px"]) and len(panel["bad"]) < 5:
            fb = bytes(mu.mem_read(0x80000000, 320 * 240 * 2))
            k = next(i for i in range(0, len(fb), 2) if fb[i:i + 2] != panel["px"][i:i + 2]) // 2
            panel["bad"].append(f"after {name}{args}: first at x {k % 320} y {k // 320}")
    return r


fb_on = call("lcd_framebuffer_on")


def check(name, cond, detail=""):
    global ok
    ok &= bool(cond)
    print(f"{'PASS' if cond else 'FAIL'}  {name} {detail}")


BUF, BUF2 = 0x20230000, 0x20238000
LO, HI = 0x00EE0000, 0x01000000
LO2, HI2 = 0x00200000, 0x00690000                       # v33: slots 11-50, presets 21-100; v38: slots 51-100 (flash.h)
LO3, HI3 = 0x00700000, 0x00900000                       # v77: installed effect modules (flash.h, fxstore.h)
inside = lambda i: LO <= i < HI or LO2 <= i < HI2 or LO3 <= i < HI3

# 1. init
r = call("flash_init")
check("flash_init returns 0", r == 0, f"({r})")
if STOCK_LUT is not None:
    check("LUT seq 0..6 = the stock app's generic table", st["lut"][:28] == STOCK_LUT[:28])
    check("LUT seq 7 = stock's live read-status-2", st["lut"][28:32] == STOCK_LIVE[28:32] and STOCK_LUT[28:32] == [0] * 4)
else:
    print("SKIP  LUT = the stock app's tables (needs images/app1_master.bin, SORAN's image)")
check("LUT locked again, no writes while locked", not st["lut_unlocked"] and st["lut_locked_writes"] == 0)
check("FLSHA1CR0 = 16 MB", rd(FX + 0x60) == 16384, hex(rd(FX + 0x60)))
check("FlexSPI clock divider /8 (CSCMR1[25:23] = 7)", (rd(0x400FC01C) >> 23) & 7 == 7)

# 2. id and reads
n0 = st["ops"][:]
r = call("flash_status", BUF)
check("flash_status reads SR1/SR2, no writes", r == 0 and bytes(mu.mem_read(BUF, 2)) == b"\x00\x02" and st["ops"] == n0, f"({r})")
r = call("flash_jedec_id", BUF)
check("JEDEC id read", r == 0 and rd(BUF) == 0x5E4018, hex(rd(BUF)))
for off, n in ((0, 256), (0x20000, 333), (0xEE0000, 4096), (0xFFFF00, 256)):
    r = call("flash_read", off, BUF, n)
    check(f"flash_read({off:#x}, {n}) == pedal flash", r == 0 and bytes(mu.mem_read(BUF, n)) == FLASH0[off:off + n], f"({r})")

# 3. the guard
st["ops"].clear()
before = st["cmds"]
refused0 = call("flash_refused")
bad = [("erase", 0x0), ("erase", 0x10000), ("erase", 0x20000), ("erase", 0x40000), ("erase", 0x180000),
       ("erase", LO - 0x1000), ("erase", HI), ("erase", LO + 0x800), ("program", 0x0), ("program", 0x40000),
       ("program", LO - 0x10), ("program", HI - 0x10)]
mu.mem_write(BUF, bytes(range(256)) * 2)
results = []
for kind, off in bad:
    results.append(call("flash_erase_4k", off) if kind == "erase" else call("flash_program", off, BUF, 64))
check("every out-of-range erase/program refused", all(r < 0 for r in results), str(results))
check("... and not a single erase/program reached the flash", not st["ops"], str(st["ops"][:3]))
check("... nor any IP command at all", st["cmds"] == before, f"({st['cmds'] - before} issued)")
check("refusal counter", call("flash_refused") - refused0 == len(bad))

# 4. slots
o = __import__("json").loads(Path(TEST_NAM).read_text())
blob, name, loud, _ = nam2os.build_blob(o, "Emu Test A2")
img = nam2os.slot_image(nam2os.SLOT_KIND_NAM, blob, name, loud)
mu.mem_write(BUF, img)
st["ops"].clear()
r = call("slot_save", 1, 2, BUF, len(img))
lo2, hi2 = LO + 2 * 0x4000, LO + 3 * 0x4000
check("slot_save(NAM, 2) returns 0", r == 0, f"({r})")
check("... all erase/program inside NAM slot 2", st["ops"] and all(lo2 <= a and a + n <= hi2 for _, a, n, _w in st["ops"]),
      f"({len(st['ops'])} ops)")
check("... every erase/program had write-enable", all(w for *_, w in st["ops"]))
check("... flash holds the image", bytes(flash[lo2:lo2 + len(img)]) == img)
r = call("slot_load", 1, 2, BUF2, 12288)
check("slot_load(NAM, 2) returns the model", r == len(blob) and bytes(mu.mem_read(BUF2, len(blob))) == blob, f"({r})")
r = call("slot_info", 1, 2, BUF2)
used, plen = rd(BUF2), rd(BUF2 + 4)
nm = bytes(mu.mem_read(BUF2 + 16, 32)).split(b"\0")[0].decode()
check("slot_info(NAM, 2)", r == 0 and used == 1 and plen == len(blob) and nm == "Emu Test A2", f"{used} {plen} {nm!r}")
call("slot_info", 1, 3, BUF2)
check("neighbour slot 3 reads as empty (leftover data is not a slot)", rd(BUF2) == 0)
bad_img = bytearray(img); bad_img[100] ^= 1
mu.mem_write(BUF, bytes(bad_img))
st["ops"].clear()
check("slot_save refuses a corrupted image before erasing", call("slot_save", 1, 4, BUF, len(img)) < 0 and not st["ops"])
mu.mem_write(BUF, img)
check("slot_save refuses an oversize image", call("slot_save", 1, 4, BUF, 0x4001) < 0)
check("slot_save refuses slot 101 (index out of range)", call("slot_save", 1, 100, BUF, len(img)) < 0)
st["ops"].clear()
r = call("slot_save", 1, 10, BUF, len(img)); call("slot_info", 1, 10, BUF2); u11 = rd(BUF2)
ops11 = list(st["ops"]); call("slot_delete", 1, 10); call("slot_info", 1, 10, BUF2)
check("slot 11 (index 10) lives at 0x200000 (v33): saved, read back, deleted",
      r == 0 and u11 == 1 and ops11 and all(LO2 <= a and a + n <= LO2 + 0x4000 for _, a, n, _w in ops11) and rd(BUF2) == 0,
      f"{r} {u11} {[(o[0], hex(o[1])) for o in ops11[:2]]}")
check("IR slot 50 is at 0x2A0000 + 39 * 32 KB; slots 51-100 at 0x430000 (NAM) / 0x4F8000 (IR) (v38); 101 is none",
      call("slot_offset", 2, 49) == 0x2A0000 + 39 * 0x8000 and call("slot_offset", 1, 49) == 0x200000 + 39 * 0x4000
      and call("slot_offset", 1, 50) == 0x430000 and call("slot_offset", 1, 99) == 0x430000 + 49 * 0x4000
      and call("slot_offset", 2, 50) == 0x4F8000 and call("slot_offset", 2, 99) == 0x4F8000 + 49 * 0x8000
      and call("slot_offset", 1, 100) == 0 and call("slot_offset", 2, 100) == 0)
st["ops"].clear()
r = call("slot_save", 1, 99, BUF, len(img)); call("slot_info", 1, 99, BUF2); u100 = rd(BUF2)
check("NAM slot 100 (the last) is saved in its own 16 KB at 0x4F4000, read back", r == 0 and u100 == 1 and st["ops"] and
      all(0x4F4000 <= a and a + n <= 0x4F8000 for _, a, n, _w in st["ops"]), f"{r} {[(o[0], hex(o[1])) for o in st['ops'][:2]]}")
call("slot_delete", 1, 99)
check("presets 21 and 100 are at 0x3E0000 and 0x42F000; 101 is none", call("preset_offset", 20) == 0x3E0000
      and call("preset_offset", 99) == 0x42F000 and call("preset_offset", 100) == 0 and call("preset_offset", 19) == 0xF73000)
check("the guard refuses the update loader, its staged copy, the app and the gap", all(
      call("flash_writable", a, 0x1000) == 0 for a in (0x20000, 0x40000, 0x7F000, 0x180000, 0x1FF000, 0x690000, 0xEDF000))
      and call("flash_writable", 0x200000, 0x1000) == 1 and call("flash_writable", 0x42F000, 0x1000) == 1
      and call("flash_writable", 0x68F000, 0x1000) == 1 and call("flash_writable", 0x68F000, 0x2000) == 0)
r = call("slot_save", 2, 9, BUF, len(img))
check("IR kind rejects a NAM image", r < 0)
st["ops"].clear()
r = call("slot_delete", 1, 2)
call("slot_info", 1, 2, BUF2)
check("slot_delete(NAM, 2)", r == 0 and rd(BUF2) == 0 and st["ops"] == [("erase", lo2, 0x1000, True)])

# 5. whole-flash invariant
diff = [i for i in range(0, 0x1000000, 0x1000) if flash[i:i + 0x1000] != FLASH0[i:i + 0x1000]]
check("nothing outside the writable ranges changed", all(inside(i) for i in diff), f"(changed 4K sectors: {[hex(i) for i in diff]})")

# 6. the app's own path: accept an upload, 'save 3', rescan, 'delete 3', bad slot numbers
if "command" in sym and "accept_upload" in sym:
    call("flash_init")
    wr(sym["flash_ok"], 1)
    call("fxreg_build")                                    # (v77: as main() does at power-on: the effect types' lists)
    o2 = __import__("json").loads(Path(TEST_NAM).read_text())
    blob2, name2, loud2, _ = nam2os.build_blob(o2, "App Path Test")
    img2 = nam2os.slot_image(nam2os.SLOT_KIND_NAM, blob2, name2, loud2)
    mu.mem_write(sym["rx_buf"], img2)
    up = sym["up"]                                   # struct { int active; u32 len, got, crc, last_ms; }
    wr(up + 4, len(img2)); wr(up + 8, len(img2)); wr(up + 12, zlib.crc32(img2) & 0xFFFFFFFF)
    r = call("accept_upload")
    check("app: accept_upload() accepts a valid upload", r == 0, f"({r:#x})")
    # struct picker offsets (apps/v7-ui/main.c, 32-bit ARM): usb_len 16, usb_label 28, slot (a pointer) 84 (v37:
    # usb_label 56 bytes); struct slot_info is 64 bytes (v37: name[48])
    PK_USB_LEN, PK_USB_LABEL, PK_SLOT, SI = 16, 28, 84, 64
    pk_nam, pk_ir = sym["pk_nam"], sym["pk_ir"]
    check("app: picker layout as assumed", rd(pk_nam) == 1 and rd(pk_ir) == 2 and
          bytes(mu.mem_read(pk_ir + PK_USB_LABEL, 12)).startswith(b"USB"), f"{rd(pk_nam)} {rd(pk_ir)}")
    check("app: usb_nam_image holds the upload", bytes(mu.mem_read(sym["usb_nam_image"], len(img2))) == img2 and rd(pk_nam + PK_USB_LEN) == len(blob2))
    wr(up + 12, (zlib.crc32(img2) ^ 1) & 0xFFFFFFFF)
    r = call("accept_upload")
    msg = bytes(mu.mem_read(r, 24)).split(b"\0")[0].decode() if r else ""
    check("app: a bad CRC is rejected", r != 0 and "crc" in msg, repr(msg))

    def cmd(text):
        mu.mem_write(BUF2, text.encode() + b"\0")
        call("command", BUF2)

    st["ops"].clear()
    cmd("save 3")
    lo3, hi3 = LO + 2 * 0x4000, LO + 3 * 0x4000
    check("app: 'save 3' writes slot 3 (index 2) only", st["ops"] and all(lo3 <= a and a + n <= hi3 for _, a, n, _w in st["ops"]))
    check("app: slot 3 holds the upload", bytes(flash[lo3:lo3 + len(img2)]) == img2)
    turns = []
    for c_ in ("ui cw", "ui ccw", "ui cw 3", "ui ccw 2"):
        wr(sym["rem_turn"], 0); cmd(c_); turns.append(rd(sym["rem_turn"]) - (1 << 32 if rd(sym["rem_turn"]) >> 31 else 0))
    wr(sym["rem_turn"], 0)
    check("app: 'ui cw' / 'ui ccw' turn one step without a count (Manager issue #56), n steps with one", turns == [1, -1, 3, -2],
          str(turns))
    def label(pk, i):                                  # as slot_label() makes it
        si = rd(pk + PK_SLOT) + SI * i
        name = bytes(mu.mem_read(si + 16, 48)).split(b"\0")[0].decode()
        return f"{i + 1} " + (name if rd(si) else "(empty)")
    lab = label(pk_nam, 2)
    check("app: slot list shows it", lab == "3 App Path Test", repr(lab))
    st["ops"].clear()
    cmd("save 101"); cmd("save 0"); cmd("delete 101"); cmd("flash 0")
    check("app: bad slot numbers and 'flash' touch nothing", not st["ops"])
    cmd("delete 3")
    lab = label(pk_nam, 2)
    check("app: 'delete 3' empties it", lab == "3 (empty)" and st["ops"] == [("erase", lo3, 0x1000, True)], repr(lab))

    # IRs: upload, 'save 2' goes to IR slot 2, 'delete 2 ir'
    import struct as _st
    n_ir = 1000
    ir_blob = b"OSIR" + _st.pack("<IIf", 1, n_ir, 48000.0) + _st.pack(f"<{n_ir}f", *[(0.9 ** i) * (1 if i % 3 else -1) for i in range(n_ir)])
    img_ir = nam2os.slot_image(nam2os.SLOT_KIND_IR, ir_blob, "IR Path Test", -20.0)

    def upload(img):
        mu.mem_write(sym["rx_buf"], img)
        wr(up + 4, len(img)); wr(up + 8, len(img)); wr(up + 12, zlib.crc32(img) & 0xFFFFFFFF)
        r = call("accept_upload")
        return bytes(mu.mem_read(r, 40)).split(b"\0")[0].decode() if r else ""
    m = upload(img_ir)
    check("app: accepts an IR upload", m == "" and bytes(mu.mem_read(sym["usb_ir_image"], len(img_ir))) == img_ir
          and rd(pk_ir + PK_USB_LEN) == len(ir_blob), repr(m))
    # v38: the firmware drops an IR's leading silence at load (2 samples kept before the first within 40 dB of the peak)
    pad = b"OSIR" + _st.pack("<IIf", 1, n_ir + 120, 48000.0) + bytes(4 * 120) + ir_blob[16:]
    mu.mem_write(BUF, pad)
    e = call("ir_load_at", 0, BUF, len(pad)); sk = call("ir_skipped")
    mu.mem_write(BUF, ir_blob); call("ir_load_at", 0, BUF, len(ir_blob)); sk0 = call("ir_skipped")
    check("IR load drops leading silence (120 zeros: 118 dropped), a clean IR loses nothing",
          e == 0 and sk == 118 and sk0 == 0, f"{e} {sk} {sk0}")
    call("ir_unload_at", 0)
    bad = b"OSIR" + _st.pack("<IIf", 1, n_ir, 44100.0) + ir_blob[16:]
    m = upload(nam2os.slot_image(nam2os.SLOT_KIND_IR, bad, "Bad", 0.0))
    check("app: refuses an IR at the wrong sample rate", "IR not loadable" in m, repr(m))
    m = upload(nam2os.slot_image(nam2os.SLOT_KIND_IR, ir_blob + bytes(4 * 4000), "Too Long", 0.0))
    check("app: refuses an oversized upload", m.startswith("err"), repr(m))
    upload(img_ir)
    LO_IR = LO + 10 * 0x4000
    lo2, hi2 = LO_IR + 0x8000, LO_IR + 2 * 0x8000
    st["ops"].clear()
    cmd("save 2")
    check("app: IR 'save 2' writes IR slot 2 only", st["ops"] and all(lo2 <= a and a + n <= hi2 for _, a, n, _w in st["ops"]))
    check("app: IR slot 2 holds the upload", bytes(flash[lo2:lo2 + len(img_ir)]) == img_ir)
    check("app: IR list shows it, NAM list doesn't", label(pk_ir, 1) == "2 IR Path Test" and label(pk_nam, 1) == "2 (empty)",
          f"{label(pk_ir, 1)!r} {label(pk_nam, 1)!r}")
    st["ops"].clear()
    cmd("delete 2 ir")
    check("app: 'delete 2 ir' empties IR slot 2", label(pk_ir, 1) == "2 (empty)" and st["ops"] == [("erase", lo2, 0x1000, True)],
          f"{label(pk_ir, 1)!r} {st['ops']}")
    # build 106: the Info page's Cab IR / Amp model lines cut a name to 31 characters (ui.h: an Info value is < 32).
    # A 42-character IR name ran over the page's 40-byte buffer and crashed the pedal (build 104 / 105, on hardware).
    PK_LOADED, PK_NAME = PK_SLOT + 8, PK_SLOT + 24                # (struct picker: loaded, err, two gens, then name[48])
    was = bytes(mu.mem_read(pk_ir + PK_LOADED, 4)) + bytes(mu.mem_read(pk_ir + PK_NAME, 48))
    long_nm = b"Ampeg_SVT_-_DI_-_4x10_-_8x10_-_|_4033_A107_abcd"   # (47 characters: the most a slot name holds)
    mu.mem_write(pk_ir + PK_LOADED, _st.pack("<i", 0)); mu.mem_write(pk_ir + PK_NAME, long_nm + b"\0")
    mu.mem_write(BUF, b"\xAA" * 128)
    c_ = call("info_line", 12, BUF, BUF + 64)
    v_ = bytes(mu.mem_read(BUF + 64, 64))
    check("app (build 106): Info's Cab IR line cuts a 47-character name to 31 (nothing past the value's 32 bytes)",
          c_ != 0 and v_[:31] == long_nm[:31] and v_[31] == 0 and v_[32:] == b"\xAA" * 32, repr(v_[:40]))
    mu.mem_write(pk_ir + PK_LOADED, was[:4]); mu.mem_write(pk_ir + PK_NAME, was[4:])
    diff = [i for i in range(0, 0x1000000, 0x1000) if flash[i:i + 0x1000] != FLASH0[i:i + 0x1000]]
    check("app: still nothing outside the writable ranges changed", all(inside(i) for i in diff))

    # v37 Model / Variant: slots named "Model | Variant" make one model each; the rows pick the slot
    long = "A Long Model Name Here | Condenser 87 Far 12in"           # 46 characters: past the old 31
    img_l = nam2os.slot_image(nam2os.SLOT_KIND_IR, ir_blob, long, -20.0)
    upload(img_l); cmd("save 5")
    check("app: a 46-character name is saved and listed whole (v37 header)", label(pk_ir, 4) == "5 " + long, repr(label(pk_ir, 4)))
    cmd("delete 5 ir")
    tbl = rd(pk_nam + PK_SLOT)
    def put_slot(i, name):
        mu.mem_write(tbl + SI * i, struct.pack("<I", 1 if name else 0))
        mu.mem_write(tbl + SI * i + 16, (name or "").encode().ljust(48, b"\0"))
    saved_tbl = bytes(mu.mem_read(tbl, SI * 100)); usb_len0 = rd(pk_nam + PK_USB_LEN)
    for i in range(100): put_slot(i, None)
    for i, n in enumerate(["SVT | sm57", "Plain", "SVT | md421", "Ampeg | md421", "Ampeg | sm57"]): put_slot(i, n)
    wr(pk_nam + PK_USB_LEN, 0)
    fput = lambda a, v: mu.mem_write(a, struct.pack("<f", v))
    fl = lambda a: struct.unpack("<f", bytes(mu.mem_read(a, 4)))[0]
    def rows(model):
        fput(sym["amp_model"], model); call("pk_groups", pk_nam); call("pk_rows_out", pk_nam)
        return fl(sym["amp_grp"]), fl(sym["amp_var"])
    def turn(grp=None, var=None):
        if grp is not None: fput(sym["amp_grp"], grp)
        if var is not None: fput(sym["amp_var"], var)
        call("pk_groups", pk_nam); call("pk_rows_in", pk_nam); call("pk_rows_out", pk_nam)
        return fl(sym["amp_model"])
    cstr = lambda a: bytes(mu.mem_read(a, 48)).split(b"\0")[0].decode()
    g0 = rows(0)
    labs = [cstr(call("amp_model_label", i)) for i in range(3)]
    vl = cstr(call("amp_var_label", 1))
    check("app: models listed once each, in slot order, plain names alone (SVT, Plain, Ampeg); SVT's 2nd variant md421",
          g0 == (0, 0) and labs == ["SVT", "Plain", "Ampeg"] and vl == "md421", f"{g0} {labs} {vl!r}")
    m1 = turn(var=1); m2 = turn(grp=2); m3 = turn(grp=1); m4 = turn(grp=0); g5 = rows(4)
    check("app: Variant picks the slot; a new Model keeps the variant's name (md421 -> Ampeg's md421), else its place",
          (m1, m2, m3, m4, g5) == (2, 3, 1, 0, (2, 1)), f"{(m1, m2, m3, m4, g5)}")
    mu.mem_write(tbl, saved_tbl); wr(pk_nam + PK_USB_LEN, usb_len0); rows(0)

    # 7. presets: save by USB, list, edit + load restores, last-used log, rename, delete, guards
    PBASE, PLOG = 0x00F60000, 0x00F58000
    keyaddr = {}
    ksize = next(s_["st_size"] for s_ in elf.get_section_by_name(".symtab").iter_symbols() if s_.name == "keys")
    KSTRIDE = 20                                      # keys[]: {const char *key; volatile float *v; float lo, hi; uint8_t od;}
    for k in range(ksize // KSTRIDE):
        e = sym["keys"] + KSTRIDE * k
        keyaddr[bytes(mu.mem_read(rd(e), 16)).split(b"\0")[0].decode()] = rd(e + 4)
    getf = lambda k: struct.unpack("<f", mu.mem_read(keyaddr[k], 4))[0]
    setf = lambda k, v: mu.mem_write(keyaddr[k], struct.pack("<f", v))
    check("app: keys[] found (v33's 96 + Mod type and 29 knobs, Delay type, note and 13, Reverb type and 15; v39 cab cuts; "
          "v58: the free chain and the copies' 84; v60e: the Wah's 6; v73: amp_mode, cab_len; build 83: the Split's 6, rows 15, "
          "Stereo / Mono 11; build 86: delay_sync; build 92: p_vol; build 122: map_own; build 139: the second Amp and Cab's "
          "13, the Amps' and Cabs' rows 4)",
          len(keyaddr) == 258 + 54 + 35 + 17 and "amp2_model" in keyaddr and "cab2_len" in keyaddr and "row_cab2" in keyaddr
          and "pos_amp2" in keyaddr and "p_vol" in keyaddr and "map_own" in keyaddr and "delay_sync" in keyaddr and "split_pan_b" in keyaddr and "row_wah" in keyaddr and "mono_rev2" in keyaddr and "od_m7" in keyaddr and "rev2_k7" in keyaddr and "amp_mode" in keyaddr and "cab_len" in keyaddr and "pos_wah" in keyaddr and "wah_level" in keyaddr and "chain_free" in keyaddr and "rev2_k3" in keyaddr and "eq3_k15" in keyaddr and "pos_delay3" in keyaddr
          and "cab_lcut" in keyaddr and "cab_hcut" in keyaddr and "shim_mix" in keyaddr and "env_mode" in keyaddr and "tape_age" in keyaddr and "rev_mix" in keyaddr and "stdrive_filter" in keyaddr and "eq10_level" in keyaddr
          and "eq_bass" in keyaddr and "eq_mid_hz" in keyaddr, f"({len(keyaddr)})")
    # power-on defaults, as main() records them (v58: after the copies get their types' defaults; then their UI table)
    call("x_init")
    for k, a in keyaddr.items():
        mu.mem_write(sym["key_default"] + 4 * list(keyaddr).index(k), bytes(mu.mem_read(a, 4)))
    wr(sym["keys_ready"], 1); call("ublk_build")
    # v43 changed three defaults; the older tests below are written for the earlier behaviour, so it is set here and
    # the new defaults are tested on their own (8i): footswitches in Stomp mode (each side's own job, as before),
    # both footswitches = the tuner at once (Tap both: Tuner, Hold both: Nothing), a hold (not a press) opens a list row as a list. PF: ui.c's struct
    # ui_prefs (list_hold at byte 18).
    # (#79: and Home as before: the chain, its tiles' names; the Performance Home is tested on its own, 8p)
    for k_, v_ in (("s_fs_mode", 2.0), ("s_both_tap", 1.0), ("s_both_hold", 2.0), ("s_fs_l", 0.0), ("s_fs_r", 1.0),
                   ("s_home", 1.0), ("s_tile_names", 1.0), ("s_dials", 1.0)):   # (build 154: sliders; the dials: 8q)
        mu.mem_write(sym[k_], struct.pack("<f", v_))
    PF_LIST_HOLD = 18
    assert next(x["st_size"] for x in elf.get_section_by_name(".symtab").iter_symbols() if x.name == "PF") == 52                # (build 154: dials, dial_pos at 48; #79: perf, names at 44; build 117: fs_txt, fs_st; v57: + fs_tag_bg at 20; v60g: edited_word at 22; build 104: set_list; build 115: fs_blk)
    mu.mem_write(sym["PF"] + PF_LIST_HOLD, b"\x01")
    call("bind_init"); call("settings_defaults")          # (v56: as main: the buttons first)
    call("scenes_reset")                                  # (as main does: four copies of the defaults)
    call("presets_scan")
    setf("drive", 0.81); setf("eq", 1); setf("eq_bass", 5); setf("rev_mix", 0.6)
    setf("od_type", 4); setf("boostrc_bass", 0.8); setf("fuzz_tone", 0.25)   # OD/FX type + knobs of two types
    st["ops"].clear()
    plg0 = rd(sym["preset_list_gen"])
    cmd("preset_save 3 My Bass Tone")
    check("app (build 131): pgen changes when a save changes the preset list", rd(sym["preset_list_gen"]) != plg0)
    lo3 = PBASE + 2 * 0x1000
    check("app: 'preset_save 3' writes preset 3 + the last-used log only",
          st["ops"] and all((lo3 <= a and a + n <= lo3 + 0x1000) or (PLOG <= a and a + n <= PLOG + 0x1000) for _, a, n, _w in st["ops"]),
          f"{[(o[0], hex(o[1]), o[2]) for o in st['ops']][:6]}")
    img = bytes(flash[lo3:lo3 + 16 + 24 + 20 * len(keyaddr)])
    n = struct.unpack_from("<I", img, 8)[0]
    check("app: preset image: magic, version, n, crc, name (v58: only the values that differ from the defaults)",
          img[:4] == b"OSPR" and struct.unpack_from("<I", img, 4)[0] == 1 and 7 <= n < 20
          and struct.unpack_from("<I", img, 12)[0] == zlib.crc32(img[16:16 + 24 + 20 * n]) & 0xFFFFFFFF
          and img[16:40].split(b"\0")[0] == b"My Bass Tone", f"n={n}")
    ent = {img[40 + 20 * i:56 + 20 * i].split(b"\0")[0].decode(): struct.unpack_from("<f", img, 56 + 20 * i)[0] for i in range(n)}
    dflt0 = lambda k: struct.unpack("<f", mu.mem_read(sym["key_default"] + 4 * list(keyaddr).index(k), 4))[0]
    check("app: preset holds every changed value, and no default (v58)", abs(ent["drive"] - 0.81) < 1e-6 and ent["eq"] == 1 and ent["eq_bass"] == 5
          and abs(ent["rev_mix"] - 0.6) < 1e-6 and set(ent) <= set(keyaddr) and all(v != dflt0(k) for k, v in ent.items())
          and all(getf(k) == dflt0(k) for k in keyaddr if k not in ent), str(sorted(ent))[:80])
    check("app: current preset = 3, not edited", rd(sym["preset_cur"]) == 2 and call("p_edited") == 0)
    setf("drive", 0.2); setf("eq_bass", -3)
    setf("od_type", 0); setf("boostrc_bass", 0.1); setf("fuzz_tone", 0.9)
    check("app: changing a value marks it edited", call("p_edited") == 1)
    check("app: preset_last() = 3", call("preset_last") == 2)
    cmd("preset_save 5")
    check("app: 'preset_save 5' without a name copies the current name",
          bytes(flash[PBASE + 4 * 0x1000 + 16:PBASE + 4 * 0x1000 + 40]).split(b"\0")[0] == b"My Bass Tone")
    check("app: ... and the last-used log says 5", call("preset_last") == 4)
    cmd("preset 3")
    check("app: 'preset 3' restores the OD/FX type and each type's knobs",
          getf("od_type") == 4 and abs(getf("boostrc_bass") - 0.8) < 1e-6 and getf("fuzz_tone") == 0.25,
          f"{getf('od_type')} {getf('boostrc_bass')} {getf('fuzz_tone')}")
    check("app: 'preset 3' restores its values", abs(getf("drive") - 0.81) < 1e-6 and getf("eq_bass") == 5 and getf("eq") == 1,
          f"drive {getf('drive')} bass {getf('eq_bass')}")
    check("app: ... settles, then not edited", rd(sym["preset_settle"]) == 1 and call("p_edited") == 0)
    check("app: ... last-used log says 3 again", call("preset_last") == 2)
    # a preset missing parameters: they fall back to the power-on defaults; unknown names are ignored
    old = {"drive": 0.5, "not_a_param": 7.0}
    body = b"Old Firmware".ljust(24, b"\0") + b"".join(k.encode().ljust(16, b"\0") + struct.pack("<f", v) for k, v in old.items())
    oimg = b"OSPR" + struct.pack("<II", 1, len(old)) + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF) + body
    o7 = PBASE + 6 * 0x1000
    flash[o7:o7 + 0x1000] = oimg + b"\xff" * (0x1000 - len(oimg))
    call("presets_scan")
    cmd("preset 7")
    dflt = lambda k: struct.unpack("<f", mu.mem_read(sym["key_default"] + 4 * list(keyaddr).index(k), 4))[0]
    check("app: an older preset loads; missing values = defaults",
          getf("drive") == 0.5 and getf("eq_bass") == dflt("eq_bass") and getf("rev_mix") == dflt("rev_mix")
          and getf("eq") == dflt("eq"), f"{getf('drive')} {getf('eq_bass')} {getf('rev_mix')}")
    # out of range values are clamped
    body = b"Wild".ljust(24, b"\0") + b"drive".ljust(16, b"\0") + struct.pack("<f", 9.0) + b"eq_bass".ljust(16, b"\0") + struct.pack("<f", float("nan"))
    oimg = b"OSPR" + struct.pack("<II", 1, 2) + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF) + body
    flash[o7:o7 + 0x1000] = oimg + b"\xff" * (0x1000 - len(oimg))
    cmd("preset 7")
    check("app: out-of-range and NaN values are clamped", getf("drive") == 1.0 and getf("eq_bass") == -15.0,
          f"{getf('drive')} {getf('eq_bass')}")
    # damaged image: refused, nothing changes
    flash[o7 + 50] ^= 0x10
    call("presets_scan")
    setf("drive", 0.33)
    cmd("preset 7")
    pi = call("preset_info", 6, BUF2)
    check("app: a damaged preset is empty and won't load", abs(getf("drive") - 0.33) < 1e-6 and pi == 0, f"drive {getf('drive')} info {pi}")
    st["ops"].clear()
    cmd("preset_name 3 Renamed")
    check("app: 'preset_name 3' renames, values kept",
          bytes(flash[lo3 + 16:lo3 + 40]).split(b"\0")[0] == b"Renamed" and bytes(flash[lo3 + 40:lo3 + 40 + 20 * n]) == img[40:40 + 20 * n])
    st["ops"].clear()
    cmd("preset 0"); cmd("preset 101"); cmd("preset_save 101"); cmd("preset_delete 0"); cmd("preset 4")
    check("app: bad numbers and empty presets write nothing", not st["ops"], str(st["ops"][:2]))
    cmd("preset 3")
    cmd("preset_delete 3")
    check("app: 'preset_delete 3' erases it; no current preset", flash[lo3:lo3 + 4] == b"\xff" * 4 and rd(sym["preset_cur"]) == 0xFFFFFFFF)
    # build 138: preset_new N [free|fixed]: as pressing an empty preset on the pedal (p_create), not on a used one
    setf("drive", 0.77); setf("chain_free", 0.0)
    cmd("preset_new 3")
    pn1 = (bytes(flash[lo3 + 16:lo3 + 40]).split(b"\0")[0], rd(sym["preset_cur"]), getf("chain_free"), getf("drive"))
    st["ops"].clear(); setf("drive", 0.66); cmd("preset_new 3")
    pn2 = (bool(st["ops"]), getf("drive"))
    cmd("preset_delete 3"); cmd("preset_new 3 fixed")
    pn3 = (bytes(flash[lo3:lo3 + 4]), getf("chain_free"))
    cmd("preset_delete 3")
    check("app: 'preset_new 3' (build 138): a new preset there, every value at its default, a free chain, named and in "
          "use; on a used one: nothing; 'fixed': the fixed chain",
          pn1[:3] == (b"Preset 3", 2, 1.0) and abs(pn1[3] - 0.77) > 0.1 and abs(pn2[1] - 0.66) < 1e-6 and not pn2[0]
          and pn3 == (b"OSPR", 0.0), f"{pn1} {pn2} {pn3} {dflt('drive')}")
    # footswitches: previous / next saved preset, skipping empty ones, wrapping around
    for i in range(20):
        call("preset_delete", i)
    call("presets_scan")
    wr(sym["preset_cur"], 0xFFFFFFFF)
    check("app: footswitch with no presets loads nothing", call("preset_step", 1) == -1 and rd(sym["preset_cur"]) == 0xFFFFFFFF)
    for n_, d in ((2, 0.2), (9, 0.9), (16, 0.6)):
        setf("drive", d); cmd(f"preset_save {n_} P{n_}")
    wr(sym["preset_cur"], 0xFFFFFFFF)
    seq = [call("preset_step", 1) for _ in range(4)] + [call("preset_step", -1) for _ in range(4)]
    check("app: right steps 2 > 9 > 16 > 2, left goes back", seq == [1, 8, 15, 1, 15, 8, 1, 15], str(seq))
    check("app: ... and loads the values", abs(getf("drive") - 0.6) < 1e-6 and rd(sym["preset_cur"]) == 15)
    setf("drive", 0.1)
    check("app: ... edits are dropped by the next step", call("preset_step", 1) == 1 and abs(getf("drive") - 0.2) < 1e-6)
    wf = lambda a, v: mu.mem_write(a, struct.pack("<f", v))
    rf = lambda a: struct.unpack("<f", bytes(mu.mem_read(a, 4)))[0]
    call("preset_step", 1); call("preset_step", 1)                    # to 16, the last
    wf(sym["s_wrap"], 0.0)
    nw = call("preset_step", 1); at = rd(sym["preset_cur"])
    wf(sym["s_wrap"], 1.0)
    check("app: Wrap around off: right at the last preset stays there", nw == -1 and at == 15, f"{nw} {at}")
    call("preset_step", -1); call("preset_step", -1)                  # back to 2
    d0 = rf(sym["drive_on"])
    wf(sym["s_fs_l"], 3.0); call("fs_action", 0); d1 = rf(sym["drive_on"])   # left = OD/FX on/off
    call("fs_action", 0); d2 = rf(sym["drive_on"]); wf(sym["s_fs_l"], 0.0)
    pc = rd(sym["preset_cur"]); call("fs_action", 1); pn = rd(sym["preset_cur"]); call("fs_action", 0)
    check("app: a footswitch set to 'OD/FX on/off' switches the block; 'Next preset' steps",
          d1 == 1.0 - d0 and d2 == d0 and pc == 1 and pn == 8 and rd(sym["preset_cur"]) == 1, f"{d0} {d1} {d2} {pc} {pn}")
    # naming on the pedal: SAVE (list on the current preset) > SAVE (Name page) > SYS x2 deletes "P2" >
    # type "Bass" with the knob > SAVE stores it, values unchanged
    ustr = lambda: bytes(mu.mem_read(call("ui_state"), 24)).split(b"\0")[0].decode()
    call("ui_init", sym["blocks"], 8)
    call("ui_set_presets", sym["ui_p"])
    cmd("preset 2")
    vals = {k: getf(k) for k in keyaddr}
    call("ui_save_button"); s1 = ustr()
    call("ui_save_button"); s2 = ustr()
    check("app: SAVE, SAVE opens the Name page for the current preset", s1 == "save:1" and s2 == "name:0", f"{s1} {s2}")
    call("ui_sys_button"); call("ui_sys_button")
    charset = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.'&+/#()!"
    for ch in "Bass":
        q, r = divmod(charset.index(ch), 9)            # a fast turn of 3 moves 9 characters (ui.c): ~15 steps, not ~120
        for _ in range(q):
            call("ui_input", 3, 0, 0)
        for _ in range(r):
            call("ui_input", 1, 0, 0)
        call("ui_input", 0, 1, 0)
    fs = call("ui_footswitch", -1)
    check("app: footswitch moves the Name cursor instead of changing preset",
          fs == 1 and ustr() == "name:3" and rd(sym["preset_cur"]) == 1, f"{fs} {ustr()}")
    st["ops"].clear()
    call("ui_save_button")
    o2 = PBASE + 1 * 0x1000
    check("app: SAVE stores it as 'Bass' (preset 2 + log only), back Home",
          bytes(flash[o2 + 16:o2 + 40]).split(b"\0")[0] == b"Bass" and ustr().startswith("home")
          and all((o2 <= a and a + n <= o2 + 0x1000) or (PLOG <= a and a + n <= PLOG + 0x1000) for _, a, n, _w in st["ops"]),
          f"{bytes(flash[o2 + 16:o2 + 40])!r} {ustr()}")
    check("app: ... with the same sound", all(getf(k) == v for k, v in vals.items()) and call("p_edited") == 0)
    # HOME on the Name page goes back to the list without saving; module buttons are ignored there
    call("ui_save_button"); call("ui_save_button"); call("ui_sys_button")
    call("ui_block_button", 0, sym["blocks"])
    s3 = ustr()
    st["ops"].clear()
    call("ui_input", 0, 0, 1); s4 = ustr()
    call("ui_input", 0, 0, 1); s5 = ustr()
    check("app: Name page: module button ignored, HOME back to the list, then Home; nothing written",
          s3.startswith("name") and s4 == "save:1" and s5.startswith("home") and not st["ops"], f"{s3} {s4} {s5}")
    # chain order: positions are presets' pos_* keys; chain_normalize() makes them a permutation and hands the
    # DSP chain_order; the chain command; hold (pick up) / turn / press (place) / HOME (cancel) on Home
    order = lambda: list(bytes(mu.mem_read(sym["chain_list"], 8)))
    NAMES = ["gate", "drive", "amp", "cab", "eq", "mod", "delay", "rev"]
    wf(sym["s_wah_fixed"], 0.0)                         # (v60e: these tests are of the eight: Wah in fixed chains off,
    call("chain_normalize")                             # the old way; 8h checks the Wah in a fixed chain)
    check("app: default chain order", order() == list(range(8)), str(order()))
    cmd("chain amp,gate,drive,cab,eq,mod,delay,rev")
    check("app: 'chain amp,gate,...' sets the order and the pos_ keys",
          order() == [2, 0, 1, 3, 4, 5, 6, 7] and getf("pos_amp") == 0 and getf("pos_gate") == 1, str(order()))
    before = order()
    cmd("chain amp,gate"); cmd("chain amp,amp,drive,cab,eq,mod,delay,rev"); cmd("chain fuzz,gate,drive,cab,eq,mod,delay,rev")
    check("app: incomplete / repeated / unknown chain lists change nothing", order() == before, str(order()))
    setf("pos_rev", 0); setf("pos_amp", 0)               # ties and stale values: sorted by position, then block id
    call("chain_normalize")
    pos = [getf("pos_" + n) for n in NAMES]
    check("app: ties are resolved (by block id) and positions become 0..7",
          order() == [2, 7, 0, 1, 3, 4, 5, 6] and sorted(pos) == list(range(8)), f"{order()} {pos}")
    setf("pos_delay", 99.5); setf("pos_eq", -3)
    call("chain_normalize")
    check("app: out-of-range positions still give a valid order", sorted(order()) == list(range(8)) and order()[0] == 4 and order()[-1] == 6, str(order()))
    # presets carry the order; an old preset (no pos_ keys) gets the default order
    cmd("chain rev,delay,mod,eq,cab,amp,drive,gate")
    cmd("preset_save 12 Reversed")
    cmd("chain gate,drive,amp,cab,eq,mod,delay,rev")
    cmd("preset 12"); call("chain_normalize")
    check("app: a preset restores its chain order", order() == [7, 6, 5, 4, 3, 2, 1, 0], str(order()))
    body = b"No Order".ljust(24, b"\0") + b"drive".ljust(16, b"\0") + struct.pack("<f", 0.5)
    oimg = b"OSPR" + struct.pack("<II", 1, 1) + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF) + body
    o13 = PBASE + 12 * 0x1000
    flash[o13:o13 + 0x1000] = oimg + b"\xff" * (0x1000 - len(oimg))
    call("presets_scan")
    cmd("preset 13"); call("chain_normalize")
    check("app: a preset without pos_ keys gets the default order", order() == list(range(8)), str(order()))
    # build 92 (#19): This preset (p_vol) is saved and loaded with a preset, is not a scene's; an old preset: 0 dB
    pv0 = struct.unpack("<f", bytes(mu.mem_read(sym["key_default"] + 4 * list(keyaddr).index("p_vol"), 4)))[0]
    cmd("preset 12"); setf("p_vol", -4.5); cmd("preset_save 12 Reversed"); setf("p_vol", 0.0)
    cmd("preset 12"); pv12 = getf("p_vol")
    cmd("preset 13"); pv13 = getf("p_vol")
    psc = call("key_scened", list(keyaddr).index("p_vol"))
    check("app (build 92): p_vol (default 0 dB) is saved and loaded with a preset; an old preset without it plays at "
          "0 dB; not a scene key", pv0 == 0.0 and pv12 == -4.5 and pv13 == 0.0 and psc == 0, f"{pv0} {pv12} {pv13} {psc}")
    # the UI: Home, select Amp (position 2), hold, turn 3 left (stops at the start), press = placed first
    call("ui_init", sym["blocks"], 8); call("ui_set_presets", sym["ui_p"]); call("ui_set_chain", sym["chain_pos"])
    call("ui_input", 0, 0, 1)
    call("ui_input", -9, 0, 0); sp = ustr()
    check("app: Home: left of the chain is the preset name; no hold there", sp == "home:preset" and call("ui_wants_hold") == 0, sp)
    call("ui_input", 0, 1, 0); sl = ustr()
    call("ui_input", 0, 0, 1); sb = ustr()
    # build 104: Settings' home is cards (struct ui_group: 36 bytes; name at 0, p 4, n 8, icon 24): Footswitches 0, Knob
    # and Buttons 1, Sound 2, Mixer 3, DSP and Overloads 4, Appearance 5, MIDI 6, USB and Bluetooth 7, Power 8,
    # (Expression Pedal), Info and Reset, Developer; ui_state "settings:<card>", in a group "settings:<group>.<row>"
    # (the rows count the section headings; a group opens on its first row)
    GSZ = 36; NGR = next(x["st_size"] for x in elf.get_section_by_name(".symtab").iter_symbols() if x.name == "groups") // GSZ
    gname_ = lambda g_: bytes(mu.mem_read(rd(sym["groups"] + GSZ * g_), 24)).split(b"\0")[0].decode()
    gcards = lambda: [gname_(g_) for g_ in range(NGR) if rd(sym["groups"] + GSZ * g_ + 24)]
    gfield = lambda g_, o_: rd(sym["groups"] + GSZ * g_ + o_)
    call("groups_order"); call("ui_set_settings", sym["groups"], NGR)
    call("pp_init")                                        # (build 122: the Preset page's groups, as main makes them)
    call("ui_set_press_hook", sym["xk_press"])            # (build 123: Add Control's press, as main sets it)
    call("ui_set_default_hook", sym["ctl_default"])       # (build 156: a double press's default, as main sets it)
    call("ui_sys_button"); ss = ustr()
    call("ui_sys_button"); ss2 = ustr()
    check("app: pressing the preset name opens the preset list; HOME back; SYS opens Settings, again closes it",
          sl.startswith("presets:") and sb == "home:preset" and ss == "settings:0" and ss2 == "home:preset",
          f"{sl} {sb} {ss} {ss2}")
    sv = sym["set_charge_usb"]
    fl = lambda a: struct.unpack("<f", bytes(mu.mem_read(a, 4)))[0]
    cdef = fl(sv)                                                         # (build 114: On by default)
    call("ui_sys_button"); call("ui_input", 8, 0, 0); call("ui_input", 0, 1, 0); sp = ustr()   # Power (build 104: card 8)
    call("ui_input", 0, 1, 0); on1 = fl(sv)
    call("ui_input", 0, 1, 0); on0 = fl(sv)
    call("ui_input", 0, 0, 1); su = ustr()                                # HOME: up to the cards
    th = sym["set_theme"]
    call("ui_input", -3, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 0, 1, 0); se = ustr()   # Appearance > Theme: edit
    call("ui_input", 2, 0, 0); t2 = fl(th)                               # turn: two themes on
    call("ui_input", 0, 1, 0); call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); sc = ustr()   # done; HOME, HOME
    check("app: Settings: cards (Power opens on its first row, 'Charge from Computer' On by default (build 114), a press "
          "flips it, HOME goes up to its "
          "card); Appearance > Theme is a list (turn = next theme); HOME twice closes",
          sp == "settings:8.1" and cdef == 1.0 and on1 == 0.0 and on0 == 1.0 and su == "settings:8"
          and se == "settings:5.1:edit" and t2 == 2.0 and sc == "home:preset", f"{sp} {cdef} {on1} {on0} {su} {se} {t2} {sc}")
    call("ui_sys_button"); call("ui_input", 10, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 0, 1, 0); si = ustr()   # (build 123: past Expression Pedal)
    call("ui_input", 0, 0, 1); sib = ustr(); call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1)
    check("app: Settings > Info and Reset > Info opens (a page of lines); HOME back to its row",
          si == "settings:info" and sib == "settings:10.1", f"{si} {sib}")
    # build 109: pressing the knob (or SAVE) on a page of lines gives its line function i = -1 (-2): build 108 passed no
    # value buffer, and the Crash Log wrote through it (a MemManage fault at address 0 on a Tiny Stomp). On the pedal
    # the MPU catches it; here address 0 is memory, so watch it.
    low_w = []
    hk_ = mu.hook_add(UC_HOOK_MEM_WRITE, lambda uc, acc, a, size, v, d: low_w.append(a), begin=0, end=0x3FF)
    pages_ = [g_ for g_ in range(NGR) if gfield(g_, 20)]
    for g_ in pages_:
        call("ui_sys_button"); call("ui_settings_go", g_); call("ui_input", 0, 1, 0)
        call("ui_settings_go", g_); call("ui_save_button"); call("ui_home_button")
    mu.hook_del(hk_)
    check("app (build 109): pressing the knob or SAVE on every page of lines writes nothing near address 0",
          len(pages_) >= 7 and not low_w and ustr() == "home:preset", f"{len(pages_)} pages, writes at {low_w[:4]} {ustr()}")
    call("ui_sys_button"); call("ui_input", 6, 0, 0); call("ui_input", 0, 1, 0); sm = ustr()     # MIDI > Receive On (build 104: card 6)
    call("ui_input", 0, 1, 0); call("ui_input", 3, 0, 0); call("ui_input", 0, 1, 0); mch = fl(sym["s_midi_ch"])
    lab = bytes(mu.mem_read(call("lab_midi_ch", 3), 16)).split(b"\0")[0].decode()
    lab0 = bytes(mu.mem_read(call("lab_midi_ch", 0), 16)).split(b"\0")[0].decode()
    wf_ = lambda a, v: mu.mem_write(a, struct.pack("<f", v)); wf_(sym["s_midi_ch"], 0.0)
    call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1)
    check("app: Settings > MIDI: Receive on is a list (All channels, Channel 1..16)",
          sm == "settings:6.1" and mch == 3.0 and lab == "Channel 3" and lab0 == "All channels", f"{sm} {mch} {lab!r} {lab0!r}")
    # v49: Bluetooth has its own group (on / off, audio), after USB
    b0 = fl(sym["s_ble"])
    call("ui_sys_button"); call("ui_input", 7, 0, 0); call("ui_input", 0, 1, 0)   # (build 104: USB and Bluetooth, card 7)
    call("ui_input", 5, 0, 0); sb = ustr()                               # (rows 2, 3, 4, 6, 8: the headings skipped)
    call("ui_input", 0, 1, 0); b1 = fl(sym["s_ble"]); call("ui_input", 0, 1, 0); b2 = fl(sym["s_ble"])
    call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); a1 = fl(sym["s_bt_audio"]); call("ui_input", 0, 1, 0)
    a2 = fl(sym["s_bt_audio"])
    call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1)
    check("app: Settings > USB and Bluetooth > Bluetooth: press flips Bluetooth, then Bluetooth Audio",
          sb == "settings:7.8" and b1 == 1 - b0 and b2 == b0 and a1 == 0.0 and a2 == 1.0, f"{sb} {b0} {b1} {b2} {a1} {a2}")
    # the global EQ: a page opened from Settings (its On / Off in the card), HOME comes back to the list
    gq, gqon = sym["geq"], sym["geq_on"]
    call("ui_sys_button"); call("ui_input", 2, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 4, 0, 0)   # Sound > Global EQ (build 157: Input De-emphasis above it)
    call("ui_input", 0, 1, 0); g0 = ustr()
    call("ui_input", 0, 1, 0); gon = fl(gqon)                            # the card: on
    call("ui_input", 8, 0, 0); call("ui_input", 0, 1, 0); ge = ustr()                     # Mid: +3 dB (3 detents,
    for _ in range(3): call("ui_input", 1, 0, 0)                                            # not one fast turn)
    call("ui_input", 0, 1, 0); call("ui_input", 0, 0, 1); gb = ustr(); gmid = fl(gq + 6 * 4)
    call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); gc = ustr()
    check("app: Settings > Sound > Global EQ opens its page; the card switches it on; Mid edits geq[6]; HOME back to its row",
          g0 == "Global EQ:0" and gon == 1.0 and ge == "Global EQ:8:edit" and gmid == 3.0 and gb == "settings:2.6"
          and gc == "home:preset", f"{g0} {gon} {ge} {gmid} {gb} {gc}")
    # the G-EQ button: opens the global EQ page from Home, again switches it off, HOME back Home
    call("ui_page_button", sym["geq_block"]); b0 = ustr(); on0 = fl(gqon)
    call("ui_page_button", sym["geq_block"]); on1 = fl(gqon)
    call("ui_input", 0, 0, 1); bh = ustr()
    call("ui_sys_button"); call("ui_page_button", sym["geq_block"]); bs = ustr()
    call("ui_input", 0, 0, 1); bs2 = ustr(); call("ui_input", 0, 0, 1)
    check("app: G-EQ button: opens the global EQ page, again switches it off, HOME back Home; from Settings, back there",
          b0 == "Global EQ:0" and on0 == 1.0 and on1 == 0.0 and bh == "home:preset" and bs == "Global EQ:0"
          and bs2 == "settings:0", f"{b0} {on0} {on1} {bh} {bs} {bs2}")
    # build 92 (#19): Settings > Mixer (second) is a page: This preset, Guitar, Playback, Looper, Drums, Level meters;
    # Guitar edits mix_gtr, its bottom shows Off; HOME back to Settings; the Mixer button action opens it from Home
    mdef = (fl(sym["s_mix_gtr"]), fl(sym["s_meters"]))                  # (the settings' defaults: 0 dB, Off)
    call("ui_sys_button"); call("ui_input", 3, 0, 0); call("ui_input", 0, 1, 0); mx0 = ustr()   # (build 104: card 3)
    call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); mxe = ustr()
    for _ in range(3): call("ui_input", -1, 0, 0)
    call("ui_input", 0, 1, 0); mg3 = fl(sym["s_mix_gtr"])
    for _ in range(5): call("ui_input", 1, 0, 0)
    mxr = ustr(); call("ui_input", 0, 0, 1); mxb = ustr(); call("ui_input", 0, 0, 1)
    wf(sym["s_mix_gtr"], 0.0)
    mrows = [bytes(mu.mem_read(rd(sym["p_mixer"] + 28 * i_), 16)).split(b"\0")[0].decode() for i_ in range(6)]
    call("bind_fire", 14); mxf = ustr(); call("ui_input", 0, 0, 1); mxh = ustr()
    call("menu_do", 6); mxt = ustr(); call("ui_input", 0, 0, 1)          # (the Tiny Stomp's menu row)
    check("app (build 92): Settings > Mixer opens its page (This preset, Guitar, Playback, Looper, Drums, Level meters); "
          "Guitar edits mix_gtr; HOME back to Settings; the Mixer button action and the Tiny's menu row open it; "
          "Guitar 0 dB and Level meters Off by default",
          mdef == (0.0, 0.0) and mxt == "Mixer:0" and mx0 == "Mixer:0" and mxe == "Mixer:1:edit" and mg3 == -3.0 and mxr == "Mixer:5" and mxb == "settings:3"
          and mrows == ["This preset", "Guitar", "Playback", "Looper", "Drums", "Level meters"] and mxf == "Mixer:0"
          and mxh.startswith("home"), f"{mdef} {mxt} {mx0} {mxe} {mg3} {mxr} {mxb} {mrows} {mxf} {mxh}")
    # the EQ block: Type (a list, its own controls per type), a Graphic 10 band
    et, eg10 = sym["eq_type"], sym["eq_g10"]
    call("ui_block_button", 4, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 2, 0, 0)
    t2 = fl(et); call("ui_input", 0, 1, 0)
    call("ui_input", 6, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 2, 0, 0); call("ui_input", 0, 1, 0)
    e5 = ustr(); b500 = fl(eg10 + 4 * 4)
    call("ui_input", -9, 0, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", -2, 0, 0)
    call("ui_input", 0, 1, 0); t0 = fl(et); call("ui_input", 0, 0, 1); call("ui_input", -9, 0, 0)   # Home, the name
    check("app: EQ: Type turns to Graphic 10 (its band rows follow: 500 Hz is row 7), and back to Parametric",
          t2 == 2.0 and e5 == "EQ:7" and b500 == 2.0 and t0 == 0.0, f"{t2} {e5} {b500} {t0}")
    wf(eg10 + 4 * 4, 0.0)
    # EQ presets: a Preset row applies a curve; editing a value shows Custom (0); Flat resets; the global EQ's too
    ep, epar, gp = sym["eq_pre"], sym["eq_par"], sym["geq_pre"]
    call("eq_presets_poll"); p0 = fl(ep)                                   # Parametric, flat: "Flat" (1)
    wf(ep, 2.0); call("eq_presets_poll"); mid = fl(epar + 6 * 4); call("eq_presets_poll"); p2 = fl(ep)   # Mid scoop
    wf(epar + 7 * 4, 610.0); call("eq_presets_poll"); pc = fl(ep)          # edited: Custom
    wf(ep, 1.0); call("eq_presets_poll"); flat = [fl(epar + 4 * i) for i in range(16)]; call("eq_presets_poll"); p1 = fl(ep)
    wf(gp, 3.0); call("eq_presets_poll"); gcut = (fl(gq), fl(gq + 14 * 4)); wf(gp, 1.0); call("eq_presets_poll")
    call("ui_block_button", 4, 0); call("ui_input", 2, 0, 0); call("ui_hold"); pk = ustr()
    call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); call("ui_input", -9, 0, 0)
    check("app: EQ presets: Flat recognised; Mid scoop applies (mid -6 dB) and shows; an edit shows Custom; Flat resets;"
          " Global EQ 'Rumble + fizz cut'; the Preset row opens as a list",
          p0 == 1.0 and mid == -6.0 and p2 == 2.0 and pc == 0.0 and p1 == 1.0
          and flat == [20, 0, 100, 0, 250, 1, 0, 800, struct.unpack("<f", struct.pack("<f", 0.9))[0], 0, 2500, 1, 0, 3000, 20000, 0]
          and gcut == (40.0, 10000.0) and pk == "pick:0", f"{p0} {mid} {p2} {pc} {p1} {flat} {gcut} {pk}")
    call("ui_sys_button"); call("ui_input", 0, 0, 0); call("ui_input", 0, 1, 0)   # Footswitches > Left Footswitch
    call("ui_input", 3, 0, 0)                                              # (build 104: row 5, the headings skipped)
    wh = call("ui_wants_hold"); call("ui_hold"); sp = ustr()
    call("ui_input", 4, 0, 0); call("ui_input", 0, 1, 0); sb = ustr(); fsl = fl(sym["s_fs_l"])
    call("ui_sys_button"); sc = ustr()
    check("app: Settings list rows open as a list too (Footswitches > Left Footswitch): pick, back on the page; SYS closes",
          wh == 1 and sp == "pick:0" and sb == "settings:0.5" and fsl == 4.0 and sc == "home:preset", f"{wh} {sp} {sb} {fsl} {sc}")
    mu.mem_write(sym["s_fs_l"], struct.pack("<f", 0.0))
    pc0 = rd(sym["preset_cur"])
    call("ui_input", 0, 1, 0); sl0 = ustr()                              # the preset list, at the current one
    used = list(mu.mem_read(sym["preset_used"], 20))
    other = next(i for i in range(20) if used[i] and i != pc0)           # another saved preset
    call("ui_input", other - pc0, 0, 0); call("ui_input", 0, 1, 0); sh = ustr(); pc1 = rd(sym["preset_cur"])
    check("app: preset list: a press loads the preset and goes back to Home", sl0 == f"presets:{pc0}" and
          sh == "home:preset" and pc1 == other, f"{sl0} {sh} {pc0} -> {pc1} (want {other})")
    call("p_load", pc0)
    # v76: a preset load leaves the DSP resting until the main loop has run the model / IR pickers: one silence
    # (before, the DSP ran in between, and a USB reply there made two or three dropouts)
    h0, z0 = rd(sym["preset_hold"]), rd(sym["paused"])
    call("pk_update", pk_nam); call("pk_update", pk_ir)
    h1, z1 = rd(sym["preset_hold"]), rd(sym["paused"])
    check("app: a preset load rests the DSP through the model / IR pickers (the main loop ends it)",
          (h0, z0, h1, z1) == (1, 1, 1, 1), f"hold/paused after the load {h0}/{z0}, after the pickers {h1}/{z1}")
    wr(sym["preset_hold"], 0); wr(sym["paused"], 0)        # (what the main loop does next)
    odt = sym["od_type"]; t0 = fl(odt)
    call("ui_block_button", 1, 0); call("ui_input", 1, 0, 0); wh = call("ui_wants_hold")   # OD/FX > Type
    call("ui_hold"); sp0 = ustr()
    call("ui_input", 2, 0, 0); call("ui_input", 0, 1, 0); sb = ustr(); t1 = fl(odt)
    call("ui_hold"); call("ui_input", 0, 0, 1); sb2 = ustr()            # open again, HOME: nothing changes
    check("app: hold on a list row (OD/FX Type) opens it as a list; turn + press picks; HOME cancels",
          wh == 1 and sp0 == f"pick:{int(t0)}" and sb == "OD/FX:1" and t1 == t0 + 2 and sb2 == "OD/FX:1" and fl(odt) == t1,
          f"{wh} {sp0} {sb} {t0}->{t1} {sb2}")
    mu.mem_write(odt, struct.pack("<f", t0))
    call("ui_block_button", 2, 0); call("ui_input", 1, 0, 0); call("ui_hold"); sa = ustr()
    am = fl(sym["amp_model"]); call("ui_input", 0, 1, 0); sa2 = ustr()
    # (v37: the Model list holds only saved models, no empty slots: a press picks the one under the cursor, the
    # current one, and goes back to the page)
    check("app: Amp > Model as a list; a press picks the current model and goes back to the page",
          sa.startswith("pick:") and sa2.startswith("Amp:") and fl(sym["amp_model"]) == am, f"{sa} {sa2}")
    call("ui_input", 0, 0, 1)                                            # Home
    call("ui_input", -9, 0, 0)                                           # the preset name selected again
    wr(th, 0)
    call("ui_input", 3, 0, 0)                                  # name, then three along: Amp (position 2)
    check("app: Home turns along the chain", ustr() == "home:2", ustr())
    check("app: hold is wanted on Home", call("ui_wants_hold") == 1)
    call("ui_hold"); s1 = ustr()
    call("ui_input", -3, 0, 0); s2 = ustr()
    call("chain_normalize")
    check("app: hold picks Amp up, turning moves it (live)", s1 == "move:2" and s2 == "move:0" and order()[0] == 2,
          f"{s1!r} {s2!r} {order()}")
    check("app: no hold wanted while moving (press places at once)", call("ui_wants_hold") == 0)
    call("ui_input", 0, 1, 0); call("chain_normalize")
    check("app: press places it", ustr().startswith("home") and order() == [2, 0, 1, 3, 4, 5, 6, 7], f"{ustr()} {order()}")
    call("ui_hold"); call("ui_input", 5, 0, 0); call("chain_normalize"); mid = order()
    call("ui_input", 0, 0, 1); call("chain_normalize")
    check("app: HOME cancels: every block back", mid[5] == 2 and order() == [2, 0, 1, 3, 4, 5, 6, 7] and ustr().startswith("home"),
          f"{mid} {order()}")
    call("ui_block_button", 2, sym["blocks"])
    check("app: no hold wanted on a block page", call("ui_wants_hold") == 0)
    # the last-used log wraps: 1100 records -> one erase, still correct
    st["ops"].clear()
    for i in range(1100):
        call("preset_set_last", i % 20)
    er = [o for o in st["ops"] if o[0] == "erase"]
    check("app: last-used log: 1100 records, one sector erase, reads back the last",
          len(er) == 1 and er[0][1] == PLOG and call("preset_last") == 1099 % 20, f"{len(er)} erases")
    flash[PLOG:PLOG + 0x1000] = b"\x12" * 0x1000      # garbage: no valid record, full
    wr(sym["log_next"], 0xFFFFFFFF)
    check("app: garbage log reads as none", call("preset_last") == -1)
    call("preset_set_last", 4)
    check("app: ... and is erased and reused", call("preset_last") == 4)
    # 8. settings: charge_usb by command, saved by name in their own sector (0xF59000), loaded back
    SET = 0x00F59000
    st["ops"].clear()
    cmd("charge_usb 1")
    check("app: 'charge_usb 1' sets the setting and writes nothing yet", fl(sv) == 1.0 and not st["ops"], str(fl(sv)))
    sg0 = rd(sym["settings_gen"])
    r = call("settings_save")
    sg1 = rd(sym["settings_gen"]); call("settings_save"); sg2 = rd(sym["settings_gen"])
    pg0 = rd(sym["preset_list_gen"]); call("presets_scan"); pg1 = rd(sym["preset_list_gen"])
    check("app (build 131): sgen counts settings saves (not a save with nothing changed); pgen doesn't move on a scan "
          "of an unchanged preset list ('presets' scans: the Manager read it again and again)",
          sg1 == sg0 + 1 and sg2 == sg1 and pg1 == pg0, f"{sg0} {sg1} {sg2} {pg0} {pg1}")
    check("app: settings_save writes only the settings sector", r == 0 and st["ops"] and
          all(SET <= a and a + n <= SET + 0x1000 for _, a, n, _w in st["ops"]) and flash[SET:SET + 4] == b"OSPR" and
          b"charge_usb" in flash[SET:SET + 0x100], f"{r} {[(o[0], hex(o[1]), o[2]) for o in st['ops']][:4]}")
    st["ops"].clear()
    call("settings_save")
    check("app: settings_save with nothing changed writes nothing", not st["ops"])
    wr(sv, 0)
    call("settings_load")
    check("app: settings_load reads it back", fl(sv) == 1.0, str(fl(sv)))
    flash[SET:SET + 0x1000] = b"\xff" * 0x1000
    wr(sv, 0)
    call("settings_load")
    check("app: nothing saved: the default stays", fl(sv) == 0.0, str(fl(sv)))
    # build 109: a second settings image (0xF5B000) for what doesn't fit the first. It's read first, so the first wins
    # when both hold a setting; once everything fits the first again, a leftover second image is erased.
    SET2 = 0x00F5B000
    def img_(pairs):
        body = b"\0" * 24 + b"".join(k.encode().ljust(16, b"\0") + struct.pack("<f", v) for k, v in pairs)
        return b"OSPR" + struct.pack("<II", 1, len(pairs)) + struct.pack("<I", zlib.crc32(body)) + body
    first_ = bytes(flash[SET:SET + 0x1000])
    flash[SET2:SET2 + 0x1000] = img_([("charge_usb", 1.0), ("out_stereo", 0.0)]).ljust(0x1000, b"\xff")
    flash[SET:SET + 0x1000] = img_([("out_stereo", 1.0)]).ljust(0x1000, b"\xff")
    wr(sv, 0); wf(sym["s_out_stereo"], 0.0)
    call("settings_load")
    c2, o2 = fl(sv), fl(sym["s_out_stereo"])
    st["ops"].clear()
    wf(sym["s_out_stereo"], 0.0)
    call("settings_save")
    e2 = flash[SET2:SET2 + 0x1000] == b"\xff" * 0x1000
    one = all(SET <= a and a + n <= SET + 0x1000 or SET2 <= a and a + n <= SET2 + 0x1000 for _, a, n, _w in st["ops"])
    st["ops"].clear(); wr(sv, 1); call("settings_save")
    no2 = st["ops"] and not any(SET2 <= a < SET2 + 0x1000 for _, a, n, _w in st["ops"])
    check("app (build 109): settings: a second image is read (the first wins); a leftover one is erased once all fit; "
          "then only the first is written", c2 == 1.0 and o2 == 1.0 and e2 and one and no2,
          f"charge {c2} stereo {o2} erased {e2} ranges {one} only-first {no2}")
    wr(sv, 0); wf(sym["s_out_stereo"], 1.0); call("settings_save")
    flash[SET:SET + 0x1000] = first_
    so = sym["s_out_stereo"]                               # build 77: Settings > Audio > Output (0 Mono, 1 Stereo)
    default_st = fl(so)                                    # (Stereo by default since build 81)
    wf(so, 0.0)
    call("settings_save")
    saved = b"out_stereo" in flash[SET:SET + 0x1000]
    wf(so, 1.0)
    call("settings_load")
    back = fl(so)
    wf(so, 0.0)
    check("app: Output (out_stereo): Stereo by default; Mono saved and loaded back", default_st == 1.0 and saved
          and back == 0.0, f"{default_st} {saved} {back}")
    # 8a. crash record: the code in ITCM is compared with the app's copy in flash (0x40000: custom only, v32)
    app = Path(elf_path).with_suffix(".bin").read_bytes()
    flash[0x40000:0x40000 + len(app)] = app
    FR = 0x2003E000
    for i, v in enumerate([1, 2, 3, 4, 5, 0x10175, 0xFE72, 0x21000048]):
        wr(FR + 4 * i, v)
    CR = 0x00F5A000
    rec = lambda: struct.unpack_from("<32I", flash, CR)
    call("app_fault_report", FR, 3)
    r = rec()
    import re                                               # (the build number: firmware/version.mk's BUILD)
    fwb = int(re.search(r"^BUILD\s*=\s*(\d+)", (Path(__file__).resolve().parent.parent / "firmware/version.mk").read_text(), re.M).group(1))
    check("crash record: magic, build, PC, and the code found intact", r[0] == 0x3243534F and r[26] == fwb and
          r[9] == 0xFE72 and r[27] == 0, f"magic {r[0]:#x} build {r[26]} pc {r[9]:#x} code_bad {r[27]}")
    old = rd(0xFE70)
    wr(0xFE70, 0xDEADBEEF)
    call("app_fault_report", FR, 3)
    r = rec()
    check("crash record: one changed word of code is found (where, what it is, what it was)",
          r[27] == 1 and r[28] == 0xFE70 and r[29] == 0xFE70 and r[30] == 0xDEADBEEF and r[31] == old,
          f"bad {r[27]} first {r[28]:#x} last {r[29]:#x} is {r[30]:#x} was {r[31]:#x}")
    wr(0xFE70, old)
    flash[CR:CR + 0x1000] = FLASH0[CR:CR + 0x1000]
    flash[0x40000:0x40000 + len(app)] = FLASH0[0x40000:0x40000 + len(app)]

    # 8b. themes: theme_color starts a Custom theme from the one in use; theme <n> selects; saved with the settings
    th, tcs = sym["set_theme"], sym["tc"]
    wr(th, 0); call("theme_apply")                            # Midnight in use (as at power-on)
    cmd("theme_color accent FF0000")
    tcv = [fl(tcs + 4 * i) for i in range(16)]
    check("app: 'theme_color accent FF0000': Custom theme, the rest copied from the theme in use",
          fl(th) == 8 and tcv[3] == 0xFF0000 and tcv[0] != 0 and tcv[4] != 0 and tcv[8] == 0,
          f"theme {fl(th)} bg {int(tcv[0]):06X} accent {int(tcv[3]):06X} text {int(tcv[4]):06X} gate {int(tcv[8]):06X}")
    cmd("theme_color nosuchrole 123456"); cmd("theme_color bg 12345")
    check("app: theme_color refuses a bad role or colour", fl(tcs) == tcv[0])
    st["ops"].clear()
    call("settings_save")
    check("app: the custom colours are saved with the settings", b"tc_accent" in flash[SET:SET + 0x1000] and
          b"theme" in flash[SET:SET + 0x1000], f"{len(st['ops'])} ops")      # (the record: up to 4 KB)
    cmd("theme 3")
    check("app: 'theme 3' selects a built-in theme", fl(th) == 3, str(fl(th)))
    mu.mem_write(sym["s_bar"], struct.pack("<f", 0.0))
    call("act_reset", 1); mid = fl(th)
    call("act_reset", 1)
    check("app: Reset all settings: the first press only arms it, the second resets (theme, footswitch bar)",
          mid == 3 and fl(th) == 0 and fl(sym["s_bar"]) == 1.0 and fl(tcs + 12) == 0xFFB030, f"{mid} {fl(th)} {fl(sym['s_bar'])}")
    call("settings_save")
    wr(th, 0)
    # 8c. Settings in the audio path (proc, the DSP interrupt's processor): the DSP and USB calls stubbed, so only
    # the routing is tested: input trim, Record (processed / dry / both) and its level, Pedal sound to outputs
    seen = {}
    def stub(name, grab=None):
        def h(uc, addr, size, d):
            if grab: seen[name] = grab(uc)
            uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
        a0 = sym[name] & ~1
        hd = mu.hook_add(UC_HOOK_CODE, h, begin=a0, end=a0)
        mu.ctl_remove_cache(a0, a0 + 4)        # (code translated before the hook was added wouldn't see it)
        return hd
    def grab_dsp(uc):                                  # the input's first sample, and the dsp_params it got
        seen["params"] = bytes(uc.mem_read(uc.reg_read(UC_ARM_REG_R3), 1508))   # (sizeof (struct dsp_params), build 139)
        return rf(uc.reg_read(UC_ARM_REG_R0))
    hk = [stub("dsp_process", grab_dsp), stub("usb_audio_record"), stub("usb_audio_play")]
    IN, OL, OR = 0x2023C000, 0x2023C100, 0x2023C200
    sym["proc_fn"] = next(x["st_value"] for x in elf.get_section_by_name(".symtab").iter_symbols()
                          if x.name == "proc" and x["st_info"]["type"] == "STT_FUNC")   # (audio.c has a variable "proc")
    fill = lambda a, v: mu.mem_write(a, struct.pack("<32f", *([v] * 32)))
    rd32 = lambda a: struct.unpack("<32f", bytes(mu.mem_read(a, 128)))
    fill(IN, 0.25); fill(sym["rec_tap"], 0.1); fill(sym["usb_l"], 0.0); fill(sym["usb_r"], 0.0)
    # build 157: Input De-emphasis (the input's treble lift taken out) is the first thing proc does. Dry (Record) is its
    # output. On: it matches the filter worked out here, sample by sample (a step, then the highest frequency); off:
    # the input as it arrives. The routing tests below run with it off (their constant input exactly as it arrives).
    def flat_ref(xs, z=0.0):
        b0, b1, a1 = 0.442759003, -0.284311511, -0.841552508
        ys = []
        for x in xs:
            y = b0 * x + z; z = b1 * x - a1 * y; ys.append(y)
        return ys
    wf(sym["s_in_flat"], 1.0); wf(sym["in_flat"], 1.0); wf(sym["in_flat_w"], 1.0); wf(sym["in_flat_z"], 0.0)
    wr(sym["rec_src"], 1); wf(sym["in_gain"], 1.0); wf(sym["rec_gain"], 1.0)
    alt = [0.25 if i % 2 == 0 else -0.25 for i in range(32)]
    xs = [0.25] * 32 * 8 + alt * 8
    got = []
    for k in range(16):
        mu.mem_write(IN, struct.pack("<32f", *xs[32 * k:32 * k + 32])); call("proc_fn", IN, OL, OR, 32)
        got += rd32(sym["rec_l"])
    ref = flat_ref(xs)
    fl_err = max(abs(g_ - r_) for g_, r_ in zip(got, ref))
    fl_dc, fl_ny = got[32 * 8 - 1], max(abs(v) for v in got[-32:])
    wf(sym["in_flat"], 0.0)
    mu.mem_write(IN, struct.pack("<32f", *alt)); call("proc_fn", IN, OL, OR, 32); fl_glide = rd32(sym["rec_l"])
    fl_w1 = fl(sym["in_flat_w"])
    for _ in range(15): call("proc_fn", IN, OL, OR, 32)                # (10 ms: 480 samples)
    fl_off = rd32(sym["rec_l"])
    check("app (build 157): Input De-emphasis: the filter as worked out (a step, then the highest frequency), unity in the "
          "bass, -8 dB at the top; off glides over 10 ms (no jump), then the input as it arrives",
          fl_err < 1e-5 and abs(fl_dc - 0.25) < 1e-4 and abs(fl_ny - 0.25 * 0.39482) < 1e-3
          and abs(fl_w1 - (1 - 32 / 480)) < 1e-6 and abs(abs(fl_glide[0]) - fl_ny) < 0.01
          and fl_off == tuple(alt) and fl(sym["in_flat_w"]) == 0.0,
          f"{fl_err} {fl_dc} {fl_ny} {fl_w1} {fl_glide[0]} {fl_off[:2]}")
    wf(sym["s_in_flat"], 0.0); wf(sym["in_flat"], 0.0); wf(sym["in_flat_w"], 0.0); wf(sym["in_flat_z"], 0.0)
    fill(IN, 0.25)
    def run(src, ig, rg, mon):
        fill(OL, 0.5); fill(OR, 0.0)
        wr(sym["rec_src"], src); wf(sym["in_gain"], ig); wf(sym["rec_gain"], rg); wf(sym["monitor"], mon)
        call("proc_fn", IN, OL, OR, 32)
        return rd32(sym["rec_l"])[5], rd32(sym["rec_r"])[5], rd32(OL)[5], seen.get("dsp_process"), rd32(OR)[5]
    r0 = run(0, 1.0, 1.0, 1.0); r1 = run(1, 1.0, 2.0, 1.0); r2 = run(2, 2.0, 1.0, 0.0)
    pm = seen["params"]
    wr(sym["out_st"], 1); fill(sym["rec_tap_r"], 0.3)       # build 77: stereo (the chain stubbed: it writes no side)
    r3 = run(0, 1.0, 1.0, 1.0); ps = seen["params"]; r4 = run(2, 1.0, 1.0, 1.0)
    wr(sym["out_st"], 0)
    st_par = struct.pack("<fII", 1.0, OR, sym["rec_tap_r"]) in ps and struct.pack("<I", OR) not in pm
    wf(sym["eq_type"], 1.0); wf(sym["eq_g6"] + 3 * 4, 5.0); wf(sym["eq_g6"] + 6 * 4, -2.0)
    wf(sym["geq_on"], 1.0); wf(sym["geq"] + 6 * 4, 3.0)
    run(0, 1.0, 1.0, 1.0)
    pv = struct.unpack_from("<87f", seen["params"])                   # dsp_params: eq_type at float 37, eq_k 38.., geq 54, 55..
    wf(sym["eq_type"], 0.0); wf(sym["eq_g6"] + 3 * 4, 0.0); wf(sym["eq_g6"] + 6 * 4, 0.0)
    wf(sym["geq_on"], 0.0); wf(sym["geq"] + 6 * 4, 0.0)
    check("app: the DSP gets the EQ type and that type's knobs (Graphic 6: 1.2 kHz +5, level -2), and the global EQ",
          pv[37] == 1.0 and pv[38 + 3] == 5.0 and pv[38 + 6] == -2.0 and pv[38 + 7] == 0.0 and pv[54] == 1.0
          and pv[55 + 6] == 3.0 and pv[55 + 7] == 800.0, f"{pv[37:54]} {pv[54:71]}")
    # build 92 (#19): the Mixer's Guitar (mix_gtr) scales the outputs, not USB's Processed; its bottom (Off) mutes them;
    # a change glides. This preset (p_vol) and, with Level meters on, the meters' array reach the DSP; the interrupt's
    # own meters (the input after its trim); the status line's lv= / lvb= only while the meters are on
    pf0 = bytes(mu.mem_read(sym["PF"], 24))                             # (the UI prefs the older tests set: kept)
    def gtr(db_, settle=True):
        wf(sym["s_mix_gtr"], db_); call("prefs_apply"); mu.mem_write(sym["PF"], pf0)
        if settle: wf(sym["s_gtr"], fl(sym["gtr_gain"]))                  # (past its glide)
        return run(0, 1.0, 1.0, 1.0)
    g6, goff = gtr(-6.0), gtr(-40.0)
    g0_ = gtr(0.0)
    wf(sym["s_gtr"], 1.0); gg = gtr(-40.0, False); gtr(0.0)
    MTR_IN = 2 * 21 + 1                                                  # (main.c: after os_dsp.h's DSP_METERS; build 139: 21 instances)
    mpk = lambda k_: struct.unpack("<f", bytes(mu.mem_read(sym["mtr_pk"] + 4 * k_, 4)))[0]
    mu.mem_write(sym["mtr_pk"], bytes(4 * 47))
    PV = 1500                                                            # (dsp_params: vol_db, meter; build 139: + 2 copies, 4 bytes of rows)
    wf(keyaddr["p_vol"], -4.5); run(0, 1.0, 1.0, 1.0); pv_off = seen["params"][PV:PV + 8]; pk_off = mpk(MTR_IN)
    wr(sym["mtr_on"], 1); run(0, 2.0, 1.0, 1.0); pv_on = seen["params"][PV:PV + 8]; pk_on = mpk(MTR_IN)   # (vol_db, meter: the last)
    wr(sym["mtr_on"], 0); wf(keyaddr["p_vol"], 0.0)
    check("app (build 92): the Mixer's Guitar: -6 dB halves the outputs, not USB's Processed; Off mutes them; 0 dB as "
          "before; a change glides (no jump)",
          abs(g6[2] - 0.5 * 10 ** (-6 / 20)) < 1e-4 and g6[0] == r0[0] and goff[2] == 0.0 and goff[0] == r0[0]
          and g0_[0] == r0[0] and g0_[2] == r0[2] and 0.45 < gg[2] < 0.5, f"{g6} {goff} {g0_} {gg}")
    check("app (build 92): This preset (p_vol) reaches the DSP; the meters only while on (the DSP's array, the input "
          "after its trim)",
          pv_off == struct.pack("<fI", -4.5, 0) and pv_on == struct.pack("<fI", -4.5, sym["mtr_pk"]) and pk_off == 0.0
          and abs(pk_on - 0.5) < 1e-6, f"{pv_off.hex()} {pv_on.hex()} {pk_off} {pk_on}")
    SB = 0x2023C400
    sstr = lambda: (call("meters_status", SB), bytes(mu.mem_read(SB, 600)).split(b"\0")[0].decode())[1]
    call("meters_poll", 1000); so0 = sstr()
    wf(sym["s_meters"], 1.0); call("meters_poll", 2000); run(0, 1.0, 1.0, 1.0); call("meters_poll", 2100); so1 = sstr()
    call("meters_poll", 3200); so2 = sstr()                              # (1 s later (or more), nothing since: 20 dB down)
    wf(sym["s_meters"], 0.0); call("meters_poll", 3300); so3 = sstr()
    cl = rd(sym["chain_len"]) & 0xFF
    check("app (build 92): status: no lv= while the meters are off; on: lv=in,out,play,loop,drums (dBFS, -99 silence) "
          "and lvb= a pair per chain block; down 20 dB/s",
          so0 == "" and so3 == "" and so1.startswith(" lv=-12,-99,-99,-99,-99 lvb=") and so1.count(":") == 2 * cl
          and so2.startswith(" lv=-32,"), f"{so0!r} {so1!r} {so2[:30]!r} {so3!r} {cl}")
    for h in hk:
        mu.hook_del(h)
    wr(sym["rec_src"], 0); wf(sym["in_gain"], 1.0); wf(sym["rec_gain"], 1.0); wf(sym["monitor"], 1.0)
    close = lambda t, w: all(abs(x - y) < 1e-6 for x, y in zip(t, w))
    check("app: USB Record: processed on both sides (default)", close(r0[:3], (0.1, 0.1, 0.5)), str(r0))
    check("app: USB Record: dry (the input as it arrives) at +6 dB record level", close(r1[:2], (0.5, 0.5)), str(r1))
    check("app: Input trim feeds the chain (dry stays untrimmed); Both = processed L, dry R; outputs off = silence",
          close(r2[:4], (0.1, 0.25, 0.0, 0.5)), str(r2))
    check("app: Mono: the right output is the left", close((r0[2], r0[4]), (0.5, 0.5)), str(r0))
    check("app: Stereo: the DSP gets out_stereo, the right output and tap; Processed records both sides, Both their "
          "mix and dry; the right output its own", st_par and close((r3[0], r3[1], r3[2], r3[4]), (0.1, 0.3, 0.5, 0.0))
          and close(r4[:2], (0.2, 0.25)), f"{st_par} {r3} {r4}")

    # 8e. The tuner (v39). Footswitches (fs_input, every 10 ms): both within the chord window open it; a single press
    # does its own job after FS_CHORD_MS (80 ms) or on release; in the tuner any press leaves; the chord's presses are
    # swallowed until both are up. Audio (proc): a 12 ms crossfade to the dry input at the master level, then the
    # chain rests (dsp_process not called); Mute; on the way back the chain's tails are cleared (dsp_reset, while it
    # rests) and it fades in again. tuner_feed / dsp_reset are stubbed (counted).
    cnt = {"dsp_process": 0, "tuner_feed": 0, "dsp_reset": 0}
    def counter(name):
        def g(uc):
            cnt[name] += 1
            return rf(uc.reg_read(UC_ARM_REG_R0)) if name == "dsp_process" else None
        return g
    hk = [stub("dsp_process", counter("dsp_process")), stub("tuner_feed", counter("tuner_feed")),
          stub("dsp_reset", counter("dsp_reset")), stub("usb_audio_record"), stub("usb_audio_play")]
    rb = lambda name: struct.unpack("<i", bytes(mu.mem_read(sym[name], 4)))[0]
    mod_in = lambda p, h, t: call("btn_input", p << 4, h << 4, t)   # (v56: module button i = bit 4 + i)
    rb_f = lambda name: struct.unpack("<f", bytes(mu.mem_read(sym[name], 4)))[0]
    for _ in range(4):                                         # Home (on the Name page the footswitches move the cursor)
        if ustr().startswith("home"): break
        call("ui_input", 0, 0, 1)
    st0 = ustr()
    gate0, drive0 = fl(sym["gate_on"]), fl(sym["drive_on"])
    wf(sym["s_fs_l"], 2.0); wf(sym["s_fs_r"], 3.0)            # left: Gate on / off, right: Drive on / off
    fsi = lambda l, r, held, ms: call("fs_input", l, r, ms if l else 0, ms if r else 0, held, ms)
    fsi(1, 0, 1, 1000); pend = rb("fs_pend"); g1 = fl(sym["gate_on"])
    fsi(0, 1, 3, 1030); t_on, sw, sus = rb("tun_on"), rb("fs_swallow"), rb("suspended")
    fsi(0, 0, 0, 1200); sw2 = rb("fs_swallow")
    wr(sym["tun_idle"], 1)                                     # (as if the chain rested)
    fsi(1, 0, 1, 1300); t_off, req, sus2, rs = rb("tun_on"), rb("tun_req"), rb("suspended"), cnt["dsp_reset"]
    fsi(0, 0, 0, 1400); wr(sym["tun_idle"], 0)
    check("app: tuner: both footswitches (30 ms apart) open it (UI suspended), neither block toggled; a press leaves "
          "(chain reset once, UI back); the presses are swallowed until released",
          pend == 0 and g1 == gate0 and t_on == 1 and sw == 1 and sus == 1 and sw2 == 0 and t_off == 0 and req == 0
          and sus2 == 0 and rs == 1 and fl(sym["gate_on"]) == gate0 and fl(sym["drive_on"]) == drive0,
          f"{st0} {pend} {g1} {t_on} {sw} {sus} {sw2} {t_off} {req} {sus2} {rs}")
    fsi(1, 0, 1, 2000); fsi(0, 0, 1, 2050); g50 = fl(sym["gate_on"]); fsi(0, 0, 1, 2080); g80 = fl(sym["gate_on"])
    fsi(0, 0, 0, 2200)
    fsi(0, 1, 2, 3000); d0 = fl(sym["drive_on"]); fsi(0, 0, 0, 3020); d20 = fl(sym["drive_on"])
    fsi(1, 0, 1, 4000); fsi(0, 0, 1, 4090); fsi(0, 1, 3, 4100); far = rb("tun_on"); fsi(0, 0, 0, 4110)
    check("app: tuner: a single press waits for the other footswitch (not yet at 50 ms, done at 80 ms; a quick tap on "
          "release); presses 100 ms apart are two presses, no tuner",
          g50 == gate0 and g80 == 1.0 - gate0 and d0 == drive0 and d20 == 1.0 - drive0 and far == 0
          and fl(sym["gate_on"]) == gate0 and fl(sym["drive_on"]) == drive0, f"{g50} {g80} {d0} {d20} {far}")
    wr(sym["rem_fs"], 2); fsi(0, 0, 0, 5000); u_on = rb("tun_on")
    wr(sym["rem_fs"], 1); fsi(0, 0, 0, 5010); u_off = rb("tun_on")
    check("app: tuner: USB 'ui fsboth' opens it, 'ui fsr' leaves", u_on == 1 and u_off == 0, f"{u_on} {u_off}")
    wf(sym["s_fs_l"], 0.0); wf(sym["s_fs_r"], 1.0)
    # audio
    wf(sym["level"], 0.5); wr(sym["rec_src"], 0); wf(sym["in_gain"], 1.0); wf(sym["rec_gain"], 1.0); wf(sym["monitor"], 1.0)
    fill(IN, 0.25)
    def blocks(n):
        for _ in range(n):
            fill(OL, 0.5); fill(OR, 0.0)
            call("proc_fn", IN, OL, OR, 32)
        return rd32(OL)[31], rd32(sym["rec_l"])[31]
    blocks(200)                                                 # (the dry level's glide settles)
    for k in cnt: cnt[k] = 0
    wr(sym["tun_req"], 1)
    o1, _ = blocks(1); c1 = dict(cnt)
    blocks(16); last_in = seen.get("dsp_process"); c17 = dict(cnt)
    blocks(2); c19 = dict(cnt)
    o_di, r_di = blocks(10); c29 = dict(cnt); idle = rb("tun_idle")
    x1 = 32 / (48000 * 0.012)
    check("app: tuner audio: a 12 ms crossfade (the chain still runs, its input fading), then the chain rests and the "
          "output is the dry input at the master level (0.25 x 0.5); USB records it; the tuner is fed every block",
          abs(o1 - (0.5 * (1 - x1) + 0.125 * x1)) < 1e-5 and c17["dsp_process"] == 17 and 0 < last_in < 0.25 * 0.12
          and c19["dsp_process"] == 18 and c29["dsp_process"] == 18 and abs(o_di - 0.125) < 1e-5 and abs(r_di - 0.25) < 1e-6
          and c29["tuner_feed"] == 29 and idle == 1, f"{o1} {last_in} {c17} {c19} {c29} {o_di} {r_di} {idle}")
    wf(sym["s_tun_out"], 1.0); o_m, r_m = blocks(150); wf(sym["s_tun_out"], 0.0); blocks(150)
    check("app: tuner audio: Mute silences the output (glided) and the recording", abs(o_m) < 1e-4 and r_m == 0.0, f"{o_m} {r_m}")
    for k in cnt: cnt[k] = 0
    wr(sym["tun_req"], 0)
    ob1, _ = blocks(1); blocks(18); c19b = dict(cnt); ob, _ = blocks(5); c24 = dict(cnt); idle2 = rb("tun_idle")
    check("app: tuner audio: back to the chain: it runs again at once, crossfaded (12 ms); then the tuner isn't fed",
          abs(ob1 - (0.125 * (1 - x1) + 0.5 * x1)) < 1e-5 and c19b["dsp_process"] == 19 and abs(ob - 0.5) < 1e-6
          and c24["tuner_feed"] == 18 and idle2 == 0, f"{ob1} {c19b} {ob} {c24} {idle2}")
    drl = lambda: rf(sym["DR"] + 8)                         # (struct drums: pat, bpm, level)
    dg = rf(sym["dr_gain"]); wf(sym["s_tun_out"], 1.0); blocks(50); d_out = drl()
    wr(sym["tun_req"], 1); blocks(50); d_in = drl(); wr(sym["tun_req"], 0); blocks(50); d_back = drl()
    wf(sym["s_tun_out"], 0.0); wr(sym["tun_req"], 1); blocks(50); d_di = drl(); wr(sym["tun_req"], 0); blocks(50)
    check("app (build 91): the drums with Output while tuning: Mute: at their level x the knob with the tuner closed "
          "(before: silent all the time), silent while it is open; with Dry signal they play in the tuner too",
          abs(d_out - dg * 0.5) < 1e-5 and d_in == 0.0 and abs(d_back - dg * 0.5) < 1e-5 and abs(d_di - dg * 0.5) < 1e-5,
          f"{d_out} {d_in} {d_back} {d_di} {dg}")
    for h in hk:
        mu.hook_del(h)
    wf(sym["level"], 0.45)

    # 8d. Mod / Delay / Reverb types reach the DSP (v34): mod_type 71, mod_k 72.., delay_type 77, delay_k 78.., rev 82, 83..
    hk = [stub("dsp_process", grab_dsp), stub("usb_audio_record"), stub("usb_audio_play")]
    setf("mod_type", 7); setf("env_q", 0.9); setf("delay_type", 2); setf("tape_wow", 0.8); setf("rev_type", 4); setf("shim_amt", 0.7)
    run(0, 1.0, 1.0, 1.0)
    for h in hk:
        mu.hook_del(h)
    pv = struct.unpack_from("<87f", seen["params"])
    check("app: the DSP gets the Mod / Delay / Reverb type and that type's knobs (Env filter Q, Tape wow, Shimmer)",
          pv[71] == 7 and abs(pv[72 + 2] - 0.9) < 1e-6 and pv[77] == 2 and abs(pv[78 + 2] - 0.8) < 1e-6 and pv[82] == 4
          and abs(pv[83 + 1] - 0.7) < 1e-6, f"{pv[71:87]}")
    for k_, v_ in (("mod_type", 0), ("env_q", 0.5), ("delay_type", 0), ("tape_wow", 0.4), ("rev_type", 0), ("shim_amt", 0.5)):
        setf(k_, v_)
    # tap tempo: a footswitch set to it (2 + 8 blocks); four taps 500 ms apart, Tap note dotted 1/8 -> 375 ms
    setf("delay_note", 1); setf("delay_ms", 350)
    mu.mem_write(sym["s_fs_r"], struct.pack("<f", 10.0))
    for t_ in (10000, 10500, 11000, 11500):
        wr(sym["main_ms"], t_); call("fs_action", 1)
    tms = getf("delay_ms")
    wr(sym["main_ms"], 20000); call("fs_action", 1); tms2 = getf("delay_ms")          # a long gap starts over
    mu.mem_write(sym["s_fs_r"], struct.pack("<f", 1.0)); setf("delay_ms", 350); setf("delay_note", 1)
    check("app: tap tempo: 4 taps at 120 BPM, dotted 1/8 -> 375 ms; a tap after a long gap changes nothing",
          tms == 375 and tms2 == 375, f"{tms} {tms2}")
    # build 86 (issue #16): each factory Delay's Sync. Tempo (0, the default): once there is a tempo, its time is the
    # tempo x Tap note, always (a load, a scene, a new Tap note); Own (1): its Time, taps and clock leave it.
    beat0 = rd(sym["tap_beat"]); d2 = {k_: getf(k_) for k_ in ("delay2_type", "delay2_k4", "delay2_k5", "delay2_k6")}
    setf("delay2_type", 0); setf("delay2_k4", 600); setf("delay2_k5", 1); setf("delay2_k6", 1)   # Delay 2: Own, 600 ms
    mu.mem_write(sym["s_fs_r"], struct.pack("<f", 10.0))
    for t_ in (30000, 30500, 31000, 31500):
        wr(sym["main_ms"], t_); call("fs_action", 1)
    mu.mem_write(sym["s_fs_r"], struct.pack("<f", 1.0))
    s1 = (getf("delay_ms"), getf("delay2_k4"))
    setf("delay_note", 0); call("dly_sync_poll"); s2 = getf("delay_ms")                  # a new Tap note: 1/4 = 500
    setf("delay_ms", 350); call("dly_sync_poll"); s3 = getf("delay_ms")                  # (as a load sets it): back to 500
    check("app (build 86): Sync: taps set the Delay on Tempo (375 ms), not Delay 2 on Own (600); a new Tap note and a "
          "loaded time follow the tempo at once", s1 == (375, 600) and s2 == 500 and s3 == 500, f"{s1} {s2} {s3}")
    RS = 28                                                # struct ui_param: name, v, min, max, step, fmt, readonly, label
    def page_rows():                                       # the main Delay's page: (name, readonly) per row
        a_ = call("tv_page", 2, BUF) & 0xFFFFFFFF; n_ = bytes(mu.mem_read(BUF, 1))[0]
        out = []
        for j_ in range(n_):
            r_ = bytes(mu.mem_read(a_ + RS * j_, RS))
            out.append((bytes(mu.mem_read(struct.unpack("<I", r_[:4])[0], 12)).split(b"\0")[0].decode(), r_[21]))
        return out
    tempo_rows = page_rows()
    setf("delay_sync", 1); own_rows = page_rows()
    setf("delay_ms", 420); call("dly_sync_poll"); s4 = getf("delay_ms")                  # Own: its Time stays
    ro_ = dict(tempo_rows)
    check("app (build 86): the Delay page: Sync before Tap note; on Tempo the Time row is read-only; on Own the Tap "
          "note row goes and the Time is its own",
          [n_ for n_, _ in tempo_rows][-2:] == ["Sync", "Tap note"] and ro_.get("Time") == 1 and ro_.get("Mix") == 0
          and len(own_rows) == len(tempo_rows) - 1 and "Tap note" not in dict(own_rows) and dict(own_rows).get("Time") == 0
          and s4 == 420, f"{tempo_rows} {own_rows} {s4}")
    setf("delay_sync", 0); wr(sym["dly_hold"], 1); setf("delay_ms", 350); call("dly_sync_poll"); s5 = getf("delay_ms")
    mu.mem_write(sym["s_fs_r"], struct.pack("<f", 10.0))
    for t_ in (50000, 50500, 51000, 51500):
        wr(sym["main_ms"], t_); call("fs_action", 1)
    mu.mem_write(sym["s_fs_r"], struct.pack("<f", 1.0))
    s6 = getf("delay_ms"); h6 = rd(sym["dly_hold"])
    check("app (build 86): Settings > MIDI > Delays at a load: Keep saved time holds a load's time until the next "
          "tempo (taps)", s5 == 350 and s6 == 500 and h6 == 0, f"{s5} {s6} {h6}")
    for k_, v_ in d2.items(): setf(k_, v_)
    wr(sym["tap_beat"], beat0); setf("delay_note", 1); setf("delay_ms", 350); setf("delay_sync", 0)
    # the Mod page follows its type (Type row, then that type's controls)
    call("ui_block_button", 5, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0)
    for _ in range(6): call("ui_input", 1, 0, 0)                         # (one detent at a time: no fast turn)
    call("ui_input", 0, 1, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 1, 0, 0); r_ = ustr()
    spd = getf("rot_speed"); mt_ = getf("mod_type")
    setf("rot_speed", 0); setf("mod_type", 0); call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); call("ui_input", -9, 0, 0)
    check("app: Mod > Type to Rotary; its Speed row is a Slow / Fast list", mt_ == 6 and spd == 1 and r_ == "Mod:2:edit", f"{mt_} {spd} {r_}")

    # 8e2. Long replies (v71b): sent in pieces of one line. "help" was 3074 bytes in the 3072 buffer, and
    # "settings" with every setting unsaved (after a restore) 4.8 KB: both over the stack.
    raw = bytearray()
    def grab_raw(uc):
        a_, b = uc.reg_read(UC_ARM_REG_R0), b""
        while b"\0" not in b:
            b += bytes(uc.mem_read(a_ + len(b), 64))
        raw.extend(b.split(b"\0")[0])
    hk = [stub("usb_write", grab_raw)]
    nsk = next(x["st_size"] for x in elf.get_section_by_name(".symtab").iter_symbols() if x.name == "set_saved") // 4
    saved = bytes(mu.mem_read(sym["set_saved"], 4 * nsk))
    mu.mem_write(sym["set_saved"], struct.pack("<f", -12345.0) * nsk)   # every setting: "(not saved yet)"
    replies = {}
    for c in ("settings", "help", "cc targets"):
        raw.clear()
        cmd(c)
        replies[c] = bytes(raw).decode()
    mu.mem_write(sym["set_saved"], saved)
    for h in hk:
        mu.hook_del(h)
    st_ = replies["settings"]
    check("app: 'settings', every setting unsaved: one whole line, every setting (no overflow)",
          st_.endswith("\r\n") and st_.count("\r\n") == 1 and st_.count("=") == nsk and
          st_.count(" (not saved yet)") == nsk and len(st_) > 3072, f"{len(st_)} bytes, {st_.count('=')} of {nsk}")
    hl = replies["help"]
    check("app: 'help': one whole line, every key and the usage",
          hl.endswith("\r\n") and hl.count("\r\n") == 1 and hl.startswith("params: ") and "| upload <len>" in hl,
          f"{len(hl)} bytes")
    check("app: 'cc targets': one whole line", replies["cc targets"].startswith("cc targets ") and
          replies["cc targets"].count("\r\n") == 1, replies["cc targets"][:40])

    # 8f. The control layer (v40):the footswitches and USB change things through ctl_*; ctl_feed (every main-loop
    # pass) turns every change, from anywhere, into "ev key=value" lines on USB when "events on", but not the ones
    # USB made itself; a preset load is one "ev preset=N" line, not one per key. usb_write is stubbed (captured).
    out = []
    def grab_write(uc):
        a_, b = uc.reg_read(UC_ARM_REG_R0), b""                # (v64: up to the NUL, however long: 'fb' sends 2 KB pieces)
        while b"\0" not in b and len(b) < 8192:
            b += bytes(uc.mem_read(a_ + len(b), 64))
        b = b.split(b"\0")[0].decode()
        out.extend(l for l in b.split("\r\n") if l)
    hk = [stub("usb_write", grab_write)]
    def lines(*cmds):
        out.clear()
        for c in cmds:
            cmd(c) if c else call("ctl_feed")
        return list(out)
    gate0, amp0 = getf("gate"), getf("amp")
    call("ctl_feed")                                            # (the first pass: a baseline, no events)
    l0 = lines("events on", None)
    wf(sym["s_fs_r"], 2.0); call("fs_action", 1); l1 = lines(None)          # right footswitch: Gate on / off
    check("app: control: 'events on'; a footswitch toggling Gate shows as one event",
          l0 == ["ok events on"] and l1 == [f"ev gate={1 - gate0:.3f}"], f"{l0} {l1}")
    l2 = lines("block amp off", None, "block 4 toggle", None, "block od/fx on", "block 9 on", "block amp maybe")
    amp1 = getf("amp")
    check("app: control: USB 'block <name or 1..8> on|off|toggle' answers with the new state and isn't echoed back "
          "as an event; bad block or word -> '?'",
          l2[:3] == ["ok block Amp off", "ok block Cab " + ("off" if getf("cab") < 0.5 else "on"), "ok block OD/FX on"]
          and len(l2) == 5 and l2[3].startswith("? block") and l2[4].startswith("? block") and amp1 == 0.0, f"{l2}")
    l3 = lines("gate_thresh -50", None)
    setf("gate_thresh", -40); l4 = lines(None)                 # (as the UI does: in place)
    check("app: control: a key set over USB isn't echoed; the same key changed on the pedal is (-40.000)",
          l3 == ["ok gate_thresh"] and l4 == ["ev gate_thresh=-40.000"], f"{l3} {l4}")
    mt0 = getf("mod_type")
    setf("mod_type", 11307957.0); l4b = lines(None); setf("mod_type", mt0); lines(None)
    check("app (v77): an installed module's number in an event is whole (no thousandths overflow)",
          l4b == ["ev mod_type=11307957.000"], f"{l4b}")
    cmd("preset 1"); lines(None)                              # (USB loads a preset that is already loaded)
    pc0 = rb("preset_cur")
    wr(sym["preset_cur"], 41); setf("gate_thresh", -60); setf("amp", 1.0); l5 = lines(None)
    wr(sym["preset_cur"], pc0); l5b = lines(None)
    check("app: control: a preset change is one event (preset=42), not one per key it changed",
          l5 == ["ev preset=42.000"] and len(l5b) == 1 and l5b[0].startswith("ev preset="), f"{l5} {l5b}")
    l6 = lines("tuner on", None, "tuner off", None)
    fsi(0, 0, 0, 30000); wr(sym["rem_fs"], 2); fsi(0, 0, 0, 30010); l7 = lines(None)
    wr(sym["rem_fs"], 1); fsi(0, 0, 0, 30020); l8 = lines(None)
    check("app: control: the tuner from USB isn't echoed; from the footswitches it is (tuner=1, then 0)",
          l6 == ["ok tuner", "ok tuner"] and l7 == ["ev tuner=1.000"] and l8 == ["ev tuner=0.000"], f"{l6} {l7} {l8}")
    setf("delay_note", 0); lines(None)
    for t_ in (40000, 40500, 41000):
        wr(sym["main_ms"], t_); l9 = lines("tap")
    l10 = lines(None)
    check("app: control: USB 'tap' x3 at 120 BPM sets the delay (500 ms), not echoed",
          l9 == ["ok tap"] and getf("delay_ms") == 500 and l10 == [], f"{l9} {getf('delay_ms')} {l10}")
    l11 = lines("events off", None); call("fs_action", 1); l12 = lines(None); call("fs_action", 1); lines(None)
    check("app: control: 'events off': no more events", l11 == ["ok events off"] and l12 == [], f"{l11} {l12}")
    for h in hk:
        mu.hook_del(h)
    setf("gate", gate0); setf("amp", amp0); setf("delay_ms", 350); setf("delay_note", 1); setf("gate_thresh", -60)
    wf(sym["s_fs_r"], 1.0); call("ctl_feed")

    # 8g. MIDI (v41): midi_in gets the USB-MIDI packets (main loop); usb_midi_write is stubbed (captured), usb_write too
    mo, out = [], []
    def grab_midi(uc):
        mo.append(bytes(uc.mem_read(uc.reg_read(UC_ARM_REG_R0), 4)))
    hk = [stub("usb_midi_write", grab_midi), stub("usb_write", grab_write)]
    PK = BUF2 + 0x200
    def midi(*pkts, us=0):
        for p_ in pkts:
            st_ = p_[0]
            mu.mem_write(PK, bytes([st_ >> 4, st_, p_[1] if len(p_) > 1 else 0, p_[2] if len(p_) > 2 else 0]))
            call("midi_in", PK, us)
    def feed():
        mo.clear(); out.clear(); call("ctl_feed"); return list(mo), list(out)
    gate0, amp0 = getf("gate"), getf("amp")
    cmd("events on"); feed()
    setf("gate", 1.0); feed()
    wf(sym["s_midi_ch"], 2.0)
    midi((0xB0, 80, 0)); g_ch1 = getf("gate"); midi((0xB1, 80, 0)); g_ch2 = getf("gate")
    m1, e1 = feed()
    midi((0xB1, 80, 127), (0xB1, 82, 0)); m2, e2 = feed()
    check("app: MIDI: CC 80..87 switch the blocks (>= 64 on), only on the chosen channel (2 here); a MIDI change "
          "isn't sent back out as MIDI; USB events mark it ' midi'",
          g_ch1 == 1.0 and g_ch2 == 0.0 and m1 == [] and e1 == ["ev gate=0.000 midi"] and getf("gate") == 1.0
          and getf("amp") == 0.0 and m2 == [] and e2 == ["ev gate=1.000 midi", "ev amp=0.000 midi"], f"{g_ch1} {g_ch2} {m1} {e1} {m2} {e2}")
    wf(sym["s_midi_ch"], 0.0)
    cmd("preset_save 7 Midi Seven"); wr(sym["preset_cur"], -1); feed()       # (saving made it current)
    midi((0xC0, 6)); pc7 = rb("preset_cur"); m3, e3 = feed()
    midi((0xC0, 98)); pc99 = rb("preset_cur"); feed()
    check("app: MIDI: program change 6 loads preset 7 (one ' midi' event, nothing sent back); an empty preset: nothing",
          pc7 == 6 and m3 == [] and e3 == ["ev preset=7.000 midi"] and pc99 == 6, f"{pc7} {m3} {e3} {pc99}")
    midi((0xB0, 68, 127)); t1 = rb("tun_on"); m4, e4 = feed(); midi((0xB0, 68, 0)); t0 = rb("tun_on"); feed()
    check("app: MIDI: CC 68 tuner on (>= 64) / off", t1 == 1 and t0 == 0 and m4 == [] and e4 == ["ev tuner=1.000 midi"],
          f"{t1} {t0} {m4} {e4}")
    setf("delay_note", 0); feed()
    for t_ in (50000, 50500, 51000):
        wr(sym["main_ms"], t_); midi((0xB0, 64, 127)); midi((0xB0, 64, 0))   # (a switch's release: not a tap)
    tp = getf("delay_ms"); m5, e5 = feed()
    check("app: MIDI: CC 64 taps (>= 64; 0 is a release): 3 at 120 BPM -> 500 ms", tp == 500 and e5 == ["ev delay_ms=500.000 midi"],
          f"{tp} {e5}")
    # clock: 125 BPM (20 ms ticks): the tempo follows after a beat; with clock sync off, ticks do nothing
    us = 1_000_000
    for i in range(24 * 5 + 1):
        midi((0xF8,), us=us); us += 20000 + (3000 if i % 3 == 0 else -1500 if i % 3 == 1 else -1500)   # (jitter, mean 20 ms)
    off = getf("delay_ms")
    wf(sym["s_midi_clock"], 1.0)
    for i in range(24 + 1):
        midi((0xF8,), us=us); us += 20000 + (3000 if i % 3 == 0 else -1500)
    one = getf("delay_ms")
    for i in range(24 * 4):
        midi((0xF8,), us=us); us += 20000 + (3000 if i % 3 == 0 else -1500 if i % 3 == 1 else -1500)
    four = getf("delay_ms"); bpm = 60000 // rd(sym["tap_beat"]); m6, e6 = feed()
    midi((0xFC,)); us += 2_000_000
    for i in range(24 * 2):
        midi((0xF8,), us=us); us += 25000                      # 100 BPM after a stop
    stop_ = getf("delay_ms")
    wf(sym["s_midi_clock"], 0.0)
    check("app: MIDI clock: ignored when off; on: the tempo follows within a beat (125 BPM = 480 ms, ticks jittered "
          "+-3 ms) and holds; after a stop it starts over (100 BPM = 600 ms)",
          off == 500 and abs(one - 480) <= 10 and four == 480 and bpm == 125 and m6 == [] and stop_ == 600,
          f"{off} {one} {four} {bpm} {m6} {e6} {stop_}")
    # out: the pedal's (and USB's) changes go out as MIDI, on the chosen channel (all: channel 1)
    wf(sym["s_midi_ch"], 5.0)
    wf(sym["s_fs_r"], 2.0); call("fs_action", 1); g = getf("gate"); m7, _ = feed(); call("fs_action", 1); feed()
    cmd("tuner on"); m8, _ = feed(); cmd("tuner off"); feed()
    wr(sym["preset_cur"], -1); feed(); cmd("preset 7"); m9, _ = feed()
    wf(sym["s_midi_out"], 0.0); call("midi_masks"); call("fs_action", 1); m10, _ = feed(); call("fs_action", 1); feed()
    wf(sym["s_midi_out"], 1.0); call("midi_masks")         # (build 104: midi_out off clears Outgoing's switches)
    check("app: MIDI out: a footswitch on Gate -> CC 80, the tuner -> CC 68, a preset -> program change, on channel 5 "
          "(0xB4 / 0xC4); 'Send' off: nothing",
          m7 == [bytes([0x0B, 0xB4, 80, 0 if g < 0.5 else 127])] and m8 == [bytes([0x0B, 0xB4, 68, 127])]
          and m9 == [bytes([0x0C, 0xC4, 6, 0])] and m10 == [], f"{m7} {m8} {m9} {m10}")
    # build 104: Settings > MIDI: Send On (its own channel), Outgoing's switches (Tuner off: no CC 68; Tap Tempo on: CC
    # 64), PC Offset (PC 1 = preset 1, in and out), the ports (USB MIDI off: nothing in or out), MIDI Thru (Bluetooth in:
    # out of USB)
    so = sym["s_mo"]; spt = sym["s_mport"]
    wf(sym["s_midi_tx"], 9.0); cmd("tuner on"); n1, _ = feed(); cmd("tuner off"); feed()
    wf(so + 4 * 3, 0.0); call("midi_masks"); cmd("tuner on"); n2, _ = feed(); cmd("tuner off"); feed()
    wf(so + 4 * 3, 1.0); wf(so + 4 * 4, 1.0); call("midi_masks")
    wf(sym["s_fs_r"], 10.0); mo.clear(); call("fs_action", 1); n3 = list(mo); wf(so + 4 * 4, 0.0)   # (Stomp: Tap tempo)
    wf(sym["s_pc_off"], 1.0); wr(sym["preset_cur"], -1); feed(); midi((0xC4, 7)); n4p = rb("preset_cur"); feed()
    wr(sym["preset_cur"], -1); feed(); cmd("preset 7"); n5, _ = feed(); wf(sym["s_pc_off"], 0.0)
    wf(spt, 0.0); call("midi_masks"); cmd("tuner on"); n6, _ = feed(); midi((0xB4, 68, 0)); n6t = rb("tun_on")
    cmd("tuner off"); feed(); wf(spt, 1.0)
    wf(spt + 8, 1.0); call("midi_masks"); wr(sym["midi_src"], 1); mo.clear(); midi((0xB4, 100, 5)); n7 = list(mo)
    wr(sym["midi_src"], 0); mo.clear(); midi((0xB4, 100, 6)); n8 = list(mo); wf(spt + 8, 0.0); call("midi_masks")
    wf(sym["s_midi_tx"], 0.0); mk = rf(sym["s_mo_mask"]), rf(sym["s_mport_mask"])
    check("app (build 104): MIDI: Send On channel 9 (0xB8); Outgoing: Tuner off sends nothing, Tap Tempo on sends CC 64; "
          "PC Offset 1: PC 7 in loads preset 7, preset 7 out is PC 7; USB MIDI off: nothing out, nothing in; MIDI Thru: "
          "Bluetooth's message out of USB (not USB's back); the switches stored as masks (79, 3)",
          n1 == [bytes([0x0B, 0xB8, 68, 127])] and n2 == [] and n3 == [bytes([0x0B, 0xB8, 64, 127])] and n4p == 6
          and n5 == [bytes([0x0C, 0xC8, 7, 0])] and n6 == [] and n6t == 1 and n7 == [bytes([0x0B, 0xB4, 100, 5])]
          and n8 == [] and mk == (79.0, 3.0), f"{n1} {n2} {n3} {n4p} {n5} {n6} {n6t} {n7} {n8} {mk}")
    # 8g2. v55: assignable CCs (ccmap.h): a global map and the preset's; ranges; log / list / switch targets; an
    # assigned CC replaces its fixed job; MIDI out of mapped values; learn; stored with the settings / the preset
    wf(sym["s_midi_ch"], 0.0); cmd("events off"); feed()
    def ccl(c_):
        out.clear(); cmd(c_); return "".join(out).strip()
    sv_cc = {k_: getf(k_) for k_ in ("delay_mix", "drive", "eq_bass_hz", "delay_type", "gate")}
    rs = [ccl(c_) for c_ in ("cc set g 20 delay_mix", "cc set g 21 drive 20 60", "cc set g 22 eq_bass_hz",
                             "cc set g 23 delay_type", "cc set g 80 delay_mix")]
    bad = ccl("cc set g 24 nonsense"); lst = ccl("cc")
    check("app (v55): USB 'cc set' adds global entries (a range: 20..60 %), an unknown target is refused; 'cc' lists them",
          rs == ["ok cc set"] * 5 and bad.startswith("err cc: no such target")
          and lst == "cc n=5/0 g,20,delay_mix,0,100 g,21,drive,20,60 g,22,eq_bass_hz,0,100 g,23,delay_type,0,100 "
                     "g,80,delay_mix,0,100", f"{rs} {bad!r} {lst!r}")
    # build 120: "cc list ch" adds each entry's channel (0: the receive channel); "cc set ... lo hi ch" sets it; a set
    # without one keeps it; plain "cc list" stays as it was (older Managers read five fields)
    r1 = ccl("cc set g 21 drive 20 60 5"); l1 = ccl("cc list ch"); r2 = ccl("cc set g 21 drive 10 70"); l2 = ccl("cc list ch")
    l3 = ccl("cc list"); r3 = ccl("cc set g 21 drive 20 60 17"); ccl("cc set g 21 drive 20 60 0")
    check("app (build 120): USB 'cc list ch' lists channels, 'cc set ... <ch>' sets one, a set without keeps it, 17 refused",
          r1 == "ok cc set" and " g,21,drive,20,60,5 " in l1 + " " and r2 == "ok cc set" and " g,21,drive,10,70,5" in l2
          and " g,21,drive,10,70 " in l3 + " " and ",5" not in l3 and r3.startswith("?"), f"{r1!r} {l1!r} {r2!r} {l2!r} {l3!r} {r3!r}")
    # build 124: a pedal's ids above 129 (older Managers refuse the whole list) only with "cc list ch pd"
    ccl("cc set g 133 drive"); ccl("cc set g 129 drive")
    l4, l5, l6 = ccl("cc list ch"), ccl("cc list ch pd"), ccl("cc list")
    ccl("cc del g 133 drive"); ccl("cc del g 129 drive")
    check("app (build 124): 'cc list ch pd' lists the pedals' ids above 129; 'cc list (ch)' leaves them out, its count too",
          ",133," not in l4 and ",129,drive" in l4 and ",133,drive,0,100,0" in l5 and ",133," not in l6
          and l5.split()[1] != l4.split()[1], f"{l4!r} {l5!r} {l6!r}")
    vals = []
    for cc_, v_, k_ in ((20, 127, "delay_mix"), (20, 0, "delay_mix"), (20, 64, "delay_mix"), (21, 127, "drive"),
                        (21, 0, "drive"), (22, 0, "eq_bass_hz"), (22, 127, "eq_bass_hz"), (22, 64, "eq_bass_hz"),
                        (23, 127, "delay_type"), (23, 40, "delay_type")):
        midi((0xB0, cc_, v_)); vals.append(getf(k_))
    g_b = getf("gate"); midi((0xB0, 80, 127)); g_a, dm80 = getf("gate"), getf("delay_mix")
    exp_m = 40 * (500 / 40) ** (64 / 127)
    check("app (v55): CC 20 0..127 -> delay mix 0..1 (64: 0.504); CC 21 -> drive 0.2..0.6 (its range); CC 22 -> bass "
          "frequency 40..500 Hz on a log scale (64: ~143 Hz); CC 23 -> delay type rounded (4, 1); CC 80 (Gate's fixed "
          "CC) assigned: delay mix, not the gate",
          vals[0] == 1.0 and vals[1] == 0.0 and abs(vals[2] - 64 / 127) < 1e-4 and abs(vals[3] - 0.6) < 1e-4
          and abs(vals[4] - 0.2) < 1e-4 and abs(vals[5] - 40) < 0.05 and abs(vals[6] - 500) < 0.5
          and abs(vals[7] - exp_m) < 0.5 and vals[8] == 4.0 and vals[9] == 1.0 and g_a == g_b and dm80 == 1.0,
          f"{vals} {exp_m:.2f} {g_b} {g_a} {dm80}")
    feed(); setf("delay_mix", 0.5); m_out, _ = feed()
    check("app (v55): MIDI out: delay mix changed on the pedal (0.5) -> CC 20 and CC 80 (both map it), value 64",
          sorted(m_out) == sorted([bytes([0x0B, 0xB0, 20, 64]), bytes([0x0B, 0xB0, 80, 64])]), f"{m_out}")
    r_ = [ccl("preset_save 9 CC test"), ccl("cc set p 20 drive"), ccl("cc set p 21 none")]
    ed_ = call("p_edited")
    dm_b, dr_b = getf("delay_mix"), getf("drive"); midi((0xB0, 20, 127)); midi((0xB0, 21, 0))
    pre_ = (getf("delay_mix"), getf("drive"))
    r_.append(ccl("preset_save 9")); ed2_ = call("p_edited")
    img9 = bytes(flash[0x00F60000 + 8 * 0x1000:0x00F60000 + 9 * 0x1000])
    wr(sym["nccp"], 0); wr(sym["preset_cur"], -1); feed(); r_.append(ccl("preset 9")); lst9 = ccl("cc")
    check("app (v55): the preset's map: CC 20 -> drive there (delay mix untouched), CC 21 'none' silences the global "
          "entry; it counts as an edit; saved in the preset ('@drive', '@-') and loaded again with it",
          r_[1:3] == ["ok cc set"] * 2 and ed_ == 1 and pre_ == (dm_b, 1.0) and dr_b != 1.0 and ed2_ == 0
          and b"@drive" in img9 and b"@-" in img9 and lst9.startswith("cc n=5/2") and "p,20,drive,0,100 p,21,none,0,100" in lst9,
          f"{r_} {ed_} {pre_} {dm_b} {dr_b} {ed2_} {lst9!r}")
    # learn: the Delay page's row 2, then a CC; on Home (nothing selected) a CC is not learned
    call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); call("ui_block_button", 6, 0); call("ui_input", 2, 0, 0)
    LB = BUF2 + 0x300
    got = call("ui_selected", LB, LB + 8); vp = rd(LB)
    tgt = [k_ for k_, a_ in keyaddr.items() if a_ == vp]
    wf(sym["s_cc_into"], 0.0); ccl("cc learn on"); midi((0xB0, 30, 99)); ln = rb("cc_learn_on"); lst_l = ccl("cc")
    call("ui_input", 0, 0, 1); ccl("cc learn on"); midi((0xB0, 31, 99)); still = rb("cc_learn_on"); ccl("cc learn off")
    lst_h = ccl("cc")
    check("app (v55): MIDI learn: the Delay page's selected row + CC 30 -> a global entry for that parameter, learning "
          "ends; on Home nothing is selected: no entry, still learning",
          got == 1 and len(tgt) == 1 and ln == 0 and f"g,30,{tgt[0]},0,100" in lst_l and still == 1 and ",31," not in lst_h,
          f"{got} {tgt} {ln} {lst_l!r} {still}")
    ccl("cc set g 25 volume"); midi((0xB0, 25, 0)); v0_ = rf(sym["cc_vol"]); midi((0xB0, 25, 127)); v1_ = rf(sym["cc_vol"])
    ccl("cc set g 26 dr_bpm")
    midi((0xB0, 26, 127)); bpm_ = struct.unpack("<f", bytes(mu.mem_read(sym["s_dr_bpm"], 4)))[0]
    mu.mem_write(sym["s_dr_bpm"], struct.pack("<f", 100.0))
    sres = call("settings_save"); simg = bytes(flash[0x00F59000:0x00F5A000])
    n_g = rd(sym["nccg"]); wr(sym["nccg"], 0); call("settings_load"); n_g2 = rd(sym["nccg"])
    check("app (v55): targets outside the presets: 'volume' (0 .. 1, x the master knob), the drums' tempo (127: 240); "
          "the global map saved with the settings ('@delay_mix') and read back",
          v0_ == 0.0 and v1_ == 1.0 and bpm_ == 240.0 and sres == 0 and b"@delay_mix" in simg and b"@volume" in simg
          and n_g == n_g2 == 8, f"{v0_} {v1_} {bpm_} {sres} {n_g} {n_g2}")
    # build 104: MIDI > Incoming: the fixed jobs (rows 1..11; CC 70 since build 150), then a row per mapping (from 13); a press opens the CC
    # editor (Remove: row 9; Map: row 8)
    # build 104: a mapping's own channel: CC 40 on channel 3 only (the receive channel: all); stored as "@C<target>"
    ccl("cc set g 40 delay_mix"); e40 = sym["ccg"] + 6 * (rd(sym["nccg"]) - 1); mu.mem_write(e40 + 3, b"\x03")
    setf("delay_mix", 0.25); midi((0xB0, 40, 127)); c1 = getf("delay_mix"); midi((0xB2, 40, 127)); c3 = getf("delay_mix")
    call("settings_save"); simg2 = bytes(flash[0x00F59000:0x00F5A000]); wr(sym["nccg"], 0); call("settings_load")
    ch40 = [mu.mem_read(sym["ccg"] + 6 * i_ + 3, 1)[0] for i_ in range(rd(sym["nccg"])) if mu.mem_read(sym["ccg"] + 6 * i_, 1)[0] == 40]
    ccl("cc del g 40"); setf("delay_mix", 0.25)
    check("app (build 104): a mapping on its own channel (3) takes only that channel's CC; saved as '@Cdelay_mix' and "
          "read back with it", c1 == 0.25 and c3 == 1.0 and b"@Cdelay_mix" in simg2 and ch40 == [3], f"{c1} {c3} {ch40}")
    call("cc_rows_build")
    call("ui_sys_button"); call("ui_input", 6, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 2, 0, 0)
    call("ui_input", 0, 1, 0); s_in = ustr(); call("ui_input", 9, 0, 0); s_row = ustr()
    call("ui_input", 0, 1, 0); s_ed = ustr(); call("ui_input", 6, 0, 0); call("ui_input", 0, 1, 0); s_rm = ustr()
    n_rm = rd(sym["nccg"]); lst_r = ccl("cc")
    call("ui_input", 0, 1, 0); call("ui_input", 5, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 1, 0, 0)
    call("ui_input", 0, 1, 0); call("cced_poll"); lst_mv = ccl("cc")
    call("ui_input", 0, 0, 1); call("cced_poll"); s_back = ustr()
    for _ in range(4): call("ui_input", 0, 0, 1)
    check("app (v55, build 104): MIDI > Incoming: a mapping's row opens the CC editor; Remove drops its entry (CC 20 "
          "delay mix) and goes back; the next row's Map set to This preset moves its entry (CC 21 drive, 20..60 %) "
          "into the preset's map",
          s_in == "settings:18.1" and s_row == "settings:18.13" and s_ed == "settings:19.1" and s_rm == "settings:18.13"
          and n_rm == 7 and "g,20,delay_mix" not in lst_r and lst_mv.startswith("cc n=6/3") and "g,21," not in lst_mv
          and "p,21,drive,20,60" in lst_mv and s_back == "settings:18.13",
          f"{s_in} {s_row} {s_ed} {s_rm} {n_rm} {lst_r!r} {lst_mv!r} {s_back}")
    ccl("cc clear g"); ccl("cc clear p"); call("ui_input", 0, 0, 1); cmd("preset_delete 9"); wr(sym["preset_cur"], -1)
    mu.mem_write(sym["cc_vol"], struct.pack("<f", 1.0))
    for k_, v_ in sv_cc.items():
        setf(k_, v_)
    feed()
    wf(sym["s_midi_ch"], 0.0); wf(sym["s_fs_r"], 1.0)
    cmd("preset_delete 7"); cmd("events off")
    for h in hk:
        mu.hook_del(h)
    setf("gate", gate0); setf("amp", amp0); setf("delay_ms", 350); setf("delay_note", 1); call("ctl_feed")

    # 8g3. v56: Settings > Buttons (buttons.h): each action's buttons (settings btn_*, bit masks: HOME 1, SYS 2, SAVE 4,
    # G-EQ 8, module button i 16 << i), sets of 2 and 3, the tuner, listening (swaps, Back / Settings kept), Settings order
    b6BM, b6BS = sym["bmap"], sym["bst"]
    b6bm = lambda a_: struct.unpack("<f", bytes(mu.mem_read(b6BM + 4 * a_, 4)))[0]
    b6bset = lambda a_, v_: mu.mem_write(b6BM + 4 * a_, struct.pack("<f", float(v_)))
    b6lis = lambda: struct.unpack("<i", bytes(mu.mem_read(b6BS, 4)))[0]
    b6u32 = lambda ad: struct.unpack("<I", bytes(mu.mem_read(ad, 4)))[0]
    b6HB, b6SB, b6SVB, b6GB = 1, 2, 4, 8
    b6MB = lambda i_: 16 << i_
    b6tb = 150000
    def b6press(m_, t_):                                       # buttons m_ pressed together and let go 10 ms later
        call("btn_input", m_, m_, t_); call("btn_input", 0, 0, t_ + 10)
    b6dflt = [b6bm(a_) for a_ in range(31)]              # (build 92: + Mixer, before the module buttons')
    wf(sym["s_module"], 0.0); call("prefs_apply")
    call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1)
    b6press(b6SB, b6tb); b6s1 = ustr(); b6press(b6HB, b6tb + 100); b6s2 = ustr()
    check("app (v56): the buttons as they came (Back HOME, Settings SYS, Save, G-EQ, Looper EQ + Mod, Drums Delay + "
          "Reverb, the module buttons their blocks, the rest none (build 92: Mixer too)); SYS opens Settings, HOME closes it",
          b6dflt[:7] == [1, 2, 4, 8, 0, 16 * 48, 16 * 192] and b6dflt[7:15] == [0] * 8
          and b6dflt[15:23] == [16 << i_ for i_ in range(8)] and b6dflt[23:] == [0] * 8
          and b6s1 == "settings:0" and b6s2.startswith("home"), f"{b6dflt} {b6s1} {b6s2}")
    b6bset(7, b6MB(0) | b6MB(2)); b6bset(8, b6MB(0) | b6MB(2) | b6MB(3))     # Tuner: Gate + Amp; Tap tempo: Gate + Amp + Cab
    b6g0 = getf("gate")
    call("btn_input", b6MB(0), b6MB(0), b6tb + 1000); call("btn_input", b6MB(2), b6MB(0) | b6MB(2), b6tb + 1030); b6w_ = rb("tun_on")
    call("btn_input", 0, b6MB(0) | b6MB(2), b6tb + 1120); b6t1 = rb("tun_on"); call("btn_input", 0, 0, b6tb + 1130)
    b6press(b6SB, b6tb + 1200); b6t2 = rb("tun_on"); b6press(b6HB, b6tb + 1300); b6t3 = rb("tun_on")
    wr(sym["main_ms"], 777000)
    call("btn_input", b6MB(0), b6MB(0), b6tb + 2000); call("btn_input", b6MB(2), b6MB(0) | b6MB(2), b6tb + 2020)
    call("btn_input", b6MB(3), b6MB(0) | b6MB(2) | b6MB(3), b6tb + 2040); b6tap_ = rd(sym["tap_last"]); call("btn_input", 0, 0, b6tb + 2050)
    b6g1, b6t4 = getf("gate"), rb("tun_on")
    call("btn_input", b6MB(0), b6MB(0), b6tb + 3000); b6gw = ustr(); call("btn_input", 0, 0, b6tb + 3010); b6gp = ustr()
    call("ui_input", 0, 0, 1)
    check("app (v56): Gate + Amp = Tuner (waits: Gate + Amp + Cab is Tap tempo; after 80 ms: the tuner); in the tuner SYS "
          "does nothing, HOME (Back) leaves; Gate + Amp + Cab: a tap; Gate alone, let go: its page",
          b6w_ == 0 and b6t1 == 1 and b6t2 == 1 and b6t3 == 0 and b6tap_ == 777000 and b6t4 == 0 and b6g1 == b6g0
          and b6gw.startswith("home") and b6gp.startswith("Gate"), f"{b6w_} {b6t1} {b6t2} {b6t3} {b6tap_} {b6t4} {b6g1} {b6g0} {b6gw} {b6gp}")
    call("bind_row", 5, 1); b6l1 = b6lis()                       # Looper: listen, then SAVE and HOME together
    call("btn_input", b6SVB, b6SVB, b6tb + 4000); call("btn_input", b6HB, b6SVB | b6HB, b6tb + 4010); b6l2 = b6lis()
    call("btn_input", 0, 0, b6tb + 4020); b6lp, b6l3 = b6bm(5), b6lis()
    call("bind_row", 0, 1); b6press(b6SB, b6tb + 4100); b6bk, b6st = b6bm(0), b6bm(1)   # Back: SYS (Settings's): a swap
    call("bind_row", 1, 1); call("bind_done", 0); b6st2 = b6bm(1)                # Settings: none: refused
    call("bind_row", 5, 1); call("bind_done", 0); b6lp0 = b6bm(5)                # Looper: none
    call("bind_row", 5, 1); b6press(b6SB, b6tb + 4200); b6lp1, b6bk1 = b6bm(5), b6bm(0)    # Looper (none) takes Back's: refused
    call("bind_row", 5, 1); call("bind_done", 0xFFFF); b6lc = b6lis()            # turning the knob: cancelled
    wf(sym["s_loop_via"], 1.0); call("bind_row", 5, 1); b6press(b6MB(4) | b6MB(5), b6tb + 4300); b6via = rb_f("s_loop_via")
    check("app (v56): Settings > Buttons: a row listens; SAVE + HOME pressed together, let go: Looper's; Back given SYS: "
          "Settings gets HOME (a swap); Settings can't be left without; Looper can; a row without buttons can't take "
          "Back's; cancel; Looper given EQ + Mod with 'Footswitch cycle' (pair off): Both",
          b6l1 == 5 and b6l2 == 5 and b6lp == 5 and b6l3 == -1 and b6bk == 2 and b6st == 1 and b6st2 == 1 and b6lp0 == 0
          and b6lp1 == 0 and b6bk1 == 2 and b6lc == -1 and b6bm(5) == 48 * 16 and b6via == 2.0,
          f"{b6l1} {b6l2} {b6lp} {b6l3} {b6bk} {b6st} {b6st2} {b6lp0} {b6lp1} {b6bk1} {b6lc} {b6bm(5)} {b6via}")
    b6bset(0, 0); b6bset(1, 1); b6bset(5, 2); call("btn_input", 0, 0, b6tb + 4400); b6fix = [b6bm(0), b6bm(1), b6bm(5)]
    check("app (v56): Back and Settings never without buttons: Back set to none (USB), Looper holding SYS: Back HOME, "
          "Settings SYS again, Looper none", b6fix == [1, 2, 0], str(b6fix))
    hk = [stub("usb_write", grab_write)]
    out.clear(); cmd("btn"); b6bl = "".join(out).strip()
    out.clear(); cmd("btn learn tuner"); b6bt_ = "".join(out).strip(); b6lt = b6lis()
    out.clear(); cmd("btn learn off"); b6bo = "".join(out).strip(); b6lo_ = b6lis()
    out.clear(); cmd("btn reset"); b6br = "".join(out).strip()
    b6reset_ok = [b6bm(a_) for a_ in range(31)] == b6dflt
    check("app (v56): USB 'btn' lists the actions' buttons; 'btn learn tuner' listens, 'off' stops; 'btn reset': as "
          "they came", b6bl.startswith("btn learn=- back=1 settings=2 save=4 geq=8 home=0 looper=0 drums=3072 tuner=80 tap=208")
          and b6bt_ == "ok btn learn tuner" and b6lt == 7 and b6bo == "ok btn learn off" and b6lo_ == -1
          and b6br == "ok btn reset" and b6reset_ok, f"{b6bl[:80]!r} {b6bt_!r} {b6lt} {b6bo!r} {b6lo_} {b6br!r} {b6reset_ok}")
    for h in hk:
        mu.hook_del(h)
    b6gname = gname_
    b6cards = gcards()
    pf0 = bytes(mu.mem_read(sym["PF"], 26))
    wf(sym["s_set_order"], 1.0); call("prefs_apply"); pf1 = bytes(mu.mem_read(sym["PF"], 26))
    wf(sym["s_set_order"], 0.0); call("prefs_apply"); pf2 = bytes(mu.mem_read(sym["PF"], 26))
    check("app (build 104): Settings' cards (the Lite: Expression Pedal too since build 123: MIDI pedals); Advanced Settings > Settings Home: List sets "
          "the home as a list (ui_prefs.set_list), Cards back",
          b6cards == ["Footswitches", "Knob and Buttons", "Sound", "Mixer", "DSP and Overloads", "Appearance", "MIDI",
                      "USB and Bluetooth", "Power", "Expression Pedal", "Info and Reset", "Developer"]
          and sum(a_ != b_ for a_, b_ in zip(pf0, pf1)) == 1 and pf2 == pf0, f"{b6cards} {pf0.hex()} {pf1.hex()}")

    # 8g4. v57: the footswitch lights' colours (lights.h): duties (left blue, left yellow, right blue, right yellow; 0..8)
    # by mode, brightness, unlit dim, Looper by state, Yellow (as before); the mode tag's box colour
    b7L = sym["lst"]
    b7d = lambda: list(bytes(mu.mem_read(b7L, 4)))
    b7sv = {k_: rb_f(k_) for k_ in ("s_fs_mode", "s_fs_r", "s_fs_l", "s_fs_bright", "s_fs_dim", "s_fs_colmode", "s_fs_loopc")}
    def b7(mode_, **kw):
        wf(sym["s_fs_mode"], float(mode_))
        for k_, v_ in kw.items(): wf(sym[k_], float(v_))
        call("lights_update", 900000, 0, 0); return b7d()
    b7pre, b7scn = b7(0), b7(1)
    wf(sym["s_fs_l"], 2.0 + 6); wf(sym["s_fs_r"], 2.0 + 6); b7dl = getf("delay")
    setf("delay", 1.0); b7st_on = b7(2); setf("delay", 0.0); b7st_off = b7(2); b7st_dim = b7(2, s_fs_dim=1)
    setf("delay", 1.0); b7half = b7(2, s_fs_dim=0, s_fs_bright=1); wf(sym["s_fs_bright"], 0.0); setf("delay", b7dl)
    b7old = b7(1, s_fs_colmode=1); b7tag_old = call("fs_tag_rgb") & 0xFFFF; wf(sym["s_fs_colmode"], 0.0)
    b7tag = call("fs_tag_rgb") & 0xFFFF
    check("app (v57): footswitch lights by mode: Presets yellow (as before), Scenes blue, Stomp white (block off: off; "
          "Unlit: Dim -> 2/8; Brightness Half -> 4/8); Colours 'Yellow (as before)': yellow, no tag box; Scenes' tag box blue",
          b7pre == [0, 8, 0, 8] and b7scn == [8, 0, 8, 0] and b7st_on == [8, 8, 8, 8] and b7st_off == [0, 0, 0, 0]
          and b7st_dim == [2, 2, 2, 2] and b7half == [4, 4, 4, 4] and b7old == [0, 8, 0, 8] and b7tag_old == 0
          and b7tag == ((80 & 0xF8) << 8 | (140 & 0xFC) << 3 | 255 >> 3),
          f"{b7pre} {b7scn} {b7st_on} {b7st_off} {b7st_dim} {b7half} {b7old} {b7tag_old:#x} {b7tag:#x}")
    b7lps = rd(sym["LP"] + 20)                                # (struct looper: state at +20)
    def b7lp(st_, ms_):
        wr(sym["LP"] + 20, st_); wf(sym["s_fs_mode"], 3.0); call("lights_update", ms_, 0, 0); return b7d()
    wf(sym["s_fs_loopc"], 1.0)
    b7lpv = [b7lp(0, 900000), b7lp(1, 125), b7lp(1, 250), b7lp(2, 900000), b7lp(3, 900000), b7lp(4, 900000)]
    b7ltag = call("fs_tag_rgb") & 0xFFFF
    wr(sym["LP"] + 20, b7lps)
    check("app (v57c): Looper lights by state: left = rec / play / dub (empty dim blue, recording blue flashing, playing "
          "dim white, overdubbing white, stopped dim yellow), right = stop / play (playing / overdubbing yellow, stopped "
          "dim yellow, empty off); the tag stopped: yellow",
          b7lpv == [[2, 0, 0, 0], [8, 0, 0, 0], [2, 0, 0, 0], [2, 2, 0, 8], [8, 8, 0, 8], [0, 2, 0, 2]]
          and b7ltag == ((255 & 0xF8) << 8 | (200 & 0xFC) << 3 | 40 >> 3), f"{b7lpv} {b7ltag:#x}")
    for k_, v_ in b7sv.items(): wf(sym[k_], v_)
    call("lights_update", 900000, 0, 0)

    # 8h. Scenes (v42): four sounds per preset, switched in place; scene 1 = the preset, 2..4 stored as differences
    # ("2drive"); amp model / IR / chain order shared; scene 1's edits of values no scene changes go to all
    f32 = lambda *v_: tuple(struct.unpack("<f", struct.pack("<f", x_))[0] for x_ in v_)   # (values as the pedal holds them)
    long_ = [k_ for k_ in keyaddr if len(k_) > 14]
    check("app: scenes: every key name leaves room for the scene digit (<= 14 characters)", not long_, str(long_))
    hk = [stub("usb_write", grab_write), stub("usb_midi_write", grab_midi)]
    def reply(c_):
        out.clear(); cmd(c_); return list(out)
    cmd("events on"); feed()
    sv = {k_: getf(k_) for k_ in ("drive", "gate", "tone", "cab_ir")}
    setf("drive", 0.3); setf("gate", 0.0); setf("tone", 0.5); setf("cab_ir", 0.0)
    r0 = reply("preset_save 8 Scenes"); feed()
    r2 = reply("scene 2"); m1, e1 = feed(); copy = (getf("drive"), getf("gate"))
    setf("drive", 0.8); setf("gate", 1.0); setf("cab_ir", 1.0)
    reply("scene 1"); s1 = (getf("drive"), getf("gate"), getf("cab_ir")); ed = call("p_edited")
    reply("scene 2"); s2 = (getf("drive"), getf("gate"))
    check("app: scenes: 'scene 2' starts as a copy of scene 1; its edits stay with it, scene 1 comes back as it was; "
          "the IR is shared; edits in another scene count as unsaved; one event, CC 69 out, nothing per key",
          r0[0].startswith("ok saved 8") and r2 == ["ok scene 2"] and copy == f32(0.3, 0.0) and s1 == f32(0.3, 0.0, 1.0)
          and ed == 1 and s2 == f32(0.8, 1.0) and e1 == [] and m1 == [bytes([0x0B, 0xB0, 69, 1])],
          f"{r0} {r2} {copy} {s1} {ed} {s2} {e1} {m1}")
    reply("scene 1"); setf("tone", 0.9); reply("scene 2"); t2 = getf("tone")
    setf("tone", 0.2); reply("scene 1"); t1 = getf("tone")
    check("app: scenes: scene 1's edit of a value no scene changes reaches scene 2 (tone 0.9); then scene 2's own "
          "edit stays in scene 2 (0.2), scene 1 keeps 0.9", (t2, t1) == f32(0.9, 0.9), f"{t2} {t1}")
    r3 = reply("preset_save 8"); sv8 = rd(sym["scene_vals"]); ed2 = call("p_edited")
    img = bytes(flash[0x00F60000 + 7 * 0x1000:0x00F60000 + 8 * 0x1000])
    n8 = struct.unpack_from("<I", img, 8)[0]
    check("app: scenes: saved as the preset's values plus scene 2's three differences (2drive 2gate 2tone), nothing "
          "for scenes 3, 4; not edited after", r3[0].startswith("ok saved 8") and sv8 == 3 and n8 < 40
          and b"2drive" in img and b"2gate" in img and b"2tone" in img and b"3" not in bytes(img[40:40 + 20 * n8:20])
          and ed2 == 0, f"{r3} {sv8} {n8} {ed2}")
    wr(sym["preset_cur"], -1); feed()
    reply("preset 8"); st1 = rb("preset_settle"); reply("scene 2"); pend = rb("scene_cur")
    call("preset_settled"); after = (rb("scene_cur"), getf("drive"), getf("gate"), getf("tone"), getf("cab_ir"))
    m2, e2 = feed()
    check("app: scenes: a reload, then 'scene 2' at once (as MIDI sends PC then CC 69): it waits for the preset to "
          "settle, then scene 2 as saved; the shared IR as saved",
          st1 == 1 and pend == 0 and after == (1,) + f32(0.8, 1.0, 0.2, 1.0) and call("p_edited") == 0, f"{st1} {pend} {after} {e2}")
    midi((0xB0, 69, 2)); m3, e3 = feed(); s3 = (rb("scene_cur"), getf("drive"), getf("tone"))
    midi((0xB0, 69, 9)); s9 = rb("scene_cur")
    check("app: scenes: MIDI CC 69 = 2 -> scene 3 (a copy of scene 1), not sent back; 9 ignored",
          s3 == (2,) + f32(0.3, 0.9) and m3 == [] and e3 == ["ev scene=3.000 midi"] and s9 == 2, f"{s3} {m3} {e3} {s9}")
    NB_ = 8
    wf(sym["s_fs_r"], 3.0 + NB_); call("fs_action", 1); a1 = rb("scene_cur"); call("fs_action", 1); a2 = rb("scene_cur")
    wf(sym["s_fs_r"], 4.0 + NB_); call("fs_action", 1); a3 = rb("scene_cur"); feed()
    wf(sym["s_fs_r"], 5.0 + NB_ + 2); call("fs_action", 1); a4 = rb("scene_cur"); m4, e4 = feed()
    lab = [bytes(mu.mem_read(call("lab_fs", i_), 20)).split(b"\0")[0].decode() for i_ in (3 + NB_, 4 + NB_, 5 + NB_ + 3)]
    check("app: scenes: footswitch jobs Previous scene (3 -> 2), again (-> 1), Next scene (-> 2), Scene 3; labels",
          (a1, a2, a3, a4) == (1, 0, 1, 2) and e4 == ["ev scene=3.000"] and m4 == [bytes([0x0B, 0xB0, 69, 2])]
          and lab == ["Previous scene", "Next scene", "Scene 4"], f"{(a1, a2, a3, a4)} {e4} {m4} {lab}")
    wf(sym["s_fs_r"], 1.0)
    # too many differences: change 45 of scene 3's values -> not saved, flash untouched (v58: presets store only what
    # differs from the defaults, so 45 fit now: 200 do not)
    KB = sym["keys"]; ch = 0
    for i_ in range(len(keyaddr)):
        nm_ = list(keyaddr)[i_]
        if nm_ in ("amp_model", "cab_ir", "chain_free") or nm_.startswith("pos_") or ch >= 200: continue
        lo_, hi_ = struct.unpack_from("<ff", bytes(mu.mem_read(KB + 20 * i_ + 8, 8)))
        setf(nm_, hi_ if getf(nm_) != hi_ else lo_); ch += 1
    before = bytes(flash[0x00F60000 + 7 * 0x1000:0x00F60000 + 8 * 0x1000])
    r4 = reply("preset_save 8")
    check("app: scenes: more differences than the record holds (200): 'err', the preset untouched",
          r4 == ["err preset: the scenes change too many values"]
          and bytes(flash[0x00F60000 + 7 * 0x1000:0x00F60000 + 8 * 0x1000]) == before, f"{r4}")
    reply("preset 8"); call("preset_settled"); reply("preset_delete 8"); reply("events off")
    for h in hk:
        mu.hook_del(h)
    for k_, v_ in sv.items(): setf(k_, v_)
    call("scenes_reset"); call("ctl_feed")

    # 8i. v43: footswitch modes (Presets / Scenes / Stomp); both tapped -> the next mode, both held -> the tuner; jump
    # to Scenes after a preset; a press opens list rows as lists (a hold edits in place); the scene boxes on the knob
    NB_ = 8
    wf_ = lambda k_, v_: mu.mem_write(sym[k_], struct.pack("<f", v_))
    for k_, v_ in (("s_both_tap", 0.0), ("s_both_hold", 1.0), ("s_fs_mode", 0.0), ("s_fs_l", 10.0), ("s_fs_r", 8.0),
                   ("s_loop_via", 0.0)):                   # (v45's Looper mode: tested in 8j)
        wf_(k_, v_)
    call("scenes_reset")
    jobs = []
    for m_ in (0, 1, 2):
        wf_("s_fs_mode", float(m_)); jobs.append((call("fs_job", 0), call("fs_job", 1)))
    check("app: footswitch modes: Presets = previous / next preset, Scenes = previous / next scene, Stomp = the "
          "assigned jobs (Tap, Delay)", jobs == [(0, 1), (3 + NB_, 4 + NB_), (10, 8)], str(jobs))
    wf_("s_fs_mode", 0.0)
    g0, d0 = getf("gate"), getf("delay")
    def both(t0, hold_ms):                                  # both pressed 30 ms apart, held, then let go
        fsi(1, 0, 1, t0); fsi(0, 1, 3, t0 + 30)
        t = t0 + 30
        while t < t0 + 30 + hold_ms:
            t += 10; fsi(0, 0, 3, t)
        fsi(0, 0, 0, t + 10)
        return t
    both(60000, 200); m1 = rb_f("s_fs_mode"); tn1 = rb("tun_on")
    both(61000, 200); m2 = rb_f("s_fs_mode"); both(62000, 200); m3 = rb_f("s_fs_mode")
    wf_("s_cyc_scn", 0.0); both(63000, 200); m4 = rb_f("s_fs_mode"); wf_("s_cyc_scn", 1.0)
    check("app: both footswitches tapped: the next mode (Presets -> Scenes -> Stomp -> Presets, every preset has its "
          "scenes; with Cycle: Scenes off, Presets -> Stomp); no tuner, no block toggled",
          (m1, m2, m3, m4) == (1.0, 2.0, 0.0, 2.0) and tn1 == 0 and getf("gate") == g0 and getf("delay") == d0,
          f"{(m1, m2, m3, m4)} {tn1}")
    mh0 = rb_f("s_fs_mode"); fsi(1, 0, 1, 64000); fsi(0, 1, 3, 64030)
    t = 64030; at790 = None
    while t < 64030 + 800:
        t += 10; fsi(0, 0, 3, t)
        if t == 64030 + 790: at790 = rb("tun_on")
    held_on = rb("tun_on"); fsi(0, 0, 0, t + 10); rel_on = rb("tun_on"); mh = rb_f("s_fs_mode")
    fsi(1, 0, 1, t + 500); out_ = rb("tun_on"); fsi(0, 0, 0, t + 600)
    wf_("s_tun_hold", 0.0); fsi(1, 0, 1, 70000); fsi(0, 1, 3, 70030)
    for t_ in range(70040, 70540, 10): fsi(0, 0, 3, t_)
    h05 = rb("tun_on"); fsi(0, 0, 0, 70600); fsi(1, 0, 1, 71000); fsi(0, 0, 0, 71100); wf_("s_tun_hold", 1.0)
    check("app: both footswitches held: the tuner opens at 0.8 s while still held (not at 0.79), stays when they're let "
          "go, the mode unchanged; a press leaves; 'Hold both' 0.5 s opens it at 0.5 s",
          at790 == 0 and held_on == 1 and rel_on == 1 and mh == mh0 and out_ == 0 and h05 == 1, f"{at790} {held_on} {rel_on} {mh} {out_} {h05}")
    # swapped: Tap both = Tuner, Hold both = Next mode
    wf_("s_both_tap", 1.0); wf_("s_both_hold", 0.0); wf_("s_fs_mode", 0.0)
    both(73000, 200); sw_t = rb("tun_on"); sw_m = rb_f("s_fs_mode"); fsi(1, 0, 1, 73500); fsi(0, 0, 0, 73600)
    both(74000, 850); sw_t2 = rb("tun_on"); sw_m2 = rb_f("s_fs_mode")
    wf_("s_both_tap", 2.0); wf_("s_both_hold", 2.0); both(75000, 900); no_t = rb("tun_on"); no_m = rb_f("s_fs_mode")
    wf_("s_both_tap", 0.0); wf_("s_both_hold", 1.0); wf_("s_fs_mode", 0.0)
    check("app: Tap both / Hold both swapped (tap = tuner, hold = next mode): a tap opens the tuner, mode unchanged; a "
          "0.8 s hold changes the mode, no tuner; both Nothing: neither", sw_t == 1 and sw_m == 0.0 and sw_t2 == 0
          and sw_m2 == 1.0 and no_t == 0 and no_m == 1.0, f"{sw_t} {sw_m} {sw_t2} {sw_m2} {no_t} {no_m}")
    wf_("s_cyc_scn", 0.0); wf_("s_cyc_stomp", 0.0); out.clear()
    hk = [stub("usb_write", grab_write)]
    wr(sym["rem_fs"], 2); fsi(0, 0, 0, 72000); m5 = rb_f("s_fs_mode")
    wf_("s_cyc_stomp", 1.0); wr(sym["rem_fs"], 2); fsi(0, 0, 0, 72010); m6 = rb_f("s_fs_mode")
    wr(sym["rem_fs"], 3); fsi(0, 0, 0, 72020); tu = rb("tun_on"); wr(sym["rem_fs"], 1); fsi(0, 0, 0, 72030)
    check("app: USB 'ui fsboth' = a tap (only Presets in the cycle: stays; with Stomp: -> Stomp), 'ui fshold' = the tuner",
          m5 == 0.0 and m6 == 2.0 and tu == 1, f"{m5} {m6} {tu}")
    wf_("s_cyc_scn", 1.0)
    # jump: Presets mode, a preset with scenes -> Scenes mode
    cmd("preset_save 10 Plain")                                # (first: saving copies the scenes in use too)
    cmd("preset_save 9 Jump"); cmd("scene 2"); setf("gate", 1.0 - getf("gate")); cmd("preset_save 9"); call("ctl_feed")
    wf_("s_jump_scn", 1.0); wf_("s_fs_mode", 0.0)
    cmd("preset 10"); call("preset_settled"); call("ctl_feed"); j0 = rb_f("s_fs_mode")
    wf_("s_jump_scn", 0.0); wf_("s_fs_mode", 0.0)
    cmd("preset 9"); call("preset_settled"); call("ctl_feed"); j1 = rb_f("s_fs_mode")
    check("app: 'After a preset: Scenes': a preset picked in Presets mode switches the footswitches to Scenes (any "
          "preset: each has its scenes); off: they stay on Presets", j0 == 1.0 and j1 == 0.0, f"{j0} {j1}")
    # the Home tag and the scene boxes on the knob (prefs from the settings: list_hold kept as the older tests want)
    wf_("s_fs_mode", 1.0); wf_("s_list_hold", 1.0); call("prefs_apply"); call("ui_set_scene_go", sym["scene_dial"])   # (as main does)
    tag = bytes(mu.mem_read(sym["PF"] + 16, 2))
    for _ in range(4):
        if ustr().startswith("home"): break
        call("ui_input", 0, 0, 1)
    call("ui_input", -9, 0, 0); h0 = ustr(); call("ui_input", 1, 0, 0); h1 = ustr()
    call("ui_input", 0, 1, 0); h2 = ustr(); call("ui_input", 1, 0, 0); sc1 = rb("scene_cur"); call("ui_input", 9, 0, 0); sc3 = rb("scene_cur")
    call("ui_input", 0, 1, 0); h3 = ustr(); call("ui_input", 1, 0, 0); h4 = ustr(); call("ui_input", -9, 0, 0)
    check("app: Home: scenes shown (PF scene 1, tag SCENES); the knob: preset name -> the scene boxes; press, turn = "
          "scene 2, further = scene 4 (stops there); press = done; on to the chain",
          tag == bytes([1, 2]) and h0 == "home:preset" and h1 == "home:scenes" and h2 == "home:scenes:pick" and sc1 == 1
          and sc3 == 3 and h3 == "home:scenes" and h4.startswith("home:") and h4[5:].isdigit(), f"{tag} {h0} {h1} {h2} {sc1} {sc3} {h3} {h4}")
    # Scenes on Home: Always (default: the knob can reach them to make scenes) / when the preset has them
    cmd("preset 10"); call("preset_settled"); wf_("s_fs_mode", 0.0); call("prefs_apply"); sh0 = mu.mem_read(sym["PF"] + 16, 1)[0]
    wf_("s_show_scn", 1.0); call("prefs_apply"); sh1 = mu.mem_read(sym["PF"] + 16, 1)[0]
    cmd("preset 9"); call("preset_settled"); call("prefs_apply"); sh2 = mu.mem_read(sym["PF"] + 16, 1)[0]
    wf_("s_show_scn", 0.0); call("prefs_apply")
    check("app: 'Scenes on Home': Always shows them on a preset without scenes (scene 1); 'When the preset has them': "
          "hidden there, shown on one with scenes", (sh0, sh1, sh2) == (1, 0, 1), f"{(sh0, sh1, sh2)}")
    # #79: the Performance Home (Appearance > Home Screen: Performance, the default; Tile Labels: Icons): the knob hidden,
    # turning loads presets; a press shows it on the name, then the gear, the scenes, the chain strip; the strip opens
    # the chain view (the Home before); HOME goes back, the Performance Home the last stop; another preset hides the knob
    wf_("s_home", 0.0); wf_("s_tile_names", 0.0); call("prefs_apply")
    pfb = bytes(mu.mem_read(sym["PF"] + 44, 2))
    cmd("preset 9"); call("preset_settled"); call("preset_step", 1); e1 = rd(sym["preset_cur"])   # (the next one, as a footswitch)
    cmd("preset 9"); call("preset_settled")
    for _ in range(3):                                     # (HOME on the hidden Performance Home opens the chain view)
        call("ui_home_button")
        if ustr() == "perf": break
    call("ui_refresh"); q0 = ustr(); c0 = rd(sym["preset_cur"])
    call("ui_input", 1, 0, 0); c1w = rd(sym["preset_cur"]); q1 = ustr()       # (shown, not loaded yet)
    call("ui_refresh"); c1x = rd(sym["preset_cur"])
    for _ in range(6): call("ui_refresh")
    c1 = rd(sym["preset_cur"])                                                   # (rested: loaded)
    call("ui_input", -1, 0, 0); call("ui_input", 1, 0, 0); call("ui_input", -1, 0, 0)   # (a quick back and forth)
    c2w = rd(sym["preset_cur"])
    for _ in range(7): call("ui_refresh")
    c2 = rd(sym["preset_cur"])
    call("ui_input", 0, 1, 0); q2 = ustr(); call("ui_input", -1, 0, 0); q3 = ustr(); call("ui_input", -1, 0, 0); q4 = ustr()
    call("ui_input", 9, 0, 0); q5 = ustr()
    cmd("preset 10"); call("preset_settled"); call("ui_refresh"); q6 = ustr()
    call("ui_input", 0, 1, 0); call("ui_input", 9, 0, 0); call("ui_input", 0, 1, 0); q7 = ustr()
    call("ui_input", 0, 1, 0); q8 = ustr(); call("ui_home_button"); q9 = ustr()
    call("ui_home_button"); q10 = ustr(); call("ui_input", 0, 0, 1); q11 = ustr(); c11 = rd(sym["preset_cur"])
    call("ui_input", 0, 0, 1); q11b = ustr()               # (Back = the HOME button by default: a toggle)
    call("ui_input", 0, 1, 0); call("ui_input", 0, 0, 1); q11c = ustr()   # (the knob shown: Back hides it, no more)
    call("ui_select", 2); q12 = ustr(); call("ui_input", 0, 0, 1); q13 = ustr()
    call("ui_home_button"); q14 = ustr(); call("ui_home_button"); q15 = ustr()
    call("ui_input", 0, 1, 0); call("ui_home_button"); q16 = ustr()
    midi((0xB0, 70, 127)); q17 = ustr(); midi((0xB0, 70, 0)); q18 = ustr(); midi((0xB0, 70, 127)); q19 = ustr()
    check("app (#79): the Performance Home: the default (PF perf 1, names 0); hidden, a turn shows the next preset and "
          "loads it once the knob rests (not after one refresh; by 7, 350 ms), and back (a quick back and forth loads nothing in between); a press: the name; left: the scenes, the gear (with a Preset page); right: the chain strip (stops there); another preset hides the "
          "knob; the strip opens the chain view; a block page's HOME goes back to it, HOME again to the Performance "
          "Home; there, the knob hidden, Back (the HOME button) opens the chain view and Back comes back (the knob shown: it only hides it); a block selected (ui_select): the chain view, Back: the Performance Home; there, the knob hidden, HOME toggles the chain view "
          "and the Performance Home; the knob shown, HOME hides it; MIDI CC 70 (>= 64) is HOME (0: nothing)",
          pfb == bytes([1, 0]) and q0 == "perf" and c1w == c0 and c1x == c0 and c1 == e1 != c0 and q1 == "perf" and c2w == e1 and c2 == c0 and q2 == "perf:preset"
          and q3 == "perf:scenes" and q4 in ("perf:gear", "perf:scenes") and q5 == "perf:chain" and q6 == "perf" and q7.startswith("home:")
          and q8.endswith(":0") and not q8.startswith("home") and q9 == q7 and q10 == "perf" and q11.startswith("home:") and q11b == "perf" and q11c == "perf"
          and c11 == rd(sym["preset_cur"]) and q12 == "home:2" and q13 == "perf"
          and q14.startswith("home:") and q15 == "perf" and q16 == "perf" and q17.startswith("home:") and q18 == q17 and q19 == "perf",
          f"{pfb} {q0} {c0} {e1} {c1w} {c1x} {c1} {q1} {c2w} {c2} {q2} {q3} {q4} {q5} {q6} {q7} {q8} {q9} {q10} {q11} {q11b} {q11c} {q12} {q13} {q14} {q15} {q16} {q17} {q18} {q19}")
    # build 152: the Tiny Stomp's Performance Home: Settings (the wrench, SYS) and Save (the floppy, SAVE) top left,
    # knob stops between the menu icon and the gear; Settings > Knob > Settings + Save Icons off: gone (the old way)
    tn0 = rd(sym["tiny"]); wr(sym["tiny"], 1); call("prefs_apply"); call("ui_set_menu", sym["menu_page"])
    call("ui_input", 0, 1, 0); call("ui_input", -30, 0, 0); t0 = ustr()
    call("ui_input", 1, 0, 0); t1 = ustr(); call("ui_input", 1, 0, 0); t2 = ustr(); call("ui_input", 1, 0, 0); t2b = ustr()
    call("ui_input", -1, 0, 0); call("ui_input", 0, 1, 0); t3 = ustr(); call("ui_home_button"); t4 = ustr()
    call("ui_input", -1, 0, 0); call("ui_input", 0, 1, 0); t5 = ustr(); call("ui_sys_button"); t6 = ustr()
    wf_("s_ko_btns", 0.0); call("prefs_apply"); t7 = ustr(); call("ui_input", -30, 0, 0); call("ui_input", 1, 0, 0); t8 = ustr()
    wf_("s_ko_btns", 1.0); wr(sym["tiny"], tn0); call("prefs_apply"); call("ui_set_menu", 0)
    call("ui_input", 0, 0, 1); t9 = ustr()
    check("app (build 152): the Tiny Stomp's Performance Home: from the menu icon the knob goes to Settings, Save, then "
          "the gear; Save opens the save list, Settings opens Settings (HOME / SYS back: the knob still on it); "
          "Settings + Save Icons off: not there (the menu icon, then the gear)",
          t0 == "perf:menu" and t1 == "perf:settings" and t2 == "perf:save" and t2b in ("perf:gear", "perf:scenes")
          and t3.startswith("save:") and t4 == "perf:save" and t5.startswith("settings") and t6 == "perf:settings"
          and t7 == "perf:preset" and t8 in ("perf:gear", "perf:scenes") and t9 == "perf",
          f"{t0} {t1} {t2} {t2b} {t3} {t4} {t5} {t6} {t7} {t8} {t9}")
    # 8q. build 154: block pages' dials (Settings > Appearance > Block Controls: Dials, the default; Dial Position):
    # the sliding controls in one line of dials, fixed at the top (or bottom); the knob: the card, the dials, then the
    # rows (bottom: the rows first); a press on a dial edits it; Sliders: the page as before. DL: ui.c's layout.
    def labels_(b_):                                       # every knob stop of block b_'s page, in order (its label)
        call("ui_block_button", b_, 0); call("ui_input", -40, 0, 0)
        out_ = []
        for _ in range(16):
            mu.mem_write(BUF + 8, b"\0" * 48)
            call("ui_selected", BUF, BUF + 8)
            l_ = bytes(mu.mem_read(BUF + 8, 48)).split(b"\0")[0].decode() or ustr()
            if not out_ or out_[-1] != l_: out_.append(l_)
            call("ui_input", 1, 0, 0)
        call("ui_home_button")
        return out_
    def dl_():                                             # DL: on, nd, nl, narrow, bottom; sy, sh, cell, ry0, nvis
        r_ = bytes(mu.mem_read(sym["DL"], 20))
        return struct.unpack("<bbbbbbhhhhhhh", r_[:6] + r_[6:20])
    def fits_(b_):                                         # the page's layout on the screen: the strip and the rows apart
        call("ui_block_button", b_, 0); call("ui_refresh"); d_ = dl_(); call("ui_home_button")
        on_, _, nd_, nl_, _, bot_, sy_, sh_, _, cell_, _, ry0_, nv_ = d_
        rows_end = ry0_ + nv_ * 29 - 2
        if not on_: return "s" if nd_ == 0 or 300 // nd_ < 46 else False   # (build 155: too many (the EQs): sliders)
        return on_ == 1 and nv_ >= 1 and sy_ + sh_ <= 240 and cell_ * nd_ <= 300 and (rows_end <= sy_ if bot_ else rows_end <= 240 and ry0_ >= sy_ + sh_)
    wf_("s_dials", 0.0); wf_("s_dial_pos", 0.0); call("prefs_apply")
    da = labels_(2); dfit = [fits_(b_) for b_ in range(8)]
    call("ui_block_button", 2, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0)   # (the first dial: edit it)
    call("ui_selected", BUF, BUF + 8); va_ = rd(BUF); v0_ = rf(va_); call("ui_input", 2, 0, 0); v1_ = rf(va_)
    call("ui_input", 0, 1, 0); de = ustr(); call("ui_input", 1, 0, 0); de2 = ustr(); mu.mem_write(va_, struct.pack("<f", v0_)); call("ui_home_button")
    wf_("s_dial_pos", 1.0); call("prefs_apply"); db_ = labels_(2); bfit = [fits_(b_) for b_ in range(8)]
    wf_("s_dials", 1.0); wf_("s_dial_pos", 0.0); call("prefs_apply"); ds = labels_(2)
    call("ui_block_button", 2, 0); call("ui_refresh"); doff = dl_()[0]; call("ui_home_button")
    dials_ = ["Amp: Input", "Amp: Output", "Amp: Normalize"]   # (build 163: Normalize, #98)
    check("app (build 154): block pages' dials: the knob goes to the card, the dials (Input, Output, Normalize), then the rows; "
          "Dial Position Bottom: the rows, then the dials; a press edits a dial (a turn moves its value; a press: done, "
          "the knob moves on); the strip and the rows fit every block's page, top and bottom (build 155: too many to fit, the EQs: sliders); Sliders: as before (no "
          "dials, the rows in their order)",
          da[0] == "Amp" and da[1:4] == dials_ and len(da) > 4 and db_[0] == "Amp" and db_[-3:] == dials_
          and sorted(da) == sorted(db_) == sorted(ds) and ds != da and v1_ != v0_ and de == "Amp:" + str(int(de[4:]))
          and de2 != de and all(dfit) and all(bfit) and doff == 0 and dfit.count(True) >= 4 and "s" in dfit,
          f"{da} {db_} {ds} {v0_} {v1_} {de} {de2} {dfit} {bfit} {doff}")
    # build 156: a double press on a dial (or slider) sets its default (the Amp's Input: 0 dB); slow (past 400 ms) or
    # Settings > Knob > Double Press Resets off: as before (in and out of editing); ctl_default: a copy's, the Split's
    def dbl_(slow=False):
        call("ui_block_button", 2, 0)
        for _ in range(8):                                 # (the knob to Input: a dial, or its slider row)
            call("ui_input", 1, 0, 0); mu.mem_write(BUF + 8, b"\0" * 48); call("ui_selected", BUF, BUF + 8)
            if bytes(mu.mem_read(BUF + 8, 48)).split(b"\0")[0] == b"Amp: Input": break
        call("ui_input", 0, 1, 0); a_ = rd(BUF); call("ui_input", 3, 0, 0); call("ui_input", 0, 1, 0)
        moved = rf(a_); call("ui_refresh"); call("ui_input", 0, 1, 0)        # (done; a press: editing again)
        for _ in range(10 if slow else 1): call("ui_refresh")
        call("ui_input", 0, 1, 0); e_ = rd(sym["editing"]); r_ = rf(a_)
        mu.mem_write(a_, struct.pack("<f", 0.0)); call("ui_home_button")
        return moved, r_, e_
    wf_("s_dials", 0.0); call("prefs_apply")
    dd0 = dbl_(); dd1 = dbl_(slow=True); wf_("s_dbl_def", 0.0); call("prefs_apply"); dd2 = dbl_()
    wf_("s_dbl_def", 1.0); call("prefs_apply"); wf_("s_dials", 1.0); call("prefs_apply"); dd3 = dbl_()   # (sliders too)
    xk_ = sym["xk"]
    def cdef_(a_):
        mu.mem_write(BUF, b"\0" * 4); ok_ = call("ctl_default", a_, BUF); return ok_ & 0xFF, rf(BUF)
    cs_ = cdef_(xk_ + (10 * 16 + 2) * 4); cw_ = cdef_(xk_ + (9 * 16 + 0) * 4); cn_ = cdef_(sym["s_dials"])
    check("app (build 156): a double press on a dial sets its default (Amp Input +3 -> 0 dB; not editing after); "
          "slow, or Double Press Resets off: as before (it stays); sliders too; ctl_default: the Split's A pan -1, the "
          "Wah's position 0.5, a setting: none",
          dd0[0] != 0 and dd0[1] == 0 and dd0[2] == 0 and dd1[1] == dd1[0] != 0 and dd2[1] == dd2[0] != 0
          and dd3[0] != 0 and dd3[1] == 0 and cs_ == (1, -1.0) and cw_ == (1, 0.5) and cn_[0] == 0,
          f"{dd0} {dd1} {dd2} {dd3} {cs_} {cw_} {cn_}")
    wf_("s_home", 1.0); wf_("s_tile_names", 1.0); call("prefs_apply")
    # v43c: on Home a preset or scene change leaves the bar alone (the name / boxes show it); on a block page a message
    for _ in range(4):
        if ustr().startswith("home"): break
        call("ui_input", 0, 0, 1)
    mu.mem_write(sym["msg_ticks"], b"\0\0\0\0")
    m_save = rb_f("s_fs_mode")                              # (the footswitches: Presets, then Scenes mode)
    wf_("s_fs_mode", 0.0); call("fs_action", 1); call("preset_settled")
    wf_("s_fs_mode", 1.0); call("fs_action", 1); mt0 = rb("msg_ticks")
    call("ui_block_button", 1, 0); wf_("s_fs_mode", 0.0); call("fs_action", 0); mt1 = rb("msg_ticks"); call("preset_settled")
    mu.mem_write(sym["msg_ticks"], b"\0\0\0\0")
    wf_("s_fs_mode", 1.0); call("fs_action", 1); mt2 = rb("msg_ticks"); call("ui_input", 0, 0, 1)
    cmd("scene 1"); call("ctl_feed"); wf_("s_fs_mode", m_save)
    check("app: on Home a preset or scene change shows no message (the bar stays: the name and the scene boxes show "
          "it); on a block page both do", mt0 == 0 and mt1 > 0 and mt2 > 0, f"{mt0} {mt1} {mt2}")
    # list rows: a press opens the list, a hold edits in place (the setting's default)
    mu.mem_write(sym["PF"] + PF_LIST_HOLD, b"\x00")
    call("ui_block_button", 1, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); l1 = ustr()
    call("ui_input", 0, 0, 1); lh = call("ui_wants_hold"); call("ui_hold"); l2 = ustr()
    call("ui_input", 0, 1, 0); call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1)
    mode_ = int(rb_f("s_fs_mode"))
    call("ui_sys_button"); call("ui_input", 0, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 0, 1, 0); l3 = ustr()
    call("ui_input", 0, 0, 1); call("ui_sys_button")
    check("app: 'List settings: Press opens the list': a press on OD/FX > Type opens the list, a hold edits in place; "
          "in Settings too (Footswitches > Mode)", l1.startswith("pick:") and lh == 1 and l2 == "OD/FX:1:edit"
          and l3 == f"pick:{mode_}",
          f"{l1} {lh} {l2} {l3}")
    mu.mem_write(sym["PF"] + PF_LIST_HOLD, b"\x01")
    for h in hk:
        mu.hook_del(h)
    cmd("preset_delete 9"); cmd("preset_delete 10")
    for k_, v_ in (("s_both_tap", 1.0), ("s_both_hold", 2.0), ("s_fs_mode", 2.0), ("s_fs_l", 0.0), ("s_fs_r", 1.0), ("s_jump_scn", 0.0), ("s_loop_via", 2.0)):
        wf_(k_, v_)
    call("scenes_reset"); call("ctl_feed")

    # 8j. v45: the looper (dsp/looper.c, its own desktop check: looper_check) in the firmware: Looper mode's jobs, the
    # loop in the SDRAM, holds (undo / clear), the lights, MIDI CC 60..63, USB 'loop', the status
    LPA = sym["LP"]
    lpf = lambda off: struct.unpack("<i", bytes(mu.mem_read(LPA + off, 4)))[0]   # (struct looper: looper.h)
    lstate, llen, lpos, lcur, llayer, lundo, lredo = (lambda: lpf(20)), (lambda: lpf(12)), (lambda: lpf(16)), \
        (lambda: lpf(24)), (lambda: lpf(32)), (lambda: lpf(44)), (lambda: lpf(48))   # (build 140: + slots at 28)
    LIN, LOUT = sym["loop_in"], sym["loop_out"]
    call("looper_init", LPA, sym["loop_mem"], 2 * 0x637000, sym["loop_bk"], 0x10000, sym["loop_pre"])   # (as main)
    def lrun(blocks, x):                                   # the DSP interrupt's call, `blocks` of 32 samples of x
        mu.mem_write(LIN, struct.pack("<32f", *([x] * 32)))
        for _ in range(blocks):
            call("looper_process", LPA, LIN, LOUT, 32)
        return struct.unpack("<32f", bytes(mu.mem_read(LOUT, 128)))
    wf_ = lambda k_, v_: mu.mem_write(sym[k_], struct.pack("<f", v_))
    m_save = rb_f("s_fs_mode")
    wf_("s_both_tap", 0.0); wf_("s_both_hold", 1.0)          # (v43's defaults: tap both = the next mode)
    wf_("s_fs_mode", 3.0); jl = (call("fs_job", 0), call("fs_job", 1))
    wf_("s_fs_mode", 0.0); cyc = []
    for t_ in range(4):
        wr(sym["rem_fs"], 2); fsi(0, 0, 0, 80000 + 10 * t_); cyc.append(rb_f("s_fs_mode"))
    check("app: Looper mode: left = rec / play / dub, right = stop / play (jobs 17, 18); tapping both cycles Presets -> "
          "Scenes -> Stomp -> Looper -> Presets", jl == (17, 18) and cyc == [1.0, 2.0, 3.0, 0.0], f"{jl} {cyc}")
    wf_("s_fs_mode", 3.0)
    call("fs_action", 0); st1 = lstate()
    lrun(300, 0.25); call("fs_action", 0); st2, n2 = lstate(), llen()
    o = lrun(200, 0.0); stored = struct.unpack("<h", bytes(mu.mem_read(sym["loop_mem"] + 2 * 5000, 2)))[0]
    lit = (call("fs_lit", 0, 0), call("fs_lit", 1, 0))
    check("app: left: records (state 1), again: plays (2) a 9600-sample loop, kept in the SDRAM (0x80400000) as int16; "
          "the right light is on while it plays", sym["loop_mem"] >= 0x80400000 and st1 == 1 and st2 == 2 and n2 == 9600 and abs(o[10] - 0.25) < 0.002
          and abs(stored - 8192) < 3 and lit == (0, 1), f"{st1} {st2} {n2} {o[10]:.4f} {stored} {lit}")
    call("fs_action", 0); lrun(300, 0.125); dub_lit = call("fs_lit", 0, 0)   # (one lap: 9600)
    call("fs_action", 0); lrun(2, 0.0); o2 = lrun(300, 0.0)
    held_t = 90000
    call("fs_action", 0); wr(sym["fs_lhold"], 0); mu.mem_write(sym["fs_lhold_at"], struct.pack("<I", held_t))
    lrun(20, 0.3)                                          # (the overdub the press began writes 640 samples)
    fsi(0, 0, 1, held_t + 500); early = (lstate(), lundo())
    fsi(0, 0, 1, held_t + 800); o3 = lrun(300, 0.0); after_hold = (lstate(), lundo(), lredo())
    check("app: overdub (left light on), left: plays the layer (0.375); left pressed and held 0.8 s (Hold time): "
          "the overdub the press began is dropped and the last one undone (0.25), redo available",
          dub_lit == 1 and abs(o2[5] - 0.375) < 0.003 and early[0] == 3 and after_hold == (2, 0, 1) and abs(o3[5] - 0.25) < 0.003,
          f"{dub_lit} {o2[5]:.4f} {early} {after_hold} {o3[5]:.4f}")
    call("fs_action", 1); stop_st = lstate(); lrun(2, 0.0)
    wr(sym["loop_prev"], 2); wr(sym["fs_lhold"], 1); mu.mem_write(sym["fs_lhold_at"], struct.pack("<I", 95000))
    fsi(0, 0, 2, 95800); lrun(2, 0.0); clr = (lstate(), llen())
    check("app: right: stops (4); held: clears (fades, then empty)", stop_st == 4 and clr == (0, 0), f"{stop_st} {clr}")
    midi((0xB0, 60, 127)); m_rec = lstate(); lrun(200, 0.3); midi((0xB0, 60, 127)); m_play = lstate()
    midi((0xB0, 61, 127)); m_stop = lstate(); midi((0xB0, 63, 127)); lrun(2, 0.0); m_clr = lstate()
    out.clear(); hk = [stub("usb_write", grab_write)]
    cmd("loop a"); lrun(200, 0.2); cmd("loop a"); u_st, u_len = lstate(), llen()
    cmd("loop clear"); lrun(2, 0.0); u_clr = lstate(); cmd("loop x")
    for h in hk:
        mu.hook_del(h)
    check("app: MIDI CC 60 rec / play, 61 stop, 63 clear; USB 'loop a' (record, play: 6400 samples), 'loop clear'",
          (m_rec, m_play, m_stop, m_clr) == (1, 2, 4, 0) and (u_st, u_len, u_clr) == (2, 6400, 0)
          and "? loop a|b|undo|redo|clear|half|rev|wave" in "".join(out), f"{(m_rec, m_play, m_stop, m_clr)} {(u_st, u_len, u_clr)} {''.join(out)!r}")
    # build 140: 'loop half' / 'loop rev' (on, off, or switch), 'loop wave' (240 peaks in hex); Sync to drums with
    # the drums stopped: 'loop a' starts them and arms the recording for one bar later (a bar's count-in)
    hk = [stub("usb_write", grab_write)]
    out.clear(); cmd("loop half on"); cmd("loop rev"); h1 = "".join(out); hr = (rb_f("s_loop_half"), rb_f("s_loop_rev"))
    cmd("loop half off"); cmd("loop rev off"); hr0 = (rb_f("s_loop_half"), rb_f("s_loop_rev"))
    out.clear(); cmd("loop wave"); wv = "".join(out).strip()
    wf_("s_loop_sync", 1.0); call("drums_set", 0, 0); call("prefs_apply")
    cmd("loop a"); arm = (lstate(), rd(sym["dr_on"]), lpf(108), lpf(116)); bar = call("drums_bar_len", sym["DR"])
    cmd("loop b"); canc = (lstate(), rd(sym["dr_on"]))
    call("drums_set", 0, 0); wf_("s_loop_sync", 0.0); call("prefs_apply")
    for h in hk:
        mu.hook_del(h)
    check("app (build 140): USB 'loop half' / 'loop rev'; 'loop wave' (240 peaks); Sync to drums, drums off: 'loop a' "
          "starts them and arms the recording a bar later; 'loop b' cancels it",
          h1.count("ok loop on") == 2 and hr == (1.0, 1.0) and hr0 == (0.0, 0.0) and wv.startswith("loopwave ")
          and len(wv) == len("loopwave ") + 480 and arm == (5, 1, bar + 1, bar) and bar == 115200 and canc == (0, 1),
          f"{h1!r} {hr} {hr0} {wv[:20]!r} {len(wv)} {arm} {bar} {canc}")
    call("prefs_apply")
    pfs = bytes(mu.mem_read(sym["PF"] + 11, 2)); ptag = mu.mem_read(sym["PF"] + 17, 1)[0]
    check("app: the UI gets Looper mode's jobs (UI_FS_LOOP_A / B) and the LOOPER tag (5)", pfs == bytes([17, 18]) and ptag == 4,
          f"{pfs.hex()} {ptag}")
    # v46: EQ + Mod module buttons together: Looper mode on / off (each waits 80 ms for the other, or until let go)
    EQB, MODB = 1 << 4, 1 << 5
    BST = sym["bst"]                                         # (v56: buttons.h, its waiting set at +12)
    wf_("s_fs_mode", 1.0); eq0, md0 = getf("eq"), getf("mod")
    wf_("s_loop_page", 0.0); wf_("s_dr_page", 0.0)          # (v52+: "Buttons open the page" off: the pairs as v46 / v51)
    mod_in(EQB, EQB, 100000); pend = struct.unpack("<I", bytes(mu.mem_read(BST + 12, 4)))[0]; mod_in(MODB, EQB | MODB, 100030)
    on_ = rb_f("s_fs_mode"); mod_in(0, 0, 100200)
    mod_in(MODB, MODB, 101000); mod_in(EQB, EQB | MODB, 101020); off_ = rb_f("s_fs_mode")
    mod_in(0, 0, 101200)
    blocks_same = (getf("eq"), getf("mod")) == (eq0, md0)
    check("app: EQ + Mod pressed together (30 ms apart): Looper mode (from Scenes), again: back to Scenes; neither "
          "block toggled", pend == 1 << 8 and on_ == 3.0 and off_ == 1.0 and blocks_same, f"{pend} {on_} {off_} {blocks_same}")
    mu.mem_write(sym["PF"] + 9, b"\x01")                    # (PF.module_toggle: a press switches the block)
    mod_in(EQB, EQB, 102000); w50 = getf("eq"); mod_in(0, EQB, 102050); w50b = getf("eq")
    mod_in(0, EQB, 102080); a80 = getf("eq")
    mod_in(MODB, MODB, 103000); mod_in(0, 0, 103010); rel = getf("mod")
    wf_("s_loop_via", 1.0); mod_in(EQB, EQB, 104000); now_ = getf("eq"); wf_("s_loop_via", 2.0)
    check("app: EQ alone toggles its block after 80 ms (not at 50); Mod tapped and let go: at once; Looper: 'Footswitch "
          "cycle' (no EQ + Mod): at once", w50 == eq0 and w50b == eq0 and a80 != eq0 and rel != md0 and now_ == eq0,
          f"{eq0} {w50} {w50b} {a80} {md0} {rel} {now_}")
    setf("eq", eq0); setf("mod", md0); mu.mem_write(sym["PF"] + 9, b"\x00")
    wf_("s_fs_mode", m_save); wf_("s_both_tap", 1.0); wf_("s_both_hold", 2.0); call("prefs_apply")

    # v51: the drum machine: Delay + Reverb together start / stop it (neither block toggled); "Their blocks only": at
    # once, as v50; USB "drums"; one tempo with tap tempo; it sounds (drums_process, as the interrupt runs it)
    DR = sym["DR"]; DELB, REVB = 1 << 6, 1 << 7
    call("drums_init", DR); wr(sym["dr_on"], 0)
    dl0, rv0 = getf("delay"), getf("rev")
    mod_in(DELB, DELB, 110000); mod_in(REVB, DELB | REVB, 110040)
    d_on, d_cmd = rb("dr_on"), rd(DR + 12); mod_in(0, 0, 110200)
    mod_in(REVB, REVB, 111000); mod_in(DELB, DELB | REVB, 111010)
    d_off, d_cmd2 = rb("dr_on"), rd(DR + 12); mod_in(0, 0, 111200)
    same = (getf("delay"), getf("rev")) == (dl0, rv0)
    check("app (v51): Delay + Reverb pressed together: drums on (start), again: off (stop); neither block toggled",
          (d_on, d_cmd, d_off, d_cmd2) == (1, 1, 0, 2) and same, f"{(d_on, d_cmd, d_off, d_cmd2)} {same}")
    mu.mem_write(sym["PF"] + 9, b"\x01")
    mod_in(DELB, DELB, 112000); w_ = getf("delay"); mod_in(0, 0, 112010); rel_ = getf("delay")
    wf_("s_dr_via", 1.0); mod_in(REVB, REVB, 113000); now_ = getf("rev"); wf_("s_dr_via", 0.0)
    mod_in(EQB, EQB, 114000); mod_in(DELB, EQB | DELB, 114020); eqx, dlx = getf("eq"), getf("delay")
    mod_in(0, 0, 114200)
    check("app (v51): Delay alone, let go: its block at once; 'Their blocks only': Reverb at once; EQ then Delay "
          "(not a chord): EQ does its job, Delay waits", w_ == dl0 and rel_ != dl0 and now_ != rv0 and eqx != eq0
          and dlx == rel_ and rb("dr_on") == 0, f"{dl0} {w_} {rel_} {rv0} {now_} {eq0} {eqx} {dlx}")
    setf("eq", eq0); setf("delay", dl0); setf("rev", rv0); mu.mem_write(sym["PF"] + 9, b"\x00")
    wf_("s_loop_page", 1.0); wf_("s_dr_page", 1.0)
    # v52: the button pairs open the Drums / Looper page: off -> its page, and on; on, from elsewhere -> just its page;
    # on its page -> off / on; its card switches it; USB 'drums on' shows there; "Buttons open the page" off: as v51 / v46
    def pair(a, b, t):
        mod_in(a, a, t); mod_in(b, a | b, t + 30); mod_in(0, 0, t + 200)
    call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1)
    cmd("drums on"); call("pages_sync"); run_mirror = rb_f("s_dr_run")
    h0 = ustr(); pair(DELB, REVB, 120000); s_open, on_open = ustr(), rb("dr_on")
    pair(REVB, DELB, 121000); s_tog, on_tog = ustr(), rb("dr_on")
    call("ui_input", 0, 1, 0); call("pages_sync"); on_card = rb("dr_on")
    call("ui_input", 0, 0, 1); s_home = ustr(); pair(DELB, REVB, 122000); s_reopen = ustr()
    check("app (v52): Delay + Reverb with the drums on (USB): the Drums page, still on; again: off (page kept); its "
          "card: on; HOME: Home",
          run_mirror == 1.0 and h0.startswith("home") and s_open == "Drums:0" and on_open == 1 and s_tog == "Drums:0"
          and on_tog == 0 and on_card == 1 and s_home.startswith("home") and s_reopen == "Drums:0" and rb("dr_on") == 1,
          f"{run_mirror} {h0} {s_open} {on_open} {s_tog} {on_tog} {on_card} {s_home} {s_reopen} {rb('dr_on')}")
    cmd("drums off"); call("pages_sync"); call("ui_input", 0, 0, 1); h1 = ustr()
    pair(DELB, REVB, 123000); s_start, on_start = ustr(), rb("dr_on"); pair(DELB, REVB, 123300); on_2nd = rb("dr_on")
    cmd("drums off"); call("pages_sync"); call("ui_input", 0, 0, 1)
    wf_("s_dr_start", 1.0); pair(DELB, REVB, 123600); on_st1 = rb("dr_on"); wf_("s_dr_start", 0.0)
    cmd("drums off"); call("pages_sync"); call("ui_input", 0, 0, 1)
    wf_("s_dr_page", 0.0); pair(DELB, REVB, 124000); s_v51, on_v51 = ustr(), rb("dr_on")
    pair(DELB, REVB, 125000); off_v51 = rb("dr_on"); wf_("s_dr_page", 1.0); call("pages_sync")
    check("app (v54): drums off, Delay + Reverb from Home: just the Drums page; again: they start; 'Start on opening': "
          "the page and they start (v52); 'Buttons open the page' off: they start / stop, the screen stays",
          s_start == "Drums:0" and on_start == 0 and on_2nd == 1 and on_st1 == 1 and s_v51 == h1 and on_v51 == 1
          and off_v51 == 0, f"{h1} {s_start} {on_start} {on_2nd} {on_st1} {s_v51} {on_v51} {off_v51}")
    cmd("drums off"); call("pages_sync")
    wf_("s_fs_mode", 0.0); call("pages_sync"); h2 = ustr()
    pair(EQB, MODB, 126000); s_lp, m_lp = ustr(), rb_f("s_fs_mode")
    pair(MODB, EQB, 126500); m_lp2 = rb_f("s_fs_mode")
    pair(MODB, EQB, 127000); m_lp3 = rb_f("s_fs_mode")
    call("ui_input", 0, 1, 0); call("pages_sync"); m_card = rb_f("s_fs_mode")
    call("ui_input", 0, 0, 1); call("pages_sync"); h3, m_left = ustr(), rb_f("s_fs_mode")
    wf_("s_loop_keep", 1.0); pair(EQB, MODB, 128000); pair(EQB, MODB, 128300); call("ui_input", 0, 0, 1)
    call("pages_sync"); m_kept = rb_f("s_fs_mode"); pair(EQB, MODB, 128600); s_back, m_back = ustr(), rb_f("s_fs_mode")
    pair(EQB, MODB, 128900); call("ui_input", 0, 0, 1); call("pages_sync"); wf_("s_loop_keep", 0.0)
    wf_("s_loop_start", 1.0); pair(EQB, MODB, 129200); s_st1, m_st1 = ustr(), rb_f("s_fs_mode")
    call("ui_input", 0, 0, 1); call("pages_sync"); m_st1_left = rb_f("s_fs_mode"); wf_("s_loop_start", 0.0)
    wf_("s_loop_page", 0.0); pair(EQB, MODB, 130000); call("pages_sync"); s_v46, m_v46 = ustr(), rb_f("s_fs_mode")
    pair(EQB, MODB, 130500); m_v46b = rb_f("s_fs_mode"); wf_("s_loop_page", 1.0); call("pages_sync")
    check("app (v54): EQ + Mod from Home: just the Looper page; again: Looper mode on, again: off; its card: on; HOME: "
          "Looper mode ends (v53); 'Until switched off': it stays on at Home, the pair then just opens the page; "
          "'Start on opening': the page and Looper mode (v52); 'Buttons open the page' off: Looper mode on / off, the "
          "screen stays",
          h2.startswith("home") and s_lp == "Looper:0" and m_lp == 0.0 and m_lp2 == 3.0 and m_lp3 == 0.0
          and m_card == 3.0 and h3.startswith("home") and m_left == 0.0 and m_kept == 3.0 and s_back == "Looper:0"
          and m_back == 3.0 and s_st1 == "Looper:0" and m_st1 == 3.0 and m_st1_left == 0.0
          and s_v46 == h3 and m_v46 == 3.0 and m_v46b == 0.0,
          f"{h2} {s_lp} {m_lp} {m_lp2} {m_lp3} {m_card} {h3} {m_left} {m_kept} {s_back} {m_back} {s_st1} {m_st1} "
          f"{m_st1_left} {s_v46} {m_v46} {m_v46b}")
    wf_("s_fs_mode", m_save); call("pages_sync")
    cmd("drums on"); u_on = rb("dr_on"); cmd("drums toggle"); u_tg = rb("dr_on"); cmd("drums off"); u_off = rb("dr_on")
    check("app (v51): USB 'drums on|toggle|off'", (u_on, u_tg, u_off) == (1, 0, 0), f"{(u_on, u_tg, u_off)}")
    wf_("s_dr_tap", 1.0); call("prefs_apply")
    call("tap_tempo", 200000); call("tap_tempo", 200500); call("tap_tempo", 201000); call("prefs_apply")
    b120, d120 = rb_f("s_dr_bpm"), rf(DR + 4)
    wf_("s_dr_bpm", 90.0); call("prefs_apply"); tb90 = rd(sym["tap_beat"])
    wf_("s_dr_tap", 0.0); wf_("s_dr_bpm", 100.0); call("prefs_apply"); own = rf(DR + 4); tb_own = rd(sym["tap_beat"])
    check("app (v51): Tempo follows tap: taps at 120 BPM set the drums' tempo (setting and running); Tempo 90 sets the "
          "tap tempo (667 ms); off: the drums' own (100), tap tempo untouched",
          b120 == 120.0 and abs(d120 - 120.0) < 1e-3 and tb90 == 667 and abs(own - 100.0) < 1e-3 and tb_own == 667,
          f"{b120} {d120} {tb90} {own} {tb_own}")
    wf_("s_dr_tap", 1.0); call("prefs_apply")
    DB = 0x2023C400
    call("drums_init", DR); wf(DR + 8, 1.0); call("drums_cmd", DR, 1)
    call("drums_process", DR, DB, 32); call("drums_process", DR, DB, 32)
    pk = max(abs(x) for x in struct.unpack("<32f", bytes(mu.mem_read(DB, 128))))
    call("drums_init", DR)
    check("app (v51): drums_process on the pedal's core: a start sounds at once (Rock: a kick)", pk > 0.01, f"{pk}")

    # 8k. v47: Bluetooth MIDI (drivers/ble.c): the module's set-up (stock's sequence, one step per due time), its
    # +IND=... lines for the connection, the MIDI byte parser (running status, real-time inside a message, SysEx
    # skipped) into midi_in, and the pedal's changes sent while a device is connected
    U5 = 0x40194000
    tx = []
    htx = mu.hook_add(UC_HOOK_MEM_WRITE, lambda uc, acc, a, sz, v, d: tx.append(v & 0xFF), begin=U5 + 0x1C, end=U5 + 0x1F)
    wr(U5 + 0x14, 1 << 23)                                  # STAT.TDRE: room to send
    pin = []                                                # GPIO2_10 as driven: 1 high (DR_SET), 0 low (DR_CLEAR)
    hpin = mu.hook_add(UC_HOOK_MEM_WRITE, lambda uc, acc, a, sz, v, d: pin.append(int(a == 0x401BC084))
                       if v >> 10 & 1 else None, begin=0x401BC084, end=0x401BC08B)
    PKB = BUF2 + 0x240
    def ble_feed(data):
        h = rd(sym["ble_head"])
        for b_ in data:
            mu.mem_write(sym["ble_ring"] + h, bytes([b_])); h = (h + 1) % 4096
        wr(sym["ble_head"], h)
    def drain():                                            # (v48: sending goes through a ring the interrupt empties;
        for _ in range(400):                                #  v49b: as fast as it is allowed: all, here; v50c: the
            wr(sym["tx_allow"], 1 << 20)                    #  waiting frames go 256 bytes at a time)
            wr(U5 + 0x18, rd(U5 + 0x18) | 1 << 23); call("LPUART5_IRQHandler")
            if (rd(sym["h_snd"]) == rd(sym["h_top"]) and rd(sym["resend"]) & 0x80000000
                    and rd(sym["tq_h"]) == rd(sym["tq_t"]) and rd(sym["tq_h"] + 4) == rd(sym["tq_t"] + 4)): break
            call("hist_feed")                               # (build 135: and the text queues empty)
    def ble_all(ms_):
        got = []
        while call("ble_midi", PKB, ms_):
            got.append(tuple(mu.mem_read(PKB + 1, 3)))
        drain()
        return got
    wr(0x401BC000, rd(0x401BC000) | 1 << 10)                # (left on: high)
    call("ble_power", 0, 0); pin_off = pin[-1:] == [0]
    call("ble_power", 1, 1000); pin_on = pin[-1:] == [1]; s0 = call("ble_state")
    ble_all(1399); early = list(tx)
    for t_ in (1400, 1500, 1900, 2000, 2100, 2200): ble_all(t_)
    want = (b"\xff" + b"AT+SETBLENAME=Open Stomp\r\n" + b"AT+SETLOCALNAME=Open Stomp\r\n" +
            b"AT+SETDACENABLE=1\r\n" + b"\xfe")
    s1 = call("ble_state")
    check("app: Bluetooth (v47): off drives GPIO2_10 low, on high; set-up as stock: nothing for 400 ms, then 0xFF, "
          "the names, the DAC, 0xFE; then ready", pin_off and pin_on and s0 == 1 and early == [] and
          bytes(tx) == want and s1 == 2, f"{pin_off} {pin_on} {s0} {early} {bytes(tx)} {s1}")
    ble_feed(b"\xf5\xf4+IND=BLECONNECTED\r\n"); ble_all(3000); s2 = call("ble_state")
    ble_feed(bytes([0xB0, 80, 127, 81, 0xF8, 0, 0xF0, 1, 2, 3, 0xF7, 0xC1, 5, 0xF5, 0xF4]) + b"OK=MIDI\r\n" + bytes([0xB2, 69, 2]))
    got = ble_all(3000)
    check("app: Bluetooth: +IND=BLECONNECTED: linked; CC, running status, clock inside a message, SysEx skipped, "
          "PC, the module's lines skipped", s2 == 3 and got == [(0xB0, 80, 127), (0xF8, 0, 0), (0xB0, 81, 0),
          (0xC1, 5, 0), (0xB2, 69, 2)], f"{s2} {got}")
    # v48: the tunnel: bytes in (7-bit packed SysEx 04 frames) read as USB's are, a command's reply out as text
    # (02 frames), a credit (05) every 256 bytes taken
    def pack7(data):
        o_ = bytearray()
        for i in range(0, len(data), 7):
            g_ = data[i:i + 7]
            o_.append(sum((b_ >> 7 & 1) << k for k, b_ in enumerate(g_))); o_ += bytes(b_ & 127 for b_ in g_)
        return bytes(o_)
    os_frame = lambda t_, pl: bytes([0xF0, 0x7D, 0x4F, 0x53, t_]) + pl + b"\xf7"
    def frames(bs):
        out_, i = [], 0
        while (i := bs.find(b"\xf0", i)) >= 0:
            j = bs.find(b"\xf7", i); out_.append((bs[i + 1:i + 4], bs[i + 4], bs[i + 5:j])); i = j
        return out_
    host0 = call("ble_host")
    ble_feed(os_frame(4, pack7(b"ble log\r\n"))); ble_all(3000); host1 = call("ble_host")
    LN = BUF2 + 0x340
    r_line = call("ble_read_line", LN, 96); line_ = bytes(mu.mem_read(LN, 16)).split(b"\0")[0]
    tx.clear(); wr(sym["out_ble"], 1); call("command", LN); wr(sym["out_ble"], 0); drain()
    def fl127(bs):                                          # v50: the 06 frames' Fletcher sums
        a_ = b_ = 0
        for x in bs: a_ = (a_ + x) % 127; b_ = (b_ + a_) % 127
        return a_, b_
    def ckp(t_, pl):                                        # build 136: a control message's payload and check byte
        return bytes(pl) + bytes([fl127(bytes([t_]) + bytes(pl))[1]])
    def text06(fr_list):                                    # v50: the text of numbered frames (seq, sums checked)
        out_ = []
        for h_, t_, p_ in fr_list:
            if t_ == 6 and h_ == b"\x7dOS" and len(p_) >= 3 and fl127(p_[:-2]) == (p_[-2], p_[-1]):
                out_.append((p_[0], p_[1:-2]))
        return out_
    fr_ = frames(bytes(tx)); t6 = text06(fr_); text_ = b"".join(p_ for q_, p_ in t6)
    check("app: Bluetooth tunnel (v48): a command in a 04 frame is read as a line, its reply goes out in 02 frames",
          host0 == 0 and host1 == 1 and r_line == 1 and line_ == b"ble log" and text_.startswith(b"ble log: +IND=BLE")
          and text_.endswith(b"\r\n") and len(t6) == len(fr_) and [q_ for q_, p_ in t6] == list(range(len(t6))),
          f"{host0} {host1} {r_line} {line_} {text_[:40]} {[q_ for q_, p_ in t6]}")
    blob = bytes(range(256)) + b"\xff\x80\x7f"
    ble_feed(os_frame(4, pack7(blob))); ble_all(3000); tx.clear()
    RB = BUF2 + 0x400
    n_raw = call("ble_read_raw", RB, 400); drain(); got_raw = bytes(mu.mem_read(RB, n_raw))
    cr = [p_ for h_, t_, p_ in frames(bytes(tx)) if t_ == 5]
    # v49b: the module passes only so much: bytes go out as allowed (v50c: 1 per 200,000 cycles), a burst at most
    BYTE_C = 600000 * 1000 // 3000                        # (v50c: 3000 B/s, was 1500)
    wr(sym["tx_allow"], 0); wr(sym["pump_c"], (st["cyc"] + 100_000 - 10 * BYTE_C) & 0xFFFFFFFF)
    call("ble_midi", PKB, 3000); al10 = rd(sym["tx_allow"])
    wr(sym["pump_c"], (st["cyc"] + 100_000 - 1000 * BYTE_C) & 0xFFFFFFFF)
    call("ble_midi", PKB, 3000); al_cap = rd(sym["tx_allow"])
    for _ in range(4): call("ble_send", PKB, 3)
    tx.clear(); wr(sym["tx_allow"], 5); wr(U5 + 0x18, rd(U5 + 0x18) | 1 << 23); call("LPUART5_IRQHandler")
    sent5, tie = len(tx), rd(U5 + 0x18) >> 23 & 1
    drain(); tx.clear()
    check("app: Bluetooth (v49b): sending paced: 10 bytes' time allows 10, a long wait only the burst (v49d: 16); the interrupt sends "
          "what is allowed, then stops asking", al10 == 10 and al_cap == 16 and sent5 == 5 and tie == 0,
          f"{al10} {al_cap} {sent5} {tie}")
    r0, r1, r2, r3 = call("ble_rate", 0), call("ble_rate", 4000), call("ble_rate", 50), call("ble_rate", 3000)
    check("app: Bluetooth (v49c): ble rate: 3000 at start (v50c), set, kept within 300..11000", (r0, r1, r2, r3) ==
          (3000, 4000, 300, 3000), f"{r0} {r1} {r2} {r3}")
    # v49b: the status line over Bluetooth: whole for a new host, then only what changed, whole again after 20 s
    SL = BUF2 + 0x500
    def ble_stat(line, ms_):
        mu.mem_write(SL, line + b"\0"); tx.clear(); call("ble_status", SL, ms_); drain()
        return b"".join(p_ for q_, p_ in text06(frames(bytes(tx))))
    # build 131 (#70): by kind: a change of state at once, meters / DSP once a second, diagnostics every 10 s; whole
    # (full=1) for a new host and every 30 s; what the host has is what was sent (a field not sent keeps its old value).
    # Build 133: numbers without their trailing zeros; whole every 5 min (was 30 s), and after the host lost text (08)
    wr(sym["ble_fresh"], 1)
    st0 = ble_stat(b"t=0.5 pos=-1.000 k=0.350 v=1.2.0 w=10 d=95.000 e=1. f=A.0 g=-0.500\r\n", 4000)
    wr(sym["ble_fresh"], 1)
    st1 = ble_stat(b"t=1.0 dsp=40.0 gate=1.000 nam=Fuzz ble_tx=10 tun_note=E2\r\n", 5000)
    st2 = ble_stat(b"t=1.2 dsp=41.0 gate=0.000 nam=Fuzz ble_tx=20 tun_note=E2\r\n", 5200)   # gate: now
    st2b = ble_stat(b"t=1.4 dsp=42.0 gate=0.000 nam=Fuzz ble_tx=30 tun_note=E2\r\n", 5400)  # dsp, ble_tx: later
    st2c = ble_stat(b"t=2.0 dsp=42.0 gate=0.000 nam=Fuzz ble_tx=30 tun_note=E2\r\n", 6000)  # 1 s: dsp
    st2d = ble_stat(b"t=11.0 dsp=42.0 gate=0.000 nam=Fuzz ble_tx=40 tun_note=E2\r\n", 15000)  # 10 s: ble_tx
    st3a = ble_stat(b"t=31.0 dsp=42.0 gate=0.000 nam=Fuzz ble_tx=40\r\n", 35000)            # 30 s: no longer whole (t= alone: once a second)
    st3 = ble_stat(b"t=301.0 dsp=42.0 gate=0.000 nam=Fuzz ble_tx=40\r\n", 305000)           # 5 min: whole
    wr(sym["ble_st"] + 32, rd(sym["ble_st"] + 32) + 1)                                   # an 08 sent
    st4 = ble_stat(b"t=302.0 dsp=42.0 gate=0.000 nam=Fuzz ble_tx=40\r\n", 306000)
    st5 = ble_stat(b"t=303.0 dsp=42.0 gate=0.000 nam=Fuzz ble_tx=40\r\n", 307000)
    ble_feed(os_frame(9, b"")); drain(); ble_all(3000); drain()                          # build 134: a sync (09)
    st6 = ble_stat(b"t=304.0 dsp=42.0 gate=0.000 nam=Fuzz ble_tx=40\r\n", 308000)
    SLB = BUF2 + 0x3000
    # a long line (~4.2 KB, past the old 2560-byte buffers): whole, then only its last field when that changes
    def ble_stat_big(line, ms_):
        mu.mem_write(SLB, line + b"\0"); tx.clear(); call("ble_status", SLB, ms_); drain()
        return b"".join(p_ for q_, p_ in text06(frames(bytes(tx))))
    big = lambda last: b"t=40.0 " + b" ".join(b"k%03d=%s" % (i, b"0.000000" if i < 299 else last) for i in range(300)) + b"\r\n"
    wr(sym["ble_fresh"], 1)
    bg1 = ble_stat_big(big(b"0.000000"), 40000)
    bg2 = ble_stat_big(big(b"1.000000"), 40200)
    check("app: Bluetooth status (build 131): whole first (full=1); a change of state at once, DSP once a second, "
          "diagnostics every 10 s; a 4.2 KB line whole, then only its last field. Build 133: numbers without trailing "
          "zeros; whole again after 5 min (not 30 s), and after an 08; build 134: after a sync",
          st0 == b"t=0.5 full=1 pos=-1 k=0.35 v=1.2.0 w=10 d=95 e=1. f=A.0 g=-0.5\r\n"
          and st1 == b"t=1.0 full=1 dsp=40 gate=1 nam=Fuzz ble_tx=10 tun_note=E2\r\n" and st2 == b"t=1.2 gate=0\r\n"
          and st2b == b"" and st2c == b"t=2.0 dsp=42\r\n" and st2d == b"t=11.0 ble_tx=40\r\n" and st3a == b"t=31.0\r\n"
          and st3 == b"t=301.0 full=1 dsp=42 gate=0 nam=Fuzz ble_tx=40\r\n"
          and st4 == b"t=302.0 full=1 dsp=42 gate=0 nam=Fuzz ble_tx=40\r\n" and st5 == b"t=303.0\r\n"
          and st6 == b"t=304.0 full=1 dsp=42 gate=0 nam=Fuzz ble_tx=40\r\n"
          and bg1 == big(b"0").replace(b"0.000000", b"0").replace(b"t=40.0 ", b"t=40.0 full=1 ") and bg2 == b"t=40.0 k299=1\r\n",
          f"{st0} {st1} {st2} {st2b} {st2c} {st2d} {st3a} {st3} {st4} {st5} {st6} {len(bg1)} {bg2[:80]}")
    # v50: a resend: 07 <seq> from the host sends the kept frames again from there, in order; one no longer kept: 08
    top = rd(sym["h_top"])
    ble_feed(os_frame(7, bytes([(top - 2) & 127]))); tx.clear(); ble_all(3000)
    again = [q_ for q_, p_ in text06(frames(bytes(tx)))]
    ble_feed(os_frame(7, bytes([(top - 100) & 127]))); tx.clear(); ble_all(3000)
    gone = [(t_, p_) for h_, t_, p_ in frames(bytes(tx))]
    check("app: Bluetooth tunnel (v50): 07 sends the last two frames again, in order; asked for one long gone: 08 "
          "<where to go on>", again == [(top - 2) & 127, (top - 1) & 127] and gone == [(8, ckp(8, [top & 127]))],
          f"{top} {again} {gone}")
    # v50c: a long reply keeps the last 40 frames sent for resends (v50: a full queue pushed them all out), and
    # the UART ring holds at most 256 B of text, so what counts as sent is what is nearly on the air
    LN2 = BUF2 + 0x600
    sent_ = {}
    for i in range(125):                                    # (build 132: 110 frames kept, was 64)
        mu.mem_write(LN2, b"line %03d\r\n\0" % i); tx.clear(); call("ble_text", LN2); drain()
        for q_, p_ in text06(frames(bytes(tx))): sent_[q_] = p_
    top = rd(sym["h_top"])
    ble_feed(os_frame(7, bytes([(top - 40) & 127]))); tx.clear(); ble_all(3000)
    re40 = text06(frames(bytes(tx)))
    # v51: asked for one gone while later ones are still kept: 08 <the oldest kept>, then those, in order
    ble_feed(os_frame(7, bytes([(top - 120) & 127]))); tx.clear(); ble_all(3000)
    fr_ = frames(bytes(tx)); lost_ = [(t_, p_) for h_, t_, p_ in fr_ if t_ == 8]; re64 = text06(fr_)
    check("app: Bluetooth tunnel (v51, build 132): asked for one made but gone (120 back): 08 <the oldest kept (110 "
          "back)>, then all 110 again",
          lost_ == [(8, ckp(8, [(top - 110) & 127]))] and [q_ for q_, p_ in re64] == [(top - 110 + i) & 127 for i in range(110)]
          and all(sent_.get(q_) == p_ for q_, p_ in re64), f"{top} {lost_} {len(re64)}")
    mu.mem_write(LN2, b"x" * 50 + b"\r\n\0")
    for i in range(30): call("ble_text", LN2)               # (not drained: the module is slow)
    pend = (rd(sym["tx_head"]) - rd(sym["tx_tail"])) % 8192; queued = rd(sym["h_top"]) - rd(sym["h_snd"])
    drain(); ble_all(3000); drain()
    check("app: Bluetooth tunnel (v50c): 40 frames back resent whole and in order; undrained, the UART ring holds "
          "<= 256 B of text and the rest waits in the queue (<= 24)",
          len(re40) == 40 and all(sent_.get(q_) == p_ for q_, p_ in re40) and pend <= 256 and 0 < queued <= 24,
          f"{len(re40)} {pend} {queued}")
    # v50c: lines written while the last frame is still waiting join it (up to 60 characters since build 132, was 200)
    tx.clear(); f0 = rd(sym["h_top"])
    for i in range(40):                                     # (not drained: they wait)
        mu.mem_write(LN2, b"%02d slot name\r\n\0" % i); call("ble_text", LN2)
    f1 = rd(sym["h_top"]); drain(); ble_all(3000); drain()
    joined = b"".join(p_ for q_, p_ in text06(frames(bytes(tx))))
    check("app: Bluetooth tunnel (v50c): 40 short lines written while the module is busy go in a few frames, whole",
          f1 - f0 <= 20 and joined.endswith(b"".join(b"%02d slot name\r\n" % i for i in range(40))), f"{f1 - f0} {joined[-40:]}")
    # v50d: after a resend, new text doesn't wait behind it (and isn't dropped), and joins no frame already sent
    d0 = rd(sym["ble_st"] + 24); top = rd(sym["h_top"])
    ble_feed(os_frame(7, bytes([(top - 30) & 127]))); tx.clear()
    while call("ble_midi", PKB, 3000): pass                 # (the 07 read: rewound 30, most not yet sent again)
    mu.mem_write(LN2, b"after the resend\r\n\0"); r_ = call("ble_text", LN2); drain()
    got = text06(frames(bytes(tx)))
    check("app: Bluetooth tunnel (v50d): text written while a resend is pending goes at once, in a new frame after it",
          r_ == 1 and rd(sym["ble_st"] + 24) == d0 and got and got[-1] == (top & 127, b"after the resend\r\n") and
          [q_ for q_, p_ in got[:-1]] == [(top - 30 + i) & 127 for i in range(30)], f"{r_} {got[-1:]} {len(got)}")
    # build 135: the module stuck (nothing drains): text waits in the queues, never in the main loop (v51b waited 300 ms
    # a pass, then dropped it and the rest of the pass); 32 KB a queue, then dropped whole and counted
    mu.mem_write(LN2, b"y" * 150 + b"\r\n\0")
    d0 = rd(sym["ble_st"] + 24); c0 = st["cyc"]
    rs_ = [call("ble_text", LN2) for i in range(40)]
    c1 = st["cyc"]
    while call("ble_text", LN2): pass                       # (to full)
    c2 = st["cyc"]; full_ = rd(sym["tq_h"]) - rd(sym["tq_t"]); dr_ = rd(sym["ble_st"] + 24) - d0
    ms_ = lambda c: c / 600_000
    check("app: Bluetooth (build 135): stuck, text waits in the queue (no wait in the main loop); full (32 KB): "
          "dropped whole and counted", rs_ == [1] * 40 and ms_(c1 - c0) < 40 and 32768 - 152 < full_ <= 32768
          and dr_ == 152, f"{ms_(c1 - c0):.1f} ms {full_} {dr_} {rs_[:3]}")
    tx.clear(); drain()
    ys_ = b"".join(p_ for q_, p_ in text06(frames(bytes(tx))))
    check("app: Bluetooth (build 135): all of the queued text comes once the module takes it, whole and in order",
          ys_.endswith(b"y" * 150 + b"\r\n") and len(ys_) >= full_ and set(ys_) <= set(b"y\r\n")
          and ys_.count(b"\r\n") * 152 == len(ys_), f"{len(ys_)} {full_}")
    # build 135: a reply goes ahead of a status line still waiting (taking turns at a line's end)
    mu.mem_write(LN2, b"r" * 58 + b"\r\n\0")
    for i in range(12): call("ble_text", LN2)               # (stuck: the frames that may wait are full of these)
    SLS = BUF2 + 0x500; mu.mem_write(SLS, b"t=9.0 " + b"s" * 200 + b"\r\n\0")
    room0 = call("ble_room"); call("ble_status_text", SLS); room1 = call("ble_room")
    mu.mem_write(LN2, b"ok reply\r\n\0"); call("ble_text", LN2)
    tx.clear(); drain()
    pr_ = b"".join(p_ for q_, p_ in text06(frames(bytes(tx))))
    check("app: Bluetooth (build 135): a reply goes ahead of a waiting status line; no room for another status line "
          "while one waits", pr_.find(b"ok reply") >= 0 and pr_.find(b"ok reply") < pr_.find(b"t=9.0")
          and room0 > 0 and room1 == 0 and call("ble_room") > 0, f"{pr_.find(b'ok reply')} {pr_.find(b't=9.0')} "
          f"{room0} {room1}")
    drain(); ble_all(3000); drain()
    # v50b: sync: 09 -> 0A <the next seq>, after what is already queued
    ble_feed(os_frame(9, b"")); tx.clear(); ble_all(3000)
    sy = [(t_, p_) for h_, t_, p_ in frames(bytes(tx))]
    check("app: Bluetooth tunnel (v50b): 09 is answered 0A <the next seq> (then flags: 01 0B taken, 02 0C taken, "
          "04 control messages checked, 08 frames confirmed; build 136: then the check byte)",
          sy == [(0x0A, ckp(0x0A, [rd(sym["h_top"]) & 127, 0x0F]))], f"{sy} {rd(sym['h_top'])}")
    # build 135: a sync drops what wasn't sent yet (for the host before it): the answer's seq is the next new frame
    mu.mem_write(LN2, b"old reply\r\n\0")
    for i in range(30): call("ble_text", LN2)               # (not drained: some framed, the rest queued)
    ble_feed(os_frame(9, b"")); tx.clear(); ble_all(3000)
    sy2 = [(t_, p_) for h_, t_, p_ in frames(bytes(tx)) if t_ == 0x0A]
    mu.mem_write(LN2, b"new reply\r\n\0"); call("ble_text", LN2); drain()
    fs_ = frames(bytes(tx)); ia_ = [i for i, f_ in enumerate(fs_) if f_[1] == 0x0A]
    # (frames before the answer were already on their way: the host drops them as older than the sync)
    after_ = text06(fs_[ia_[0] + 1:] if ia_ else [])
    check("app: Bluetooth tunnel (build 135): a sync drops the text not sent yet; the next frame is the answer's seq",
          len(sy2) == 1 and [p_ for q_, p_ in after_ if b"old reply" in p_] == []
          and after_ and after_[0] == (sy2[0][1][0], b"new reply\r\n"), f"{sy2} {after_[:3]}")
    # build 135: 0C <seq> <packed> <a> <b>: checked, numbered host bytes, answered 0D <seq>; damaged: dropped, no
    # answer; again (its 0D lost): answered again, not taken twice; ahead of the next: dropped, no answer
    def f0c(seq, data, bad=False):
        body = bytes([seq]) + pack7(data); a_, b_ = fl127(body)
        return os_frame(0x0C, body + bytes([a_, (b_ + bad) % 127]))
    def host_in(fr_b):
        ble_feed(fr_b); tx.clear(); ble_all(3000)
        acks = [p_ for h_, t_, p_ in frames(bytes(tx)) if t_ == 0x0D]
        got_ = b""
        while call("ble_read_line", LN, 96): got_ += bytes(mu.mem_read(LN, 96)).split(b"\0")[0] + b"|"
        return acks, got_
    c_bad = host_in(f0c(0, b"bad\n", bad=True))
    c_ok = host_in(f0c(0, b"line one\n"))
    c_dup = host_in(f0c(0, b"line one\n"))
    c_ahead = host_in(f0c(2, b"line three\n"))
    c_next = host_in(f0c(1, b"line two\n"))
    check("app: Bluetooth tunnel (build 135): 0C frames: taken once, in order, answered 0D; damaged or ahead: dropped "
          "unanswered; again: answered again, not taken twice",
          c_bad == ([], b"") and c_ok == ([ckp(0x0D, [0])], b"line one|") and c_dup == ([ckp(0x0D, [0])], b"")
          and c_ahead == ([], b"") and c_next == ([ckp(0x0D, [1])], b"line two|") and rd(sym["ble_st"] + 36) >= 1
          and rd(sym["ble_st"] + 40) >= 1, f"{c_bad} {c_ok} {c_dup} {c_ahead} {c_next}")
    # build 133: 0B <seq>: that frame again, alone (07: it and everything after); not made yet: nothing; gone: 08
    for i in range(6):
        mu.mem_write(LN2, b"one %d\r\n\0" % i); tx.clear(); call("ble_text", LN2); drain()
    top = rd(sym["h_top"])
    ble_feed(os_frame(11, bytes([(top - 4) & 127]))); tx.clear(); ble_all(3000)
    one_ = text06(frames(bytes(tx)))
    ble_feed(os_frame(11, bytes([top & 127]))); tx.clear(); ble_all(3000)
    none_ = frames(bytes(tx))
    ble_feed(os_frame(11, bytes([(top - 120) & 127]))); tx.clear(); ble_all(3000)
    gone_ = [(t_, p_) for h_, t_, p_ in frames(bytes(tx)) if t_ == 8]
    drain(); ble_all(3000); drain()
    check("app: Bluetooth tunnel (build 133): 0B sends just that frame again; one not made yet: nothing; one gone: 08 "
          "<the oldest kept>", one_ == [((top - 4) & 127, b"one 2\r\n")] and none_ == []
          and gone_ == [(8, ckp(8, [(top - 110) & 127]))], f"{top} {one_} {none_} {gone_}")
    # build 137: a sync while a whole line is going out at the real pace (a few bytes at a time): the answer whole
    def trickle(nbytes):                                    # the interrupt sends nbytes; the main loop feeds frames
        for _ in range(nbytes // 16):
            wr(sym["tx_allow"], 16); wr(U5 + 0x18, rd(U5 + 0x18) | 1 << 23); call("LPUART5_IRQHandler")
            call("hist_feed")
    bigs = lambda t_: b"t=%d.0 " % t_ + b" ".join(b"k%03d=%d" % (i, i) for i in range(300)) + b"\r\n"
    wr(sym["ble_fresh"], 1)
    mu.mem_write(SLB, bigs(50) + b"\0"); tx.clear(); call("ble_status", SLB, 50000); trickle(800)
    ble_feed(os_frame(9, b"")); call("ble_midi", PKB, 50001); trickle(64)
    mu.mem_write(SLB, bigs(51) + b"\0"); call("ble_status", SLB, 51000); trickle(800); drain()
    fs7 = frames(bytes(tx)); i7 = [i for i, f_ in enumerate(fs7) if f_[1] == 0x0A]
    raw7 = bytes(tx); k7 = raw7.find(bytes([0xF0, 0x7D, 0x4F, 0x53, 0x0A]))
    ans7 = raw7[k7:k7 + 9] if k7 >= 0 else b""
    after7 = b"".join(p_ for q_, p_ in text06(fs7[i7[0] + 1:])) if i7 else b""
    check("app: Bluetooth tunnel (build 137): a sync while a whole line goes out a few bytes at a time: the answer "
          "whole (9 bytes, its check right), and the new whole line after it",
          len(i7) == 1 and len(ans7) == 9 and ans7[8] == 0xF7 and ans7[7] == fl127(ans7[4:7])[1]
          and after7.startswith(b"t=51.0 full=1 k000=0"), f"{i7} {ans7.hex(' ')} {after7[:40]}")
    # build 137: 09 01: the host confirms frames (0E <the next seq it expects>); at most 6 go out unconfirmed; none
    # confirmed for 1 s: 6 more; a plain 09 (a host that doesn't confirm): all, as before
    ble_feed(os_frame(9, b"\x01")); tx.clear(); ble_all(60000)
    sw = [p_ for h_, t_, p_ in frames(bytes(tx)) if t_ == 0x0A]
    s0 = sw[0][0] if sw else 0
    tx.clear()
    for i in range(20):
        mu.mem_write(LN2, b"w%02d " % i + b"x" * 54 + b"\r\n\0"); call("ble_text", LN2)
    drain(); w1 = [q_ for q_, p_ in text06(frames(bytes(tx)))]
    ble_feed(os_frame(14, bytes([(s0 + 3) & 127]))); tx.clear(); ble_all(60100); drain()
    w2 = [q_ for q_, p_ in text06(frames(bytes(tx)))]
    ble_feed(os_frame(14, bytes([(s0 + 1) & 127]))); tx.clear(); ble_all(60200); drain()   # (back: ignored)
    w3 = [q_ for q_, p_ in text06(frames(bytes(tx)))]
    late0 = rd(sym["ble_st"] + 44)
    tx.clear(); ble_all(61200); drain()
    w4 = [q_ for q_, p_ in text06(frames(bytes(tx)))]
    late1 = rd(sym["ble_st"] + 44)
    ble_feed(os_frame(9, b"")); tx.clear(); ble_all(61300)
    for i in range(10):
        mu.mem_write(LN2, b"v%02d " % i + b"x" * 54 + b"\r\n\0"); call("ble_text", LN2)
    drain(); w5 = [q_ for q_, p_ in text06(frames(bytes(tx)))]
    rng = lambda a_, n_: [(s0 + a_ + k) & 127 for k in range(n_)]
    check("app: Bluetooth tunnel (build 137): a host that confirms (09 01): 6 frames out unconfirmed, 0E lets more go, "
          "an older 0E changes nothing, none for 1 s: 6 more (counted); a plain 09: no limit",
          sw and sw[0][1] == 0x0F and w1 == rng(0, 6) and w2 == rng(6, 3) and w3 == [] and w4 == rng(9, 6)
          and late1 == late0 + 1 and len(w5) == 10, f"{sw} {w1} {w2} {w3} {w4} {late0} {late1} {len(w5)}")
    check("app: Bluetooth tunnel: binary bytes (all 256 values) come through whole; a credit when 256 are taken",
          got_raw == blob and len(cr) == 1 and cr[0][0] | cr[0][1] << 7 | cr[0][2] << 14 == 256
          and cr[0] == ckp(5, cr[0][:3]),
          f"{n_raw} {got_raw == blob} {cr}")
    mo2 = []
    hk = [stub("usb_midi_write", lambda uc: mo2.append(1)), stub("usb_write")]
    g0 = getf("gate"); call("ctl_feed"); drain(); wf(sym["s_midi_ch"], 0.0); tx.clear()
    setf("gate", 0.0 if g0 > 0.5 else 1.0); call("ctl_feed"); drain(); sent = list(tx)
    ble_feed(b"\xf5\xf4+IND=BLEDISCONNECTED\r\n"); ble_all(3100); s3 = call("ble_state")
    tx.clear(); setf("gate", g0); call("ctl_feed"); drain(); sent2 = list(tx)
    check("app: Bluetooth: the pedal's changes go out while linked (Gate: CC 80), not after +IND=BLEDISCONNECTED",
          sent == [0xB0, 80, 0 if g0 > 0.5 else 127] and s3 == 2 and sent2 == [], f"{sent} {s3} {sent2}")
    LG = BUF2 + 0x300
    n_lg = call("ble_log", LG, 400); lg_s = bytes(mu.mem_read(LG, 120)).split(b"\0")[0].decode()
    check("app: Bluetooth: 'ble log' has the module's lines, oldest first", n_lg == len(lg_s) and
          lg_s == "+IND=BLECONNECTED | OK=MIDI | +IND=BLEDISCONNECTED", repr(lg_s))
    check("app: Bluetooth tunnel: closed on +IND=BLEDISCONNECTED", call("ble_host") == 0)
    ble_feed(bytes([0xB0, 80, 0])); pin.clear(); call("ble_power", 0, 3200); got_off = ble_all(3200)
    s4 = call("ble_state")
    check("app: Bluetooth off: the module off, what comes is dropped", s4 == 0 and got_off == [] and pin == [0],
          f"{s4} {got_off} {pin}")
    tx.clear(); call("ble_power", 1, 5000)                  # v48b: a device (one paired) connects during the set-up
    ble_feed(b"\xf5\xf4+IND=BLECONNECTED\r\n"); ble_all(5050); s5 = call("ble_state")
    for t_ in (5400, 5500, 5900, 6000, 6100, 6200): ble_all(t_)
    s6 = call("ble_state")
    check("app: Bluetooth (v48b): a device connecting during the set-up doesn't cut it short (all of it sent, then "
          "linked)", s5 == 1 and bytes(tx) == want and s6 == 3, f"{s5} {bytes(tx)} {s6}")
    call("ble_power", 0, 6300)
    for h in hk + [htx, hpin]:
        mu.hook_del(h)

    # 8l. v58: the free chain (chain.h): a preset's chain is fixed (the eight, each on / off) or free (up to 12 blocks in
    # any order: one gate, amp and cab; up to 3 OD/FX, EQ, Mod, Delay; 2 Reverb); add / remove / convert; the copies'
    # keys (delay2, delay2_type, delay2_k0 ...) in presets; Home's Add tile; a block button steps through its copies
    wf(sym["s_wah_fixed"], 0.0)                         # (v60e: the eight, as before; the Wah: 8h)
    hk = [stub("usb_write", grab_write)]
    def reply(c_):
        out.clear(); cmd(c_); return "".join(out).strip()
    um = lambda: bytes(mu.mem_read(sym["msg"], 48)).split(b"\0")[0].decode()
    s32 = lambda v_: (v_ & 0xFFFFFFFF) - (1 << 32) if v_ & 0x80000000 else v_ & 0xFFFFFFFF
    EIGHT = "gate,drive,amp,cab,eq,mod,delay,rev"
    # v63: 'version' reports firmware/version.mk's VERSION and BUILD (and the model); the vector table carries them too
    vmk = (Path(__file__).resolve().parent.parent / "firmware/version.mk").read_text()
    vv, vb = (re.search(r"^%s\s*=\s*(\S+)" % k_, vmk, re.M).group(1) for k_ in ("VERSION", "BUILD"))
    vr = reply("version")
    vmaj, vmin, vpat = (int(x_) for x_ in vv.split("."))
    check("app (v63): 'version' = version.mk's VERSION and BUILD; vector words 10 / 13 hold them",
          re.fullmatch(r"ok version %s build %s model=\d" % (re.escape(vv), vb), vr) is not None
          and rd(40) == vmaj << 16 | vmin << 8 | vpat and rd(52) == int(vb), f"{vr!r} {rd(40):#x} {rd(52)}")
    # build 94: 'crashtest hang' replies, then stops the main loop (here: the emulation stops at its reply); a wrong
    # or missing word is an error (build 93 never saw the word after the space)
    ct_bad = [reply("crashtest"), reply("crashtest boom")]
    ct_pc = {"last": 0, "loop": 0}
    def ct_spin(uc, a_, sz_, d_):                      # (the main loop stopped: one instruction branching to itself)
        if a_ == ct_pc["last"]:
            ct_pc["loop"] = 1; uc.reg_write(UC_ARM_REG_PC, STOP | 1); uc.emu_stop()   # (as if it returned)
        ct_pc["last"] = a_
    a_c = sym["command"] & ~1
    hk_ct = mu.hook_add(UC_HOOK_CODE, ct_spin, begin=a_c, end=a_c + 0x4000)
    mu.ctl_remove_cache(a_c, a_c + 0x4000)
    ct_hang = reply("crashtest hang")
    mu.hook_del(hk_ct)
    check("app (build 94): 'crashtest hang' is recognised (it replies, then the main loop stops); others are errors",
          ct_bad == ["err crashtest hang|fault"] * 2 and ct_hang == "ok crashtest hang" and ct_pc["loop"],
          f"{ct_bad} {ct_hang!r} {ct_pc}")
    # v64: screen mirroring: 'fbsum' = 30 FNV-1a checksums of the 8-line bands, 'fb 3 2' = bands 3..4 as base64 RGB565
    import base64
    FBA = 0x80000000
    saved_fb = bytes(mu.mem_read(FBA, 320 * 240 * 2))
    pat = bytes((i * 7 + 13) & 0xFF for i in range(2 * 8 * 320 * 2))
    mu.mem_write(FBA + 3 * 8 * 320 * 2, pat)
    def fnv(b_):
        h_ = 2166136261
        for i_ in range(0, len(b_), 4):
            h_ = ((h_ ^ struct.unpack_from("<I", b_, i_)[0]) * 16777619) & 0xFFFFFFFF
        return h_
    fd_ = [reply("fbsum"), reply("fb 3 2")]                  # (v64b: off by default: Settings > USB > Screen sharing)
    reply("screen_share 1")
    fbm_ = bytes(mu.mem_read(FBA, 320 * 240 * 2))
    want = "fbsum " + " ".join(f"{fnv(fbm_[k_ * 5120:(k_ + 1) * 5120]):08x}" for k_ in range(30))
    fs = reply("fbsum")
    fr = reply("fb 3 2").split()
    fe = [reply("fb 29 2"), reply("fb -1 1"), reply("fb 0 0")]
    check("app (v64): 'fbsum' = the bands' checksums; 'fb 3 2' = bands 3-4's pixels exactly; bad ranges refused",
          fs == want and fr[:3] == ["fb", "3", "2"] and len(fr) == 4 and base64.b64decode(fr[3]) == pat
          and all(e_.startswith("err fb") for e_ in fe), f"{fs[:40]!r} {fr[:3]} {fe}")
    check("app (v64b): screen sharing is off by default: 'fbsum disabled', 'fb' refused",
          fd_ == ["fbsum disabled", "err fb: Screen sharing is off"], f"{fd_}")
    reply("screen_share 0")
    mu.mem_write(FBA, saved_fb)
    # v66: read-only flash for the Manager's installer: 'flashread <offset> <length>' (base64, streamed in 2048-character
    # pieces), 'flashcrc <offset> <length>' (CRC-32); through the flash driver; nothing changes in flash
    import zlib
    before_ = bytes(flash)
    fr_ = reply("flashread 4097 5000").split()
    fx_ = reply("flashread 16777000 216").split()
    fc_ = reply("flashcrc 70000 300001")
    fe_ = [reply(c_) for c_ in ("flashread 16777000 217", "flashread 0 0", "flashread 0 65537", "flashread -5 10",
                                "flashcrc 0 1048577", "flashread 16777216 1", "flashcrc 4294967295 1")]
    check("app (v66): 'flashread' = the flash's bytes exactly (to its last byte); 'flashcrc' = zlib's CRC-32; "
          "bad ranges refused; flash unchanged",
          fr_[:3] == ["flashread", "4097", "5000"] and base64.b64decode("".join(fr_[3:])) == before_[4097:9097]
          and base64.b64decode("".join(fx_[3:])) == before_[16777000:]
          and fc_ == f"flashcrc 70000 300001 {zlib.crc32(before_[70000:370001]):08x}"
          and all(e_.startswith("err flash") for e_ in fe_) and bytes(flash) == before_,
          f"{fr_[:3]} {fc_!r} {fe_}")
    # v67: 'datawrite <offset> <len> <crc32>' + raw bytes puts back the pedal's data: only inside the data areas,
    # 4 KB aligned, <= 16 KB; every differing sector erased, programmed, read back; unchanged ones left alone; a bad
    # CRC writes nothing; afterwards the settings aren't saved (data_restored) until a restart
    upa = sym["up"]                                   # struct { int active; u32 len, got, crc, last_ms; int ble; u32 dw; }
    def datawrite(off_, data_, crc_=None):
        r_ = reply(f"datawrite {off_} {len(data_)} {zlib.crc32(data_) if crc_ is None else crc_}")
        if r_ != "ready":
            return r_
        mu.mem_write(sym["rx_buf"], data_); wr(upa + 8, len(data_))
        e_ = call("accept_datawrite"); wr(upa, 0)
        return bytes(mu.mem_read(e_, 40)).split(b"\0")[0].decode() if e_ else "ok"
    wr(sym["data_restored"], 0)
    blk = bytes((i * 13 + 5) & 0xFF for i in range(0x4000))
    tail = bytes((i * 7 + 1) & 0xFF for i in range(0x2000))
    st["ops"].clear()
    d1 = datawrite(0x200000, blk)
    dr0 = rd(sym["data_restored"])                     # (not the settings sector: no restart needed)
    d2 = datawrite(0xF59000 - 0x1000, tail)
    w1 = len(st["ops"]); dr = rd(sym["data_restored"])
    st["ops"].clear(); d3 = datawrite(0x200000, blk); same = not st["ops"]
    before_ = bytes(flash)
    d4 = datawrite(0x204000, blk, zlib.crc32(blk) ^ 1)
    refused = [datawrite(o_, (blk * 2)[:n_]) for o_, n_ in ((0x40000, 0x1000), (0x180000, 0x1000), (0x20000, 0x1000), (0x0, 0x1000),
                                                       (0x200800, 0x1000), (0x200000, 0x5000), (0x68F000, 0x2000))]
    check("app (v67): 'datawrite' puts data back in both data areas (verified), skips unchanged sectors, refuses a bad "
          "CRC and anything outside the data areas; settings stop saving afterwards",
          [d1, d2, d3] == ["ok"] * 3 and bytes(flash[0x200000:0x204000]) == blk and bytes(flash[0xF58000:0xF5A000]) == tail
          and w1 > 0 and dr0 == 0 and dr == 1 and same and d4 == "err datawrite crc" and bytes(flash) == before_
          and all(x_ == "err datawrite range" for x_ in refused), f"{d1} {d2} {d3} {d4} {refused} {dr}")
    wr(sym["data_restored"], 0)
    # build 140: a loop sent over USB (loopload <samples>, loopwrite <sample> <bytes> <crc> + the bytes, loopload done:
    # the loop, stopped), read back as it plays (loopread <sample> <count>: base64)
    smp = struct.pack("<20000h", *[(i_ * 37) % 20000 - 10000 for i_ in range(20000)])
    l0 = reply("loopload 20000"); lws = []
    for at_ in range(0, len(smp), 16384):
        ch_ = smp[at_:at_ + 16384]
        r_ = reply(f"loopwrite {at_ // 2} {len(ch_)} {zlib.crc32(ch_)}")
        if r_ != "ready":
            lws.append(r_); continue
        mu.mem_write(sym["rx_buf"], ch_); wr(upa + 8, len(ch_))
        e_ = call("accept_loopwrite"); wr(upa, 0)
        lws.append(bytes(mu.mem_read(e_, 40)).split(b"\0")[0].decode())
    l1 = reply("loopload done"); lst_ = (rd(sym["LP"] + 20), rd(sym["LP"] + 12))
    rb_ = reply("loopread 100 2000").replace("\r\n", "")
    back = base64.b64decode(rb_.split(" ", 3)[3]) if rb_.startswith("loopread 100 2000 ") else b""
    bad_ = (reply("loopread 19999 2"), reply("loopwrite 0 2 0"))
    ll_ = reply("loopread")
    check("app (build 140): a loop sent over USB in pieces becomes the loop (stopped); 'loopread' gives it back; reads "
          "past its end, writes without a loopload: refused",
          l0 == "ok loopload 20000" and lws == ["ok loopwrite"] * 3 and l1 == "ok loopload done" and lst_ == (4, 20000)
          and back == smp[200:4200] and all(x_.startswith("err loop") for x_ in bad_) and ll_ == "looplen 20000 6516736 stop",
          f"{l0} {lws} {l1} {lst_} {len(back)} {bad_} {ll_}")
    # v69: long flash work counts as progress for the hang watch (flash_beat), and a hang / fault record never uses
    # the flash while the interrupted code is inside the flash driver (flash_busy): its commands would mix with those
    # in progress (a 1 MB flashcrc tripped the watch and corrupted its own read, 2026-12-10)
    fb0 = rd(sym["flash_beat"]); call("flash_read", 0x200000, BUF, 4096); fb1 = rd(sym["flash_beat"])
    busy0 = rd(sym["flash_busy"])
    wr(sym["flash_busy"], 1); st["ops"].clear()
    mu.mem_write(BUF2, bytes(64))                                  # (an exception frame: thread mode)
    call("crash_fill", BUF, 1, BUF2, 0); cb = rd(BUF + 27 * 4)     # (crash_rec: code_bad is word 27)
    call("crash_save", BUF); quiet = not st["ops"]
    wr(sym["flash_busy"], 0)
    call("crash_save", BUF); saved = [o_[:2] for o_ in st["ops"]][:1]
    call("flash_erase_4k", 0xF5A000)
    check("app (v69): flash reads count as progress for the hang watch; a record made while the flash is in use reads "
          "and writes nothing (code 'not checked'), and is saved as before when it isn't",
          fb1 - fb0 == 32 and busy0 == 0 and cb == 0xFFFFFFFF and quiet and saved == [("erase", 0xF5A000)],
          f"{fb1 - fb0} {busy0} {cb:#x} {quiet} {saved}")
    reply("chain fixed"); reply("chain " + EIGHT)
    for k_ in EIGHT.split(","): setf(k_, 1)
    setf("mod", 0); setf("delay", 0)
    c0 = reply("chain"); c1 = reply("chain free")
    check("app (v58): 'chain free' converts: the blocks that were on stay, in order (Mod, Delay off: out)",
          c0 == "chain fixed " + EIGHT and c1 == "chain free gate,drive,amp,cab,eq,rev" and getf("chain_free") == 1
          and getf("pos_mod") == -1 and getf("pos_delay") == -1, f"{c0!r} {c1!r}")
    ad = [s32(call("chain_add", 6, 0)) for _ in range(4)]; m4 = um()
    a5 = s32(call("chain_add", 2, 0)); m5 = um(); a6 = s32(call("chain_add", 2, 0)); m6_ = um(); call("chain_remove", 19)
    check("app (v58): add Delay x4: Delay, Delay 2, Delay 3 (on, at the end), then '3 already'; build 139: a second "
          "Amp (Amp 2), a third: refused",
          ad == [6, 14, 15, -1] and "3 already" in m4 and a5 == 19 and "Amp 2 added" in m5 and a6 == -1 and "2 already" in m6_
          and getf("delay") == 1 and getf("delay2") == 1 and getf("delay3") == 1
          and reply("chain") == "chain free gate,drive,amp,cab,eq,rev,delay,delay2,delay3", f"{ad} {m4!r} {a5} {m5!r} {a6} {m6_!r}")
    more = [s32(call("chain_add", k_, 0)) for k_ in (1, 1, 4, 5)]; m6 = um()
    c12 = reply("chain")
    check("app (v58): 12 blocks at most: 'The chain is full'", more == [8, 9, 10, -1] and "full" in m6
          and len(c12.split(" ")[2].split(",")) == 12, f"{more} {m6!r} {c12!r}")
    r_ = [reply("chain amp,amp"), reply("chain fuzz"), reply("chain " + ",".join(["gate", "drive", "drive2", "drive3", "amp", "cab", "eq",
          "eq2", "eq3", "mod", "mod2", "mod3", "rev"]))]
    check("app (v58): repeated / unknown / 13 blocks: 'err', nothing changes", all(x_.startswith("err chain") for x_ in r_)
          and reply("chain") == c12, f"{r_}")
    r1 = reply("chain delay3,gate,amp,rev2")
    check("app (v58): 'chain delay3,gate,amp,rev2' sets the list; the rest leave (pos -1)",
          r1 == "ok chain free delay3,gate,amp,rev2" and getf("pos_drive") == -1 and getf("pos_delay3") == 0
          and getf("pos_rev2") == 3 and rd(sym["chain_len"]) & 0xFF == 4, r1)
    call("chain_remove", 15); rm = um()
    check("app (v58): remove Delay 3", reply("chain") == "chain free gate,amp,rev2" and "removed" in rm, rm)
    # build 115 (#48): Stomp jobs for the copies, after the Looper's (FS_X0 = 19): OD/FX 2, OD/FX 3, EQ 2, 3, Mod 2, 3,
    # Delay 2, 3, Reverb 2, Wah. A job means the block Home names so: "OD/FX 2" is the chain's second OD/FX
    FX0 = 5 + 8 + 4 + 2
    tg = lambda j_: s32(call("fs_target", j_))
    reply("chain gate,drive,drive2,drive3,amp,cab")
    t1 = (tg(3), tg(FX0), tg(FX0 + 1), tg(FX0 + 9), tg(FX0 + 8))
    reply("chain gate,drive2,drive3,amp")                  # (no OD/FX 1 in it: drive2 is "OD/FX 1", drive3 "OD/FX 2")
    t2 = (tg(3), tg(FX0), tg(FX0 + 1))
    sv_ = {k_: rf(sym[k_]) for k_ in ("s_fs_mode", "s_fs_l", "s_fs_lights")}
    wf(sym["s_fs_mode"], 2.0); wf(sym["s_fs_l"], float(FX0)); wf(sym["s_fs_lights"], 1.0); setf("drive3", 0)
    call("fs_action", 0); on1, lit1, m1 = getf("drive3"), call("fs_lit", 0, 0), um()
    call("fs_action", 0); on2, lit2 = getf("drive3"), call("fs_lit", 0, 0)
    wf(sym["s_fs_l"], float(FX0 + 4)); m0 = getf("mod2")    # (build 116: Mod 2 isn't in the chain: said, not switched)
    call("fs_action", 0); m3, mm = getf("mod2"), um()
    for k_, v_ in sv_.items(): wf(sym[k_], v_)
    check("app (build 115, #48): Stomp jobs for the copies by Home's names: OD/FX 2 / 3 the chain's second / third; "
          "with OD/FX 1 out, OD/FX is the first in the chain; a footswitch switches the copy, its light follows; Wah; "
          "a block not in the chain: said, nothing switched (build 116)",
          t1 == (1, 8, 9, 17, 16) and t2 == (8, 9, -1) and on1 == 1 and lit1 == 1 and "OD/FX 2 on" in m1
          and on2 == 0 and lit2 == 0 and m3 == m0 and "not in this chain" in mm,
          f"{t1} {t2} {on1} {lit1} {m1!r} {on2} {lit2} {m0} {m3} {mm!r}")
    # build 117 (#57): Per Preset (FS_PP = 29), the right footswitch's default: hold it to map, Select option (a block
    # page's row or On / Off card), Select 1st, Select 2nd (each a tap); a press then flips; stored in the preset
    FPP = FX0 + 10
    ms_ = lambda: rd(sym["main_ms"])
    sy_ = next(x for x in elf.get_section_by_name(".symtab").iter_symbols() if x.name == "s_fs_r")
    sc_ = elf.get_section(sy_["st_shndx"]); o_ = sy_["st_value"] - sc_["sh_addr"]
    fdef = struct.unpack("<f", sc_.data()[o_:o_ + 4])[0]                  # (its power-on value: the default)
    sv_ = {k_: rf(sym[k_]) for k_ in ("s_fs_mode", "s_fs_r", "s_fs_lights")}
    wf(sym["s_fs_mode"], 2.0); wf(sym["s_fs_r"], float(FPP)); wf(sym["s_fs_lights"], 1.0)
    reply("chain gate,amp,delay"); setf("delay", 0)
    reply("preset_save 12 Plain"); reply("preset_save 13 Map"); call("preset_settled")
    hold = lambda sd_: call("fs_input", 0, 0, 0, 0, 1 << sd_, ms_() + 5000)
    bar = lambda: (call("prefs_apply"), [bytes(mu.mem_read(rd(sym["PF"] + 28 + 4 * s_), 40)).split(b"\0")[0].decode()
                   if rd(sym["PF"] + 28 + 4 * s_) else "" for s_ in (0, 1)])[1]
    b0 = bar(); call("fs_action", 1); u0, d0 = um(), getf("delay")       # never mapped: "Hold to map", a press: nothing
    hold(1); u1, b1 = um(), bar()
    pf9 = bytes(mu.mem_read(sym["PF"] + 9, 1)); mu.mem_write(sym["PF"] + 9, b"\0")
    call("ui_block_button", 6, 0); pg = ustr()                            # (Delay's page, its On / Off card)
    call("fs_action", 1); u2, b2 = um(), bar()
    setf("delay", 0); call("fs_action", 1); u3 = um()
    call("fs_action", 1); u4 = um()                                        # (the same value: not a 2nd)
    setf("delay", 1); call("fs_action", 1); u5, b5 = um(), bar()
    ed1 = call("p_edited")
    call("fs_action", 1); f1, l1 = getf("delay"), call("fs_lit", 1, 0)    # flips: 1 -> 0 (the 1st), unlit
    call("fs_action", 1); f2, l2 = getf("delay"), call("fs_lit", 1, 0)    # 0 -> 1 (the 2nd), lit
    call("fs_action", 1); hold(1); f3, u6 = getf("delay"), um()            # a hold: its press's flip undone, then mapping
    call("fs_action", 1); hold(1); u7 = um(); call("fs_action", 1); f4 = getf("delay")   # held while mapping: cancelled
    call("ui_input", 0, 0, 1); mu.mem_write(sym["PF"] + 9, pf9)
    reply("preset_save 13 Map"); ed2 = call("p_edited")
    reply("preset 12"); call("preset_settled"); b6 = bar(); call("fs_action", 1); u8 = um()
    reply("preset 13"); call("preset_settled"); setf("delay", 0); call("fs_action", 1); f5, b7 = getf("delay"), bar()
    keys13 = bytes(flash[PBASE + 12 * 0x1000:PBASE + 13 * 0x1000])
    # build 118: while it says Select option, a block switched on / off is mapped at once (Off 1st, On 2nd); a hold
    # undoing its press's flip of a mapped block is not that
    call("ctl_feed"); call("fs_action", 1); call("ctl_feed"); hold(1); call("ctl_feed"); u9, st9 = um(), rd(sym["fsm_step"])
    a0 = getf("amp"); setf("amp", 1 - a0); call("ctl_feed"); u10, st10 = um(), rd(sym["fsm_step"])
    setf("amp", 1); call("fs_action", 1); a1 = getf("amp"); call("fs_action", 1); a2 = getf("amp")
    # build 119: a view row maps the setting it shows: Delay's Type row -> delay_type; the Amp's Model row -> amp_model
    pf9b = bytes(mu.mem_read(sym["PF"] + 9, 1)); mu.mem_write(sym["PF"] + 9, b"\0")
    call("ui_block_button", 6, 0); call("ui_input", 1, 0, 0); sl = ustr()
    call("fs_action", 1); hold(1); call("ctl_feed")
    call("fs_action", 1); u11 = um()
    setf("delay_type", 0); call("tv_poll"); call("fs_action", 1)
    setf("delay_type", 2); call("tv_poll"); call("fs_action", 1); u12 = um()
    call("fs_action", 1); dt1 = getf("delay_type"); call("tv_poll"); b12 = bar()
    call("fs_action", 1); dt2 = getf("delay_type"); call("tv_poll"); b13 = bar()
    call("ui_input", 0, 0, 1); call("ui_block_button", 2, 0); call("ui_input", 1, 0, 0); sl2 = ustr()
    call("fs_action", 1); hold(1); call("ctl_feed"); call("fs_action", 1); u13 = um()
    call("fs_action", 1); hold(1); call("ui_input", 0, 0, 1); mu.mem_write(sym["PF"] + 9, pf9b)
    for k_, v_ in sv_.items(): wf(sym[k_], v_)
    check("app (build 117, #57): Per Preset is the right footswitch's default; never mapped: 'Hold to map', a press does "
          "nothing; hold: Select option, 1st, 2nd (a 2nd the same as the 1st: refused); mapped: the preset edited; a press "
          "flips, lit on the 2nd; a hold undoes its press's flip and maps again, held again: cancelled; saved with the "
          "preset (the right footswitch's '{' / '}' keys), not in another preset; build 118: a block switched while it "
          "says Select option is mapped at once (not by a hold's undo); build 119: a Type row maps the type, the Amp's "
          "Model row the model",
          fdef == FPP and b0[1] == "Hold to map" and "Hold to map" in u0 and d0 == 0 and "Select option" in u1
          and b1[1] == "Select option" and pg.startswith("Delay") and "Select 1st" in u2 and b2[1] == "Select 1st"
          and "Select 2nd" in u3 and "2nd value" in u4 and "Mapped" in u5 and b5[1].startswith("Delay") and ed1 == 1
          and (f1, l1, f2, l2) == (0, 0, 1, 1) and f3 == 1 and "Select option" in u6 and "cancelled" in u7 and f4 == 0
          and ed2 == 0 and b6[1] == "Hold to map" and "Hold to map" in u8 and f5 == 1 and b7[1].startswith("Delay")
          and b"{delay\0" in keys13 and b"}delay\0" in keys13
          and "Select option" in u9 and st9 == 1 and u10 == "Mapped: Amp" and st10 == 0 and (a1, a2) == (0, 1)
          and sl.endswith(":1") and "Select 1st" in u11 and u12 == "Mapped: Delay Type" and (dt1, dt2) == (0, 2)
          and b12[1] == "Delay Type" and b13[1] == "Delay Type" and sl2.endswith(":1") and "Select 1st" in u13,
          f"{fdef} {b0} {u0!r} {d0} {u1!r} {b1} {pg} {u2!r} {b2} {u3!r} {u4!r} {u5!r} {b5} {ed1} {(f1, l1, f2, l2)} {f3} "
          f"{u6!r} {u7!r} {f4} {ed2} {b6} {u8!r} {f5} {b7} {u9!r} {st9} {u10!r} {st10} {(a1, a2)} {sl} {u11!r} {u12!r} {(dt1, dt2)} {b12} {b13} {sl2} {u13!r}")
    # build 120: USB fsmap: list, set, clear (the loaded preset's; an edit of it)
    reply("preset 13"); call("preset_settled")
    q0 = reply("fsmap"); q1 = reply("fsmap set l delay_mix 0.2 0.6"); q2 = reply("fsmap"); ed3 = call("p_edited")
    q3 = reply("fsmap set l nonsense 0 1"); fs1 = call("fsm_sum")
    q4 = reply("fsmap clear l"); q5 = reply("fsmap"); q6 = reply("fsmap set x delay_mix 0 1")
    fs2 = call("fsm_sum")
    check("app (build 120): USB 'fsmap' lists the preset's Per Preset footswitches; 'fsmap set' maps one (the preset "
          "edited), an unknown key refused; 'fsmap clear' clears it",
          q0 == "fsmap l=- r=delay,0.000,1.000" and q1 == "ok fsmap set" and q2 == "fsmap l=delay_mix,0.200,0.600 r=delay,0.000,1.000"
          and ed3 == 1 and q3.startswith("err fsmap") and q4 == "ok fsmap clear" and q5 == q0 and q6.startswith("?")
          and fs1 != fs2,
          f"{q0!r} {q1!r} {q2!r} {ed3} {q3!r} {q4!r} {q5!r} {q6!r}")
    # build 139: the second Amp's model and the second Cab's IR, as the first's
    r1 = reply("fsmap set l amp2_model 0 1"); r2 = reply("fsmap set l cab2_ir 2 3"); r3 = reply("fsmap")
    reply("fsmap clear l")
    check("app (build 139): a Per Preset footswitch can flip the second Amp's model and the second Cab's IR",
          r1 == "ok fsmap set" and r2 == "ok fsmap set" and r3.startswith("fsmap l=cab2_ir,2.000,3.000"), f"{r1!r} {r2!r} {r3!r}")
    reply("chain gate,amp,rev2")
    # a copy's type: its knobs go to that type's defaults; presets keep the copies, their types and knobs
    call("chain_add", 6, 0); call("chain_add", 6, 0)                              # Delay, Delay 2
    call("chain_poll")
    setf("delay2_k0", 0.123); setf("delay2_type", 2); call("chain_poll"); k0t = getf("delay2_k0")
    setf("delay2_k1", 0.321); call("chain_poll"); k1 = getf("delay2_k1")
    check("app (v58): a copy's new type resets its knobs (to the type's defaults); an edit after stays",
          abs(k0t - 0.123) > 1e-4 and abs(k1 - 0.321) < 1e-6, f"{k0t} {k1}")
    saved = reply("chain")
    reply("preset_save 15 Free"); reply("chain clear"); e0 = reply("chain")
    reply("preset 15"); call("preset_settled"); call("chain_normalize")
    back = (reply("chain"), getf("delay2_type"), getf("delay2_k1"), getf("delay2"))
    check("app (v58): 'chain clear' empties it; a preset brings back its free chain, the copy's type and knobs",
          e0 == "chain free" and back == (saved, 2.0, f32(0.321)[0], 1.0), f"{e0!r} {saved!r} {back}")
    body = b"Old".ljust(24, b"\0") + b"drive".ljust(16, b"\0") + struct.pack("<f", 0.5)
    oimg = b"OSPR" + struct.pack("<II", 1, 1) + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF) + body
    o16 = PBASE + 15 * 0x1000
    flash[o16:o16 + 0x1000] = oimg + b"\xff" * (0x1000 - len(oimg))
    call("presets_scan"); reply("preset 16"); call("preset_settled"); call("chain_normalize")
    co = reply("chain")
    check("app (v58): an older preset (no chain keys) is fixed, the default order, no copies",
          co == "chain fixed " + EIGHT and getf("delay2") == 0 and getf("pos_delay2") == -1, co)
    # free -> fixed: the eight come back (those that weren't in it at the end, off); the copies go
    reply("chain free"); reply("chain rev,delay2,amp"); setf("rev", 1)
    cf = reply("chain fixed")
    check("app (v58): 'chain fixed': Reverb, Amp keep their places, the rest after them, off; Delay 2 gone",
          cf == "chain fixed rev,amp,gate,drive,cab,eq,mod,delay" and getf("gate") == 0 and getf("delay") == 0
          and getf("rev") == 1 and getf("pos_delay2") == -1, cf)
    # the UI: an empty free chain shows only the Add tile; Add > Delay adds it and selects it; the DEL button
    # steps through Delay, Delay 2
    reply("chain free"); reply("chain clear")
    pf9 = bytes(mu.mem_read(sym["PF"] + 9, 1)); mu.mem_write(sym["PF"] + 9, b"\0")   # (a press opens, not switches)
    call("ui_init", sym["ublk"], 17); call("ui_set_presets", sym["ui_p"]); call("ui_set_chain", sym["chain_pos"])
    mu.mem_write(sym["chain_seen"], struct.pack("<i", -1)); call("chain_poll")
    call("ui_input", 0, 0, 1); call("ui_input", 1, 0, 0); hs = ustr(); call("ui_input", 1, 0, 0); h0 = ustr()
    call("ui_input", 0, 1, 0); pk = ustr()
    call("ui_input", 6, 0, 0); call("ui_input", 0, 1, 0); call("chain_poll"); h1 = ustr()
    call("ui_input", 1, 0, 0); h2 = ustr()
    call("chain_add", 6, 0); call("chain_poll")
    call("ui_block_button", 6, 0); p1 = ustr(); call("ui_block_button", 6, 0); p2 = ustr(); call("ui_block_button", 6, 0); p3 = ustr()
    call("ui_block_button", 7, 0); nr = um(); call("ui_input", 0, 0, 1)
    check("app (v58): Home: an empty free chain has the Add tile; it opens the list; Delay is added and selected; "
          "the Delay button opens Delay 1, then Delay 2, then Delay 1 again; Reverb: not in the chain",
          hs == "home:scenes" and h0 == "home:add" and pk.startswith("pick:") and h1 == "home:6" and h2 == "home:add"
          and p1 == "Delay 1:0" and p2 == "Delay 2:0" and p3 == "Delay 1:0" and "not in the chain" in nr,
          f"{hs} {h0} {pk} {h1} {h2} {p1} {p2} {p3} {nr!r}")
    # the overload guard: a block switched on that would pass 92 % stays off, and says so; with it off, it goes on
    reply("chain delay,delay2"); mu.mem_write(sym["PF"] + 9, pf9); mu.mem_write(sym["ovl_pend"], bytes(8))
    mu.mem_write(sym["preset_cut"], bytes(4))   # (v59h: an earlier preset load left it set; the DSP clears it)
    setf("delay2", 0); call("ovl_guard", rd(sym["chain_len"]) & 0xFF)
    mu.mem_write(sym["ovl_load10"], struct.pack("<I", 915)); setf("delay2", 1)
    call("ovl_guard", rd(sym["chain_len"]) & 0xFF); g1 = getf("delay2"); call("chain_poll"); gm = um()
    mu.mem_write(sym["ovl_load10"], struct.pack("<I", 500)); setf("delay2", 1)
    call("ovl_guard", rd(sym["chain_len"]) & 0xFF); g2 = getf("delay2")
    setf("delay2", 0); call("ovl_guard", rd(sym["chain_len"]) & 0xFF)
    mu.mem_write(sym["ovl_load10"], struct.pack("<I", 915)); wf(sym["s_ovl_guard"], 0.0); setf("delay2", 1)
    call("ovl_guard", rd(sym["chain_len"]) & 0xFF); g3 = getf("delay2"); wf(sym["s_ovl_guard"], 1.0)
    mu.mem_write(sym["ovl_load10"], struct.pack("<I", 0))
    # build 101: Settings > Chain > Guard: limit (index 0: 80 %): at 80 % a block stays off, at 50 % it goes on; 92 % again
    wf(sym["s_ovl_lim"], 0.0); setf("delay2", 0); call("ovl_guard", rd(sym["chain_len"]) & 0xFF)
    mu.mem_write(sym["ovl_load10"], struct.pack("<I", 800)); setf("delay2", 1)
    call("ovl_guard", rd(sym["chain_len"]) & 0xFF); l80 = getf("delay2"); setf("delay2", 0); call("ovl_guard", rd(sym["chain_len"]) & 0xFF)
    mu.mem_write(sym["ovl_load10"], struct.pack("<I", 500)); setf("delay2", 1)
    call("ovl_guard", rd(sym["chain_len"]) & 0xFF); l50 = getf("delay2"); setf("delay2", 0); call("ovl_guard", rd(sym["chain_len"]) & 0xFF)
    wf(sym["s_ovl_lim"], 4.0); mu.mem_write(sym["ovl_load10"], struct.pack("<I", 800)); setf("delay2", 1)
    call("ovl_guard", rd(sym["chain_len"]) & 0xFF); l92 = getf("delay2"); mu.mem_write(sym["ovl_load10"], struct.pack("<I", 0))
    check("app (build 101): Guard: limit 80 %: at 80 % a Delay stays off, at 50 % it goes on; at 92 % (the default) 80 % goes on",
          l80 == 0 and l50 == 1 and l92 == 1, f"{l80} {l50} {l92}")
    check("app (v58): overload guard: at 91.5 % a Delay switched on stays off ('Delay 2: kept off, the DSP would be at "
          "9x %'); at 50 % it goes on; guard off: on", g1 == 0 and "kept off, the DSP would be at 9" in gm and g2 == 1 and g3 == 1,
          f"{g1} {gm!r} {g2} {g3}")
    # overload relief: copies too (a kind's last copy first)
    setf("amp", 0); setf("cab", 0); setf("rev", 0); setf("mod", 0)
    call("overload_relief"); r1 = (getf("delay"), getf("delay2"))
    check("app (v58): overload relief switches off a copy too (Delay 2 before Delay)", r1 == (1.0, 0.0), str(r1))
    # v59: the Preset page (the gear right of the name): name -> gear -> the chain; it shows this preset's rows (Chain
    # converts); HOME back on the gear; a block button leaves it, and Settings has its own groups again
    reply("chain free"); reply("chain amp,cab")
    mu.mem_write(sym["chain_seen"], struct.pack("<i", -1)); call("chain_poll")
    call("ui_set_preset_page", sym["preset_page"], 2); call("ui_input", 0, 0, 1)
    call("ui_input", -9, 0, 0); q0 = ustr(); call("ui_input", 1, 0, 0); q1 = ustr(); call("ui_input", 1, 0, 0); q2 = ustr()
    call("ui_input", -1, 0, 0); call("ui_input", 0, 1, 0); q3 = ustr()
    call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); q4 = reply("chain")   # the Chain row: Free -> Fixed (build 92:
                                                                             # after Volume)
    call("ui_input", 0, 0, 1); q5 = ustr()
    call("ui_input", 0, 1, 0); call("ui_block_button", 2, 0); q6 = ustr(); call("ui_input", 0, 0, 1)
    call("ui_sys_button"); q7 = ustr(); call("ui_sys_button")
    check("app (v59): Home: the preset name, then the gear, then the scenes; the gear opens the Preset page; its Chain "
          "row converts; HOME back to the gear; a block button leaves it; then SYS opens Settings' group list",
          (q0, q1, q2, q3, q5, q6, q7) == ("home:preset", "home:gear", "home:scenes", "preset:0", "home:gear", "Amp:0", "settings:0")
          and q4.startswith("chain fixed"), f"{(q0, q1, q2, q3, q5, q6, q7)} {q4!r}")
    # v59b: the small "+" before the chain adds at the start, the one after it at the end
    reply("chain free"); reply("chain amp,cab"); call("chain_poll"); call("ui_input", 0, 0, 1)
    call("ui_input", -9, 0, 0); call("ui_input", 3, 0, 0); a0 = ustr()
    call("ui_input", 0, 1, 0); call("ui_input", 6, 0, 0); call("ui_input", 0, 1, 0); call("chain_poll"); c0 = reply("chain")
    call("ui_input", 3, 0, 0); a1 = ustr()
    call("ui_input", 0, 1, 0); call("ui_input", 4, 0, 0); call("ui_input", 0, 1, 0); call("chain_poll"); c1 = reply("chain")
    check("app (v59b): Home: '+' before the chain (add:start) puts Delay first; '+' after it puts EQ last",
          a0 == "home:add:start" and c0 == "chain free delay,amp,cab" and a1 == "home:add" and c1 == "chain free delay,amp,cab,eq",
          f"{a0} {c0!r} {a1} {c1!r}")
    # v59c: the preset list: an empty slot asks "New preset NN": Free chain (empty) / Fixed chain; HOME goes back to
    # the list on that slot; a pick makes it (the defaults), saves it as "Preset NN", and it is in use
    for i_ in (40, 41): call("preset_delete", i_)
    call("presets_scan"); call("ui_input", 0, 0, 1)
    call("ui_input", -9, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", -200, 0, 0); call("ui_input", 40, 0, 0)
    call("ui_input", 0, 1, 0); n0 = ustr(); call("ui_input", 0, 0, 1); n1 = ustr()
    call("ui_input", 0, 1, 0); call("ui_input", 0, 1, 0); n2 = ustr(); nc = reply("chain"); np_ = rd(sym["preset_cur"])
    nl = reply("presets")
    call("ui_input", -9, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", 1, 0, 0)
    call("ui_input", 0, 1, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); fc = reply("chain"); fp = rd(sym["preset_cur"])
    check("app (v59c): an empty preset: New preset (Free / Fixed); HOME back to the list on it; Free: an empty free "
          "chain, saved as 'Preset 41', in use; the next one Fixed: the eight",
          n0 == "pick:0" and n1 == "presets:40" and n2 == "home:preset" and nc == "chain free" and np_ == 40 and "41 Preset 41" in nl
          and fc == "chain fixed " + EIGHT and fp == 41, f"{n0} {n1} {n2} {nc!r} {np_} {fc!r} {fp}")
    # v59h: "Remove from chain" on a long block page (EQ: ~20 rows) left the row number in sel, which Home read as a
    # block id (past the tables: a crash on the next press); now the tile that took its place is selected
    reply("chain free"); reply("chain amp,eq,cab"); call("chain_poll"); call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1)
    call("ui_input", -9, 0, 0); call("ui_input", 5, 0, 0); r0 = ustr()
    call("ui_input", 0, 1, 0); call("ui_input", 99, 0, 0); r1 = ustr()
    call("ui_input", 0, 1, 0); call("chain_poll"); r2 = ustr(); rc = reply("chain")
    call("ui_input", 0, 1, 0); r3 = ustr(); call("ui_input", 0, 0, 1)
    check("app (v59h): Remove from chain on the EQ's last row: Home on the Cab (its place), the press opens the Cab",
          r0 == "home:4" and r1.startswith("EQ:") and int(r1.split(":")[1]) >= 10 and r2 == "home:3"
          and rc == "chain free amp,cab" and r3.startswith("Cab:"), f"{r0} {r1} {r2} {rc!r} {r3}")
    # v59h: a free chain made fixed by its setting (not the Preset page): the blocks that were out go last, not first
    setf("chain_free", 0); call("chain_normalize")
    check("app (v59h): free -> fixed by the setting: amp, cab first (as they were), the rest after",
          reply("chain") == "chain fixed amp,cab,gate,drive,eq,mod,delay,rev", reply("chain"))
    for i_ in (40, 41): call("preset_delete", i_)
    call("presets_scan")
    # v59: a footswitch's block (Stomp) out of a free chain is unlit, even when its switch is on
    fsv = {k_: rd(sym[k_]) for k_ in ("s_fs_mode", "s_fs_l", "s_fs_lights")}
    reply("chain free"); reply("chain amp,cab"); setf("delay", 1)
    wf(sym["s_fs_mode"], 2.0); wf(sym["s_fs_l"], 8.0); wf(sym["s_fs_lights"], 1.0)
    l0 = call("fs_lit", 0, 0) & 0xFF
    reply("chain amp,cab,delay"); l1 = call("fs_lit", 0, 0) & 0xFF
    for k_, v_ in fsv.items(): wr(sym[k_], v_)
    check("app (v59): footswitch on Delay (Stomp): unlit while Delay is out of the free chain, lit once it is in", (l0, l1) == (0, 1), f"{l0} {l1}")
    call("ui_set_preset_page", 0, 1)
    reply("chain fixed"); reply("chain " + EIGHT); call("chain_poll")
    call("ui_init", sym["blocks"], 8); call("ui_set_presets", sym["ui_p"]); call("ui_set_chain", sym["chain_pos"])
    for h in hk:
        mu.hook_del(h)

    # 8h. v60: the full Dual Stomp's expression pedal (expr.h): which pedal from the unit config; build 124 (#66): one of
    # the pedals (pedals.h), set up as the slots were: two states (the volume, the Wah), its button stepping through them
    mo.clear(); out.clear()
    hk = [stub("usb_midi_write", grab_midi), stub("usb_write", grab_write)]
    mu.mem_map(0x60010000, 0x1000)
    mdl = []
    for txt in (b"BOOT JME=1", b"BOOT JME=2", b"BOOT JMX=1"):
        mu.mem_write(0x60010000, txt); call("model_read"); mdl.append(rd(sym["hw_model"]))
    check("app (v60): the model from the unit config: 'BOOT JME=1' 1, '=2' 2, anything else 0", mdl == [1, 2, 0], f"{mdl}")
    EV = sym["ex"]
    cmd("chain fixed"); wf(sym["s_wah_fixed"], 1.0); call("chain_normalize"); setf("wah", 0.0)   # (v60e: the Wah block)
    G1 = 0x401B8000
    g1_0 = rd(G1)
    PDR = sym["pdr"]
    pst = lambda d_: s32(rd(PDR + 24 * d_ + 8))            # (a pedal's state now: pdr[] {pos, sent, st, raw, ...}, 24 bytes)
    def pedal(raw, n=40, btn=None):                        # n polls (100 Hz) with the pedal at raw, the button down / up
        wr(0x400C4020, 1); wr(0x400C4024, raw)
        if btn is not None:
            wr(G1, (rd(G1) & ~(1 << 15)) | (0 if btn else 1 << 15))
        for _ in range(n):
            call("exp_poll"); call("pd_poll")
    def pd_clear():                                        # no pedals, no mappings
        for d_ in range(8):
            wf(sym["s_pd"] + 4 * d_, 0.0); wf(sym["s_pn"] + 4 * d_, 1.0)
            for b_ in range(2):
                wf(sym["s_pb"] + 8 * d_ + 4 * b_, 0.0); wf(sym["s_pa"] + 8 * d_ + 4 * b_, 1.0)
            wf(sym["s_pe"] + 4 * d_, 127.0 * 128)
        ccl("cc clear g"); ccl("cc clear p")
    PSZ = 28                                               # (struct ui_param)
    rname = lambda base_, i_: cstr(rd(base_ + PSZ * i_))
    rnames = lambda base_, n_: [rname(base_, i_) for i_ in range(n_)]
    def grp_of(rows_):                                     # (struct ui_group: 36 bytes, p at 4, n at 8)
        for g in range(NGR):
            if rd(sym["groups"] + GSZ * g + 4) == rows_:
                return g
    grp_n = lambda rows_: mu.mem_read(sym["groups"] + GSZ * grp_of(rows_) + 8, 1)[0]
    exp_names = lambda: rnames(sym["exp_rows"], grp_n(sym["exp_rows"]))
    pd_names_ = lambda: rnames(sym["pd_rows"], grp_n(sym["pd_rows"]))
    g_exp, g_pd, g_set = grp_of(sym["exp_rows"]), grp_of(sym["pd_rows"]), grp_of(sym["g_pset"])
    g_pc, g_pf = grp_of(sym["g_pcal"]), grp_of(sym["g_pfs"])   # (build 125: Calibrate, Add a Pedal's Footswitch step)
    at_exp = lambda name_: call("ui_settings_at", sym["exp_rows"], 0, exp_names().index(name_))
    at_pd = lambda i_: call("ui_settings_at", sym["pd_rows"], 0, i_)
    press = lambda: call("ui_input", 0, 1, 0)
    def sel_name():                                        # the selected Settings row's name ("settings:<g>.<row>")
        st_ = ustr()
        if st_.count(".") < 1: return st_
        g_, r_ = st_.split(":")[1].split(".")[:2]
        return rname(rd(sym["groups"] + GSZ * int(g_) + 4), int(r_))
    act = lambda f, run=0: bytes(mu.mem_read(call(f, run), 48)).split(b"\0")[0].decode()
    vc = lambda i: struct.unpack("<f", bytes(mu.mem_read(sym["volume_curve"] + 4 * i, 4)))[0]
    wr(sym["hw_model"], 2); wf(sym["s_exp_en"], 0.0); pd_clear(); call("groups_order"); ng_lite = len(gcards())
    pedal(960, 5, btn=False); off_lite = (rf(sym["exp_vol"]), getf("wah"), rf(sym["s_pd"])); lite_rows = exp_names()
    wr(sym["hw_model"], 1); call("groups_order"); ng_dual = len(gcards())
    wf(sym["s_exp_en"], 1.0); call("groups_order"); ng_dual_off = len(gcards())   # (v62d: Off: still shown there)
    wf(sym["s_exp_en"], 0.0); call("groups_order")
    pedal(960, 2); built = (rf(sym["s_pd"]), rf(sym["s_pn"]), rf(sym["s_pb"]), rf(sym["s_pa"])); lst0 = ccl("cc list x pd")
    dual_rows = exp_names()
    pedal(960); v_heel = rf(sym["exp_vol"]); pedal(3376); v_toe = rf(sym["exp_vol"]); pedal(2168); v_mid = rf(sym["exp_vol"])
    pedal(100); v_below = rf(sym["exp_vol"]); wah_a = getf("wah")
    check("app (v60, build 124): Settings > Expression Pedal on every pedal; the Lite: no pedals configured, the pedal "
          "does nothing; the full Dual Stomp: its Built-in Pedal, set up as the slots were (2 states, its button on Next "
          "State, state 1 the volume pedal, state 2 the Wah's position); state 1: the volume over the calibrated travel "
          "(heel 0, toe full, middle the curve's 50 %, past the heel 0), no wah",
          ng_dual == ng_lite and ng_dual_off == ng_dual and lite_rows == ["Pedals", "No pedals configured", "Add a Pedal"]
          and off_lite == (vc(100), 0.0, 0.0) and built == (1.0, 2.0, 1.0, 0.0)
          and lst0 == "cc n=2/0 g,128,volume_pedal,0,100 g,129,wah_pos,0,100" and dual_rows == ["Pedals", "Built-in Pedal", "Add a Pedal"]
          and v_heel == vc(0) and v_toe == vc(100) and v_mid == vc(50) and v_below == vc(0) and wah_a == 0.0,
          f"{ng_lite} {ng_dual} {ng_dual_off} {lite_rows} {off_lite} {built} {lst0!r} {dual_rows} {v_heel} {v_toe} {v_mid} {v_below} {vc(50)}")
    wr(sym["hw_model"], 2); pedal(2168, 1, btn=True); wr(sym["hw_model"], 1)   # (the pedal starts with the pin low)
    pedal(2168, 5, btn=True); held_ = pst(0)               # (low since the start: held, not a press)
    pedal(2168, 5, btn=False); pedal(2168, 2, btn=True); early = pst(0)
    pedal(2168, 2, btn=True); sl_b = pst(0)
    pedal(3376, 40, btn=False); wb = (rf(sym["exp_vol"]), getf("wah"), getf("wah_pos"))
    pedal(3376, 5, btn=True); pedal(3376, 5, btn=False); sl_a = pst(0); va = rf(sym["exp_vol"]); wa_ = getf("wah")
    setf("wah", 1.0); pedal(3376, 2); sl_m = pst(0); setf("wah", 0.0); pedal(3376, 2)
    check("app (v60, v60e, build 124): the button: held from the start is no press; a press (3 reads): state 2, the Wah "
          "on (its Position follows the pedal, the volume full); again: state 1, Wah off; the Wah switched on elsewhere "
          "(a preset, MIDI) is state 2 too",
          held_ == 0 and early == 0 and sl_b == 1 and wb == (vc(100), 1.0, 1.0) and sl_a == 0 and va == vc(100)
          and wa_ == 0.0 and sl_m == 1, f"{held_} {early} {sl_b} {wb} {sl_a} {va} {wa_} {sl_m}")
    dm0 = getf("delay_mix")
    r1_ = ccl("cc set g 129 delay_mix"); r2_ = ccl("cc set g 176 delay_mix")
    setf("wah", 1.0); pedal(3376); m_toe = getf("delay_mix"); w_toe = getf("wah_pos")
    pedal(960); m_heel = getf("delay_mix"); w_heel = getf("wah_pos"); pedal(2168); m_mid = getf("delay_mix")
    feed(); setf("delay_mix", 0.3); mo_, _ = feed()
    check("app (v60, build 124): 'cc set g 129 delay_mix' adds to state 2 (176: refused); then the pedal sets the delay "
          "mix and the wah over its travel; a change on the pedal sends no MIDI CC for it",
          r1_ == "ok cc set" and r2_ != "ok cc set" and m_toe == 1.0 and m_heel == 0.0 and abs(m_mid - 0.5) < 0.01
          and w_toe == 1.0 and w_heel == 0.0 and mo_ == [], f"{r1_} {r2_!r} {m_toe} {m_heel} {m_mid} {w_toe} {w_heel} {mo_}")
    sres = call("settings_save"); simg = bytes(flash[0x00F59000:0x00F5A000])
    code = struct.pack("<f", float(1 + (100 << 14) + (1 << 21)))
    wr(sym["nccg"], 0); call("settings_load"); lst_e = ccl("cc list x pd")
    check("app (v60): stored with the settings as '@delay_mix' = 1 + 100 << 14 + 1 << 21 (v55..v59 drop it) and read "
          "back; build 124: the pedal's keys (pd1 ..) only for a pedal there",
          sres == 0 and b"@delay_mix" in simg and code in simg and b"pd1\0" in simg and b"pd2\0" not in simg
          and lst_e == "cc n=3/0 g,128,volume_pedal,0,100 g,129,wah_pos,0,100 g,129,delay_mix,0,100", f"{sres} {lst_e!r}")
    ccl("cc clear g"); setf("wah", 0.0); wr(PDR + 8, 0)    # (state 1)
    call("ui_input", 0, 0, 1); call("ui_input", 0, 0, 1); call("ui_block_button", 6, 0); call("ui_input", 2, 0, 0)
    LB = BUF2 + 0x300
    call("ui_selected", LB, LB + 8); vp = rd(LB); tgt = [k_ for k_, a_ in keyaddr.items() if a_ == vp]
    pedal(960); ccl("cc learn on"); pedal(1400, 10); l_small = rb("cc_learn_on")
    pedal(2600, 20); l_done = rb("cc_learn_on"); lst_l = ccl("cc list x pd"); call("ui_input", 0, 0, 1)
    check("app (v60): MIDI learn by the pedal: a small move learns nothing; a quarter of its travel maps its state now "
          "(state 1: 128) to the selected control (the Delay page's row 2) and learning ends",
          l_small == 1 and l_done == 0 and len(tgt) == 1 and lst_l == f"cc n=1/0 g,128,{tgt[0]},0,100", f"{l_small} {l_done} {tgt} {lst_l!r}")
    nm_ = tgt[0].replace("_", " ").capitalize() if tgt else "?"
    ccl("cc clear g"); ccl("cc set g 128 volume_pedal"); ccl("cc set g 129 wah_pos"); pedal(960, 2)
    call("ui_sys_button"); at_exp("Built-in Pedal"); press(); st_pg = ustr(); pg = pd_names_()
    u1 = ccl("cc learn a"); st_ = call("exp_learn_slot"); u2 = ccl("cc learn exp_off"); st2 = call("exp_learn_slot")
    check("app (build 124): the Built-in Pedal's page: Position, Built-in Pedal (Auto / Off / On), Calibrate, Reset; "
          "States; State 1: Volume pedal, Add Control; State 2: Wah pos, Add Control; Footswitches: Add a Footswitch; "
          "Footswitch 1 (the built-in button): Action, Remove Footswitch 1; no Remove Pedal; USB 'cc learn a' / 'exp_off' arm and disarm",
          st_pg == f"settings:{g_pd}.1" and pg == ["Pedal", "Position", "Built-in Pedal", "Calibrate", "Reset the Calibration",
                                                   "States", "State 1", "Volume pedal", "Add Control", "State 2", "Wah pos",
                                                   "Add Control", "Footswitches", "Add a Footswitch",
                                                   "Footswitch 1: Built-in button", "Action", "Remove Footswitch 1"]
          and u1 == "ok cc learn a" and st_ == 1 and u2 == "ok cc learn exp_off" and st2 == 0,
          f"{st_pg} {g_pd} {pg} {u1!r} {u2!r} {st_} {st2}")
    call("ui_home_button")
    def cal_run(lo_, hi_, done_=2):                       # build 125: its page's Calibrate: rock lo_ .. hi_, Done (Cancel: 3)
        pedal(lo_, 40); call("ui_sys_button"); at_exp("Built-in Pedal"); press()
        at_pd(pd_names_().index("Calibrate")); press(); on_ = ustr()
        pedal(hi_, 40); pedal(lo_, 40); rg_ = act("act_pc_range")
        call("ui_settings_at", sym["g_pcal"], 0, done_); press()
        return on_, rg_, ustr()
    c1_ = cal_run(1200, 3000); lohi = (rf(sym["s_exp_lo"]), rf(sym["s_exp_hi"]))
    c2_ = cal_run(1200, 1300); lohi2 = (rf(sym["s_exp_lo"]), rf(sym["s_exp_hi"]))
    call("ui_settings_at", sym["g_pcal"], 0, 3); press(); c3_ = ustr()
    call("ui_home_button"); pedal(1200); v_cal = rf(sym["exp_vol"])
    check("app (build 125): its page's Calibrate opens Calibrate: rock it heel (1200) to toe (3000), the Range shows "
          "them, Done: those are the ends (1200 is now silent), back on its page; too little travel (100): Done stays, "
          "nothing changes; Cancel: back on its page",
          c1_[0] == f"settings:{g_pc}.0" and c1_[1] == "1200 - 3000" and c1_[2].startswith(f"settings:{g_pd}.")
          and lohi == (1200.0, 3000.0) and c2_[2].startswith(f"settings:{g_pc}.") and lohi2 == lohi
          and c3_.startswith(f"settings:{g_pd}.") and v_cal == vc(0), f"{c1_} {lohi} {c2_} {lohi2} {c3_} {v_cal}")
    wf(sym["s_exp_en"], 1.0); setf("wah", 1.0); wp_ = getf("wah_pos"); pedal(1200, 3); pedal(3000, 3, btn=True); pedal(3000, 3, btn=False)
    off_ = (rf(sym["exp_vol"]), getf("wah"), getf("wah_pos") - wp_)
    check("app (v60): Expression pedal Off: the pedal and its button do nothing (volume full, the Wah left as it is)",
          off_ == (vc(100), 1.0, 0.0), f"{off_}")
    wf(sym["s_exp_en"], 0.0); setf("wah", 0.0); pedal(960, 5)
    # build 122 (#63): the Tiny Stomp's Exp / Ctrl jack: tip ADC IN2 (weak pull-up), ring IN1 (strong), plug GPIO1_09.
    # What is plugged in from the readings (half a second the same way; build 124: nothing whenever the plug switch is
    # open), the wiring (the lower pin the wiper), the ends learnt from a sweep (the ring's curve straightened), a TS
    # footswitch, Jack: Off / Footswitch (a TRS dual one). Build 124: each a pedal, added by Add a Pedal (USB here)
    adcv = {1: 4095, 2: 4079}
    def adc_hook(uc, access, addr, size, value, d):        # (a conversion of channel value: its reading in R0)
        uc.mem_write(0x400C4024, struct.pack("<I", adcv.get(value & 0x1F, 0))); uc.mem_write(0x400C4020, struct.pack("<I", 1))
    hadc = mu.hook_add(UC_HOOK_MEM_WRITE, adc_hook, begin=0x400C4000, end=0x400C4003)
    PSR1 = 0x401B8008
    JKS = sym["jk"]
    jkr = lambda off: s32(rd(JKS + off))                   # (kind 0, eff 12, wire 16, tip 28, ring 32, plug 36, sw 40 / 44)
    def jack(tip, ring, plug=1, n=60):
        adcv[2] = tip; adcv[1] = ring
        wr(PSR1, (rd(PSR1) & ~(1 << 9)) | (plug << 9))
        for _ in range(n): call("exp_poll"); call("pd_poll")
    def sweep(pts, n=40):                                  # (tip, ring) points, held n polls each
        for t_, r_ in pts: jack(t_, r_, 1, n)
    # build 129: the battery at the ADC's full 12 bits (raw10, mv_fine) beside stock's 8-bit average (adc10, mv):
    # 3365 = 210.3 in 8 bits: 3.880 V in stock's steps, 3.886 V between them
    call("power_set_bat_ch", 9); adcv[9] = 3365
    for k_ in range(140): call("power_update", 900000 + 10 * k_, 0, 0)
    pw_ = struct.unpack("<6i", bytes(mu.mem_read(call("power_get"), 24)))
    # build 130: Exact Battery Level (on by default): the level from the 12-bit average, rounded (3365: 57.4 -> 57; stock's
    # 8-bit way: 55), every 3 s, once a whole percent away (3353: 53.5 from 53 holds)
    pw_exact = pw_[0]
    tms_ = [902000]
    def bat_run(v_, secs_):
        adcv[9] = v_
        for k_ in range(int(secs_ * 100)): call("power_update", tms_[0], 0, 0); tms_[0] += 10
        return struct.unpack("<2i", bytes(mu.mem_read(call("power_get"), 8)))
    b1 = bat_run(3355, 7)        # 54.2: a jump of 3 at once
    b2 = bat_run(3350, 7)        # 52.6 -> 53
    b3 = bat_run(3353, 7)        # 53.5: under a whole percent from 53: holds
    call("power_set_exact", 0)
    b4 = bat_run(3365, 2)        # stock: 55 measured, the level shown walking 1 % every 3 s
    call("power_set_exact", 1)
    adcv[9] = 3365
    check("app (build 130): Exact Battery Level: the level shown is the 12-bit average's, rounded (57 at 3365, then 54, "
          "53, and 53 held at 53.5), not stock's 8-bit one (55, 1 % at a time)",
          pw_exact == 57 and b1 == (54, 54) and b2 == (53, 53) and b3 == (53, 54) and b4[1] == 55 and b4[0] in (53, 54),
          f"{pw_exact} {b1} {b2} {b3} {b4}")
    call("power_set_bat_ch", 2)
    check("app (build 129): the battery's 12-bit average (bat_raw 3365.0) and the voltage from it to the mV (3.886 V), "
          "beside stock's 8-bit one (210.0, 3.880 V)", pw_[3] == 2100 and pw_[2] == 3880 and pw_[4] == 33650
          and pw_[5] == 3886, f"{pw_}")
    lohi_dual = (rf(sym["s_exp_lo"]), rf(sym["s_exp_hi"]))
    pd_clear(); wr(sym["hw_model"], 3); wr(sym["tiny"], 1); wf(sym["s_exp_en"], 0.0); wf(sym["s_exp_wire"], 0.0)
    wf(sym["s_exp_cal"], 0.0); call("groups_order"); call("pd_poll")
    tiny_card = "Expression Pedal" in gcards(); t_rows = exp_names()
    jack(4079, 4095, 0); none_ = (jkr(0), call("exp_here"), rf(sym["exp_vol"]))
    jack(4079, 4095, 1); none_pin = (jkr(0), call("exp_here"))
    jack(0, 3767, 1, 60); jack(689, 4091, 0, 1); unplug_ = (jkr(0), call("exp_here"))
    check("app (build 122, 124): the Tiny Stomp: Settings > Expression Pedal: no pedals configured, Add a Pedal; nothing "
          "in the jack (both pins at their pull-ups, with or without the plug switch): not in use, volume full; a pedal "
          "unplugged (the switch open, the tip at 689 as measured): not in use at once",
          tiny_card and t_rows == ["Pedals", "No pedals configured", "Add a Pedal"] and none_ == (0, 0, vc(100))
          and none_pin == (0, 0) and unplug_ == (0, 0), f"{tiny_card} {t_rows} {none_} {none_pin} {unplug_}")
    jack(0, 3767, 1, 30); early_ = jkr(0); jack(0, 3767, 1, 30); std_ = (jkr(0), jkr(16), call("exp_here"))
    u_add = ccl("cc learn pedal")
    sweep([(1800, 3767), (3700, 3767), (3700, 3767), (1000, 3767), (0, 3767)])
    added_ = (rf(sym["s_pd"]), rd(sym["pl_mode"]))
    cal_s = (round(rf(sym["s_exp_lo"])), round(rf(sym["s_exp_hi"])), rf(sym["s_exp_cal"]))
    ccl("cc set g 128 volume_pedal")
    jack(1850, 3767); v_std = rf(sym["exp_vol"]); jack(3700, 3767); v_std_toe = rf(sym["exp_vol"])
    check("app (build 122, 124): a Roland-style pedal (ring 3767 = the pot's top, the tip the wiper): an expression pedal "
          "after half a second (not before), wiring Tip; Add a Pedal (USB 'cc learn pedal'): moving it adds it (the Exp / "
          "Ctrl Pedal); one sweep learns its ends (0 / 3700, kept for the tip); mapped to the volume pedal, the middle "
          "is the volume curve's 50 %, the toe full",
          early_ == 0 and std_ == (1, 1, 1) and u_add == "ok cc learn pedal" and added_ == (1.0, 0) and "Exp / Ctrl Pedal" in exp_names()
          and abs(cal_s[0]) <= 3 and abs(cal_s[1] - 3700) <= 3 and cal_s[2] == 1.0
          and vc(49) <= v_std <= vc(51) and v_std_toe == vc(100), f"{early_} {std_} {u_add!r} {added_} {cal_s} {v_std} {vc(50)} {v_std_toe}")
    jack(4035, 3236, 1, 20); jack(3700, 3767, 1, 5); glitch_ = round(rf(sym["s_exp_hi"]))
    check("app (build 126): a reading with the tip above the ring (a plug's contacts going past each other: the Tiny "
          "learnt 4035 for a pedal topping at ~3230) doesn't widen the learnt ends", abs(glitch_ - 3700) <= 3, f"{glitch_}")
    jack(4079, 4095, 0, 5); gone_ = (jkr(0), call("exp_here"), rf(sym["exp_vol"]))
    jack(294, 17, 1, 60); rev0 = (jkr(0), jkr(16))
    sweep([(1200, 1100), (3305, 3189), (3767, 3769), (3512, 3448), (294, 17)])
    rev1 = (jkr(16), round(rf(sym["s_exp_lo"])), round(rf(sym["s_exp_hi"])), rf(sym["s_exp_cal"]))
    jack(3560, 3492); v_rev = rf(sym["exp_vol"]); jack(950, 894); v_rev2 = rf(sym["exp_vol"])
    check("app (build 122): unplugged: at once not in use; a Yamaha-style pedal (heel: ring 17, tip 294): Tip at first, "
          "Ring once the ring moves above the sleeve under the tip; a sweep learns the ring's ends (17 / 3769, kept for the "
          "ring); the ring's curve straightened: 3492 (halfway for this pedal) is 50 %, 894 only about 2 %",
          gone_ == (0, 0, vc(100)) and rev0 == (1, 1) and rev1[0] == 2 and abs(rev1[1] - 17) <= 3 and abs(rev1[2] - 3769) <= 3
          and rev1[3] == 2.0 and vc(49) <= v_rev <= vc(51) and v_rev2 <= vc(3), f"{gone_} {rev0} {rev1} {v_rev} {vc(50)} {v_rev2} {vc(3)}")
    jack(4079, 4095, 0, 5)
    ccl("cc learn pedal"); jack(4079, 0, 1, 60); fs_ = (jkr(0), call("exp_here"))
    jack(0, 0, 1, 5); fsd = (rf(sym["s_pd"] + 4), rf(sym["s_pb"] + 8), rf(sym["s_pa"] + 8)); fs_rows = exp_names()
    wf(sym["s_pa"] + 8, 31.0)                              # (PA_TUNER: 2 + 29)
    jack(4079, 0, 1, 5); tun0 = rb("tun_on"); jack(0, 0, 1, 5); tun1 = rb("tun_on"); call("tuner_set", 0); jack(4079, 0, 1, 5); tun2 = rb("tun_on")
    jack(4079, 4095, 0, 5); wf(sym["s_exp_en"], 3.0); wf(sym["s_pb"] + 12, 2.0); wf(sym["s_pa"] + 12, 31.0)
    jack(0, 4095, 1, 10); held2 = rb("tun_on"); jack(4079, 4095, 1, 5); jack(0, 4095, 1, 5); tip2 = rb("tun_on"); call("tuner_set", 0)
    jack(4079, 4095, 1, 5); jack(4079, 0, 1, 5); ring2 = rb("tun_on"); call("tuner_set", 0); jack(4079, 4095, 1, 5)
    check("app (build 122, 124): a TS footswitch (the ring at the sleeve, the tip at its pull-up): a footswitch, not an "
          "expression pedal; Add a Pedal + a press: the Exp / Ctrl Footswitch (its Button 1 the tip, Toggle Controls); "
          "set to Tuner, a press runs it; Jack: Footswitch (a TRS dual one): held when plugged in does nothing until "
          "released; the tip runs Button 1, the ring Button 2",
          fs_ == (2, 0) and fsd == (2.0, 1.0, 1.0) and "Exp / Ctrl Footswitch" in fs_rows and tun0 == 0 and tun1 == 1
          and tun2 == 0 and held2 == 0 and tip2 == 1 and ring2 == 1, f"{fs_} {fsd} {fs_rows} {tun0} {tun1} {tun2} {held2} {tip2} {ring2}")
    wf(sym["s_exp_en"], 1.0); jack(0, 3767, 1, 60); off_t = (call("exp_here"), rf(sym["exp_vol"]))
    wf(sym["s_exp_en"], 2.0); wf(sym["s_exp_wire"], 1.0); wf(sym["s_exp_cal"], 0.0); jack(3, 0, 1, 60)
    sweep([(200, 0), (360, 0), (360, 0), (3, 0)]); bass_ = (jkr(16), round(rf(sym["s_exp_lo"])), round(rf(sym["s_exp_hi"])))
    jack(181, 0); v_bass = rf(sym["exp_vol"])
    check("app (build 122): Jack: Off: nothing; Jack: Expression + Wiring: Tip (a bass's volume pot on a TS cable, 3..360): "
          "its ends learnt, the middle 50 %",
          off_t == (0, vc(100)) and bass_[0] == 1 and abs(bass_[1] - 3) <= 3 and abs(bass_[2] - 360) <= 3 and vc(49) <= v_bass <= vc(51),
          f"{off_t} {bass_} {v_bass}")
    jack(4079, 4095, 0, 5); wf(sym["s_exp_en"], 0.0); wf(sym["s_exp_wire"], 0.0)
    mu.hook_del(hadc)
    pd_clear(); wr(sym["tiny"], 0); wr(sym["hw_model"], 1); call("groups_order"); pedal(960, 2)
    wf(sym["s_exp_lo"], lohi_dual[0]); wf(sym["s_exp_hi"], lohi_dual[1]); wf(sym["s_exp_cal"], 0.0)
    # build 122 (#64), 124: several controls on one state, each its own row; Add Control: press it, then a control
    # anywhere (here the Delay page's second row): mapped, back on its row on the pedal's page
    c_a = ccl("cc set g 128 delay_mix 0 100"); c_b = ccl("cc set g 128 rev_mix 100 0"); pedal(960, 2)
    call("ui_sys_button"); at_exp("Built-in Pedal"); press(); n_names = pd_names_()
    k_add = n_names.index("Add Control")
    at_pd(k_add); press(); armed_ = s32(rd(sym["xk_id"]))
    call("ui_block_button", 6, 0); call("ui_input", 1, 0, 0); press(); typ_ = (ustr(), s32(rd(sym["xk_id"])))
    at_pd(k_add); press()                                  # (Type: not for a pedal: nothing mapped, Add Control off;
    call("ui_block_button", 6, 0); call("ui_input", 2, 0, 0); press()   # again: Time)
    lst_pick = ccl("cc list x pd"); back_ = ustr(); back_row = sel_name(); n_three = len(pd_names_())
    call("ui_input", 0, 0, 1); up_ = ustr()
    check("app (build 122, 124): state 1 drives three controls (the volume, the delay mix up, the reverb mix down): a "
          "row each; Add Control, then a press on the Delay page's Type: not for a pedal (Add Control off); on its row "
          "2: a fourth control (heel 0, toe 100), back on its row on the pedal's page; HOME: Expression Pedal",
          c_a == "ok cc set" and c_b == "ok cc set" and n_names[7:10] == ["Volume pedal", "Delay mix", "Rev mix"]
          and armed_ == 128 and typ_ == ("Delay:1", -1) and lst_pick.count(",128,") == 4
          and back_.startswith(f"settings:{g_pd}.") and back_row == nm_ and n_three == len(n_names) + 1
          and up_.startswith(f"settings:{g_exp}."),
          f"{c_a} {c_b} {n_names} {armed_} {typ_} {lst_pick!r} {back_} {back_row!r}/{nm_!r} {n_three} {up_}")
    # build 124 (#66): Add a Pedal: it listens to everything: CC 11 moving: MIDI Pedal 1, its page; Set Up a Button: CC
    # 80 at 127 / 0 only (a button, after half a second): its Button 1, on Next State (2 states); its state 1's Add
    # Control maps into it (id 132); the button steps to state 2 (nothing there); Add a Pedal + a note: MIDI Footswitch
    # 1 (Toggle Controls: its controls off / on), a job instead
    ccl("cc clear g"); ccl("cc set g 128 volume_pedal"); ccl("cc set g 129 wah_pos"); pedal(960, 2)
    at_exp("Add a Pedal"); press(); on_set = (ustr(), rd(sym["pl_mode"]))
    midi((0xB0, 11, 10), (0xB0, 11, 40), (0xB0, 11, 80)); xp1 = rf(sym["s_pd"] + 4)
    st_c = ustr(); call("pd_poll")
    midi((0xB0, 11, 20), (0xB0, 11, 100), (0xB0, 11, 60)); call("pd_poll"); rg_m = act("act_pc_range")
    call("ui_settings_at", sym["g_pcal"], 0, 2); press(); pe_m = rf(sym["s_pe"] + 4); st_f = ustr()
    midi((0xB0, 11, 60)); pos_m = round(struct.unpack("<f", bytes(mu.mem_read(PDR + 24, 4)))[0], 3)
    wr(sym["main_ms"], 500000)
    call("ui_settings_at", sym["g_pfs"], 0, 0); press(); b_mode = rd(sym["pl_mode"])
    midi((0xB1, 80, 127), (0xB1, 80, 0))
    wr(sym["main_ms"], 500100); call("pd_poll"); b_early = rf(sym["s_pb"] + 8)
    wr(sym["main_ms"], 500700); call("pd_poll"); xb = (rf(sym["s_pb"] + 8), rf(sym["s_pa"] + 8), rf(sym["s_pn"] + 4)); b_sel = sel_name()
    st_m = ustr(); pg_m = pd_names_()
    names_ = pd_names_(); at_pd(names_.index("Add Control")); press()
    um_ = lambda: bytes(mu.mem_read(sym["msg"], 48)).split(b"\0")[0].decode()
    call("pd_poll"); xk_h = (call("ui_at_home"), um_(), s32(rd(sym["xk_id"])) >= 0)
    call("bind_fire", 4); xk_c = (s32(rd(sym["xk_id"])), um_(), call("ui_at_home"))
    at_exp("MIDI Pedal 1"); press(); names_ = pd_names_(); at_pd(names_.index("Add Control")); press(); call("pd_poll")
    check("app (build 128): Add Control goes Home, its bar saying 'Select a control and press it' while it waits; "
          "HOME there turns it off (Add Control: off)",
          xk_h == (1, "Select a control and press it", True) and xk_c == (-1, "Add Control: off", 1), f"{xk_h} {xk_c}")
    call("ui_block_button", 6, 0); call("ui_input", 2, 0, 0); press()
    lst_m = ccl("cc list x pd"); t_m = [e_.split(",")[2] for e_ in lst_m.split()[2:] if e_.split(",")[1] == "132"]
    t_m = t_m[0] if t_m else "delay_mix"
    midi((0xB0, 11, 127)); call("pd_poll"); hi_m = getf(t_m); midi((0xB0, 11, 0)); call("pd_poll"); lo_m = getf(t_m)
    midi((0xB1, 80, 127)); call("pd_poll"); st_2 = pst(1); midi((0xB1, 80, 0)); midi((0xB0, 11, 127)); call("pd_poll"); still = getf(t_m)
    midi((0xB1, 80, 127), (0xB1, 80, 0)); call("pd_poll"); st_1 = pst(1)
    at_exp("Add a Pedal"); press(); midi((0x90, 60, 100)); fsm = (rf(sym["s_pd"] + 8), rf(sym["s_pb"] + 16), rf(sym["s_pa"] + 16))
    fs_sel = sel_name(); ex_n = exp_names()
    midi((0x80, 60, 0)); ccl("cc set g 164 delay 0 100"); setf("delay", 0.0)
    midi((0x90, 60, 100)); d1_ = getf("delay"); midi((0x80, 60, 0), (0x90, 60, 100)); d2_ = getf("delay")
    wf(sym["s_pa"] + 16, 10.0); midi((0x80, 60, 0), (0x90, 60, 100)); d3_ = getf("delay")   # (PA_JOB + 8: Delay on / off)
    check("app (build 124, 125): Add a Pedal opens its page, listening; CC 11 moving: MIDI Pedal 1 (CC 11, Ch 1), "
          "Calibrate (CC 20 .. 100: its ends, CC 60 = 50 %), its Footswitch step: Add Its Footswitch + CC 80 at 127 / 0 "
          "(after half a second, not before): Footswitch 1, Next State, 2 states, its page on its Action; Add Control + a press maps id 132, the pedal drives it; the button: state 2 (the "
          "pedal moves nothing), again state 1; Add a Pedal + a note: MIDI Footswitch 1, Toggle Controls (Delay on, then "
          "off), a footswitch job instead (Delay on / off)",
          on_set == (f"settings:{g_set}.0", 1) and xp1 == 3 + 128 + 11 and st_c == f"settings:{g_pc}.0"
          and rg_m == "20 - 100" and pe_m == 20 + 128 * 100 and st_f == f"settings:{g_pf}.0" and pos_m == 0.5
          and st_m.startswith(f"settings:{g_pd}.")
          and pg_m[:7] == ["Pedal", "Position", "MIDI", "Calibrate", "Reset the Calibration", "States", "Remove Pedal"]
          and b_mode == 2 and b_early == 0.0 and xb == (3 + 2 * 128 + 80, 0.0, 2.0) and b_sel == "Action"
          and " g,132," in lst_m and hi_m != lo_m and st_2 == 1 and still == lo_m and st_1 == 0
          and fsm == (2.0, 3 + 4096 + 128 + 60, 1.0) and fs_sel == "Action" and "MIDI Footswitch 1" in ex_n
          and "MIDI Pedal 1" in ex_n and d1_ == 1.0 and d2_ == 0.0 and d3_ == 1.0,
          f"{on_set} {xp1} {st_c} {rg_m!r} {pe_m} {st_f} {pos_m} {st_m} {pg_m} {b_mode} {b_early} {xb} {b_sel!r} {lst_m!r} {hi_m} {lo_m} {st_2} {still} {st_1} {fsm} {fs_sel!r} {ex_n} {d1_} {d2_} {d3_}")
    call("ui_home_button")
    lb_ = (ccl("cc learn button 2"), rd(sym["pl_mode"]), rd(sym["pl_dev"]), ccl("cc learn button 7"), ccl("cc learn pedal_off"))
    check("app (build 125): USB 'cc learn button <n>' listens for pedal n's next footswitch (none there: refused)",
          lb_[0] == "ok cc learn button" and lb_[1:3] == (2, 1) and lb_[3].startswith("?") and lb_[4] == "ok cc learn pedal_off",
          f"{lb_}")
    pd_clear(); pedal(960, 2)
    # build 122 (#64): a preset's own mappings (the Preset page): Follow Global by default; off, the preset's own take
    # over for their state / CC; kept with the preset; an older preset with its own mappings keeps using them
    ppn = lambda: mu.mem_read(sym["preset_page"] + 8, 1)[0]
    ccl("cc clear g"); ccl("cc set g 128 delay_mix 0 100"); setf("delay_mix", 0.3); setf("rev_mix", 0.3)
    r_sv = reply("preset_save 10 Map test"); reply("preset 10"); call("preset_settled"); call("pp_map_poll")
    pm0 = (rf(sym["p_map_own"]), rf(sym["s_pp_follow"]), ppn())
    pedal(1200); pedal(3000); g_only = (round(getf("delay_mix"), 3), round(getf("rev_mix"), 3))
    r_p = ccl("cc set p 128 rev_mix 0 100"); call("pp_map_poll"); pm1 = (rf(sym["p_map_own"]), rf(sym["s_pp_follow"]), ppn())
    setf("delay_mix", 0.3); pedal(1200); pedal(3000); own_ = (round(getf("delay_mix"), 3), round(getf("rev_mix"), 3))
    wf(sym["s_pp_follow"], 1.0); call("pp_map_poll"); pm2 = (rf(sym["p_map_own"]), ppn()); ed_ = call("p_edited")
    setf("rev_mix", 0.2); pedal(1200); pedal(3000); fol_ = (round(getf("delay_mix"), 3), round(getf("rev_mix"), 3))
    reply("preset_save 10 Map test"); reply("preset 1"); reply("preset 10"); call("preset_settled")
    kept = (rf(sym["p_map_own"]), rd(sym["nccp"]))
    wf(sym["s_pp_follow"], 0.0); call("pp_map_poll"); wf(sym["p_map_own"], -1.0); call("pp_map_poll")
    reply("preset_save 10 Map test"); reply("preset 1"); reply("preset 10"); old_ = rf(sym["p_map_own"])
    check("app (build 122): Preset page > Follow Global: on by default (build 126: 12 rows, each pedal's Position and "
          "Calibrate too: its ends are global), the global mapping plays; a mapping made "
          "for the preset turns it off (build 124: the Built-in Pedal's section, Pedals, MIDI CCs: 17 rows with Calibrate) and takes "
          "over state 1; Follow Global on again: the global one plays (the preset edited), the preset's kept with it; an "
          "older preset (no map_own) with mappings of its own uses them",
          r_sv.startswith("ok saved") and pm0 == (0.0, 1.0, 12) and g_only == (1.0, 0.3) and r_p == "ok cc set"
          and pm1 == (1.0, 0.0, 17) and own_ == (0.3, 1.0) and pm2 == (0.0, 12) and ed_ == 1 and fol_ == (1.0, 0.2)
          and kept == (0.0, 1) and old_ == 1.0,
          f"{r_sv!r} {pm0} {g_only} {r_p!r} {pm1} {own_} {pm2} {ed_} {fol_} {kept} {old_}")
    # build 124 (#66): the Preset page's pedals: each with its position, the preset's controls per state, Add Control;
    # Pedals: Add a Pedal (its page, then back here, on the new pedal); its Add Control maps into the preset
    call("ui_set_preset_page", sym["preset_page"], 5)      # (the gear's page, as main sets it)
    call("pp_map_poll"); ccl("cc set p 20 delay_mix 0 100"); call("pd_poll")
    pp_names_ = rnames(sym["pp_rows"], ppn())
    call("ui_settings_at", sym["pp_rows"], 1, pp_names_.index("Add a Pedal")); press(); pp_set = ustr()
    midi((0xB0, 12, 10), (0xB0, 12, 40), (0xB0, 12, 80)); pp_cal = ustr()
    call("ui_settings_at", sym["g_pcal"], 1, 3); press(); pp_fs = ustr()
    call("ui_settings_at", sym["g_pfs"], 1, 1); press(); pp_ret = ustr()
    pp_ret_row = rname(sym["pp_rows"], int(pp_ret.split(":")[1])) if pp_ret.split(":")[1].isdigit() else pp_ret
    pp_names2 = rnames(sym["pp_rows"], ppn())
    press(); call("ui_block_button", 6, 0); call("ui_input", 2, 0, 0); press()
    pp_l = ccl("cc list x pd"); pp_back = ustr(); pp_row = rname(sym["pp_rows"], int(pp_back.split(":")[1])) if pp_back.split(":")[1].isdigit() else pp_back
    check("app (build 124): Preset page (Follow Global off): Built-in Pedal, Position, State 1: Rev mix, State 1 / 2: Add "
          "Control, Pedals: Add a Pedal, MIDI CCs: CC 20: Delay mix, Add MIDI Mapping; Add a Pedal: its page, CC 12 "
          "moving: MIDI Pedal 1, Calibrate (Cancel), its Footswitch step (No Footswitch), back on the Preset page on its Add Control; that + a press: into the preset (id 132), "
          "back on its row",
          pp_names_[-11:] == ["Built-in Pedal", "Position", "Calibrate", "State 1: Rev mix", "State 1: Add Control",
                              "State 2: Add Control", "Pedals", "Add a Pedal", "MIDI CCs", "CC 20: Delay mix", "Add MIDI Mapping"]
          and pp_set == "preset:2.0" and pp_cal == "preset:3.0" and pp_fs == "preset:4.0" and pp_ret_row == "Add Control" and "MIDI Pedal 1" in pp_names2
          and " p,132," in pp_l and pp_back.startswith("preset:") and pp_row == nm_,
          f"{pp_names_} {pp_set} {pp_cal} {pp_fs} {pp_ret} {pp_ret_row!r} {pp_names2} {pp_l!r} {pp_back} {pp_row!r}")
    call("ui_home_button"); call("ui_set_preset_page", 0, 1)
    pd_clear(); reply("preset 1"); pedal(960, 2)
    # v60e: the Wah block: first in a fixed chain (Settings > Chain > Wah in fixed chains; off: the eight, as before);
    # one in a free chain (Home's Add); moving the pedal is no edit of the preset; Delete preset (the Preset page)
    ch_on = reply("chain"); wf(sym["s_wah_fixed"], 0.0); call("chain_normalize"); ch_off = reply("chain")
    wf(sym["s_wah_fixed"], 1.0); call("chain_normalize")
    check("app (v60e): a fixed chain holds the Wah, first; 'Wah in fixed chains' off: the eight, as before",
          ch_on == "chain fixed wah,gate,drive,amp,cab,eq,mod,delay,rev" and ch_off == "chain fixed gate,drive,amp,cab,eq,mod,delay,rev",
          f"{ch_on!r} {ch_off!r}")
    c1 = reply("chain gate,drive,wah,amp,cab,eq,mod,delay,rev"); c2 = reply("chain rev,gate,drive,amp,cab,eq,mod,delay")
    c3 = reply("chain wah,gate,drive,amp,cab,eq,mod,delay"); c4 = reply("chain gate,drive,amp,cab,eq,mod,delay,rev,drive2")
    c5 = reply("chain wah,gate,drive,amp,cab,eq,mod,delay,rev")
    check("app (v60f): 'chain' in a fixed chain may name the Wah; the eight alone keep the Wah's place; eight without "
          "one of the eight, or a copy: refused",
          c1 == "ok chain fixed gate,drive,wah,amp,cab,eq,mod,delay,rev" and c2 == "ok chain fixed rev,gate,wah,drive,amp,cab,eq,mod,delay"
          and c3.startswith("err chain: all 8") and c4.startswith("err chain") and c5.startswith("ok chain fixed wah,"),
          f"{c1!r} {c2!r} {c3!r} {c4!r}")
    setf("wah", 1.0); r_sv = reply("preset_save 9 Wah test"); reply("preset 1"); r_ld = reply("preset 9"); call("preset_settled")
    pedal(960); pedal(3376); ed_w = call("p_edited"); wpos = getf("wah_pos"); setf("delay_mix", 0.71); ed_d = call("p_edited")
    check("app (v60e): with the Wah on, the pedal moves its Position; that is no edit of the preset (a knob is)",
          wpos == 1.0 and ed_w == 0 and ed_d == 1, f"{r_sv!r} {r_ld!r} {wpos} {ed_w} {ed_d}")
    pu = lambda i: bytes(mu.mem_read(sym["preset_used"] + i, 1))[0]
    pc_ = rd(sym["preset_cur"]); call("act_pp_delete", 1); one = (rd(sym["pp_del"]), pu(8))
    call("act_pp_delete", 1); call("pp_delete"); gone = (rd(sym["preset_cur"]), pu(8)); m_del = um()
    check("app (v60e): Preset page > Delete preset: one press arms it (nothing deleted), the second deletes the preset in "
          "use (no preset loaded after)",
          pc_ == 8 and one == (0, 1) and gone == (0xFFFFFFFF, 0) and m_del == "Preset 9 deleted", f"{pc_} {one} {gone} {m_del!r}")
    setf("wah", 0.0); cmd("chain free"); wa1 = call("chain_add", 8, 0); wa2 = call("chain_add", 8, 0); ch_f = reply("chain")
    cmd("chain fixed")
    check("app (v60e): Home's Add has the Wah (one in a chain)", wa1 == 17 and wa2 in (-1, 0xFFFFFFFF) and ch_f.startswith("chain free") and "wah" in ch_f,
          f"{wa1} {wa2} {ch_f!r}")
    # 8s. build 83: the Split (issue #7): one, free chains only; its rows A / B right after it (not the Gate, Amp, Cab,
    # 4 each); Path (row_<block>) moves a block; rows and the Merge in presets, rows not per scene; leaving the chain
    # leaves the rows; Home's Split view (its title, back, the rows' tiles and "+"); moving a block on into row B
    pc_cur_ = rd(sym["preset_cur"]); reply("chain free"); reply("chain clear")
    sp1 = s32(call("chain_add", 9, 0)); sp2 = s32(call("chain_add", 9, 0)); m_sp = um()
    ra = s32(call("chain_add", 6, 2)); rb = s32(call("chain_add", 6, 3)); call("chain_add", 7, 0)
    cs = reply("chain")
    rg = s32(call("chain_add", 0, 2)); m_rg = um()
    check("app (build 83): the Split: one in a chain; Delay in row A, Delay 2 in row B, right after it; Reverb after; "
          "the Gate: not in a row",
          sp1 == 18 and sp2 == -1 and "only one" in m_sp and ra == 6 and rb == 14 and cs == "chain free split,delay,delay2,rev"
          and getf("row_delay") == 1 and getf("row_delay2") == 2 and getf("row_rev") == 0 and rg == -1
          and "not in a Split's rows" in m_rg and getf("split") == 1 and getf("split_pan_a") == -1 and getf("split_pan_b") == 1,
          f"{sp1} {sp2} {ra} {rb} {cs!r} {rg} {m_rg!r}")
    more_ = [s32(call("chain_add", k_, 2)) for k_ in (1, 4, 5, 1)]; m_full = um()
    c_a = reply("chain")
    check("app (build 83): a row holds 4 blocks ('Row A is full'), in the order added",
          more_[:3] == [1, 4, 5] and more_[3] == -1 and "Row A is full" in m_full
          and c_a == "chain free split,delay,drive,eq,mod,delay2,rev", f"{more_} {m_full!r} {c_a!r}")
    setf("row_delay", 0); call("chain_normalize"); c_p0 = reply("chain")
    setf("row_delay", 2); call("chain_normalize"); c_p2 = reply("chain")
    reply("chain split,amp,drive,eq,mod,delay2,delay,rev"); wf(sym["chain_row"] + 2 * 4, 1.0); call("chain_normalize")
    ramp = fl(sym["chain_row"] + 2 * 4); reply("chain split,drive,eq,mod,delay2,delay,rev")   # (no row_amp key: as from RAM)
    check("app (build 83): Path Main: right after the Merge; Path Row B: by its place (after Delay 2); the Amp's row: "
          "taken (build 139: the Amps and Cabs can be in the rows)",
          c_p0 == "chain free split,drive,eq,mod,delay2,delay,rev" and c_p2 == c_p0 and getf("row_delay") == 2 and ramp == 1,
          f"{c_p0!r} {c_p2!r} {ramp}")
    c_m = reply("chain delay,rev,split,drive,eq,mod,delay2")
    check("app (build 83): 'chain' with the Split moved: its rows go with it (a row's block listed before it too: in its "
          "row by the list's order)",
          c_m == "ok chain free rev,split,drive,eq,mod,delay,delay2", c_m)
    kl_ = list(keyaddr)
    scn = [call("key_scened", kl_.index(k_)) for k_ in ("row_delay", "mono_delay", "pos_split", "split_lvl_a", "split")]
    check("app (build 83): rows, Stereo / Mono and the Split's place aren't per scene; the Merge and its on are",
          scn == [0, 0, 0, 1, 1], f"{scn}")
    setf("split_lvl_b", -6.0); setf("mono_delay2", 1.0)
    saved_s = reply("chain"); reply("preset_save 15 Split"); reply("chain clear")
    reply("preset 15"); call("preset_settled"); call("chain_normalize")
    back_s = (reply("chain"), getf("row_drive"), getf("row_delay"), getf("split_lvl_b"), getf("mono_delay2"))
    check("app (build 83): a preset keeps the Split, its rows (in order), the Merge, Stereo / Mono",
          back_s == (saved_s, 1.0, 2.0, -6.0, 1.0), f"{saved_s!r} {back_s}")
    # the Split view
    pf9 = bytes(mu.mem_read(sym["PF"] + 9, 1)); mu.mem_write(sym["PF"] + 9, b"\0")
    call("ui_init", sym["ublk"], 19); call("ui_set_presets", sym["ui_p"]); call("ui_set_chain", sym["chain_pos"])
    mu.mem_write(sym["chain_seen"], struct.pack("<i", -1)); call("chain_poll")
    call("ui_select", 18); u0 = ustr()
    call("ui_input", 0, 1, 0); u1 = ustr()                                   # the Split: its view, on row A's first
    call("ui_input", -1, 0, 0); u2 = ustr(); call("ui_input", -1, 0, 0); u3 = ustr()
    call("ui_input", 0, 1, 0); u4 = ustr(); call("ui_input", 0, 0, 1); u5 = ustr()   # its page; back
    call("ui_input", 5, 0, 0); u6 = ustr(); call("ui_input", 9, 0, 0); u7 = ustr()   # row A's "+" ; the end: row B's
    call("ui_input", 0, 1, 0); u8 = ustr(); call("ui_input", 0, 0, 1)        # (the list; back)
    call("ui_input", 0, 0, 1); u9 = ustr()                                   # HOME: Home, on the Split
    check("app (build 83): Home: the Split's tile opens its view (row A's first block); left: the back arrow, the title "
          "(the Split's page; back to the view); row A's '+' after its blocks, row B's last; HOME: Home on the Split",
          u0 == "home:18" and u1 == "split:1" and u2 == "split:back" and u3 == "split:head" and u4 == "Split:0"
          and u5 == "split:head" and u6 == "split:add:a" and u7 == "split:add:b" and u8.startswith("pick:") and u9 == "home:18",
          f"{u0} {u1} {u2} {u3} {u4} {u5} {u6} {u7} {u8} {u9}")
    call("chain_extra", 3, BUF); nx3 = bytes(mu.mem_read(BUF, 1))[0]
    call("chain_extra", 6, BUF); nx6 = bytes(mu.mem_read(BUF, 1))[0]
    xp_ = call("chain_extra", 1, BUF); nx1 = bytes(mu.mem_read(BUF, 1))[0]
    nm_ = bytes(mu.mem_read(rd(xp_ & 0xFFFFFFFF), 8)).split(b"\0")[0].decode()      # (ui_param.name: the first word)
    check("app (build 83): a row block's page ends with Path, and Output where it can play stereo (Delay; not a "
          "factory OD/FX); the Cab: neither",
          nx1 == 1 and nx6 == 2 and nx3 == 0 and nm_ == "Path", f"{nx1} {nx6} {nx3} {nm_!r}")
    call("ui_select", 1); call("ui_hold"); mv0 = ustr()
    call("ui_input", 3, 0, 0); call("ui_input", 0, 1, 0); call("chain_normalize"); c_mv = reply("chain")
    check("app (build 83): Split view: hold moves a block; turning past row A's end puts it first in row B",
          mv0 == "move:0" and getf("row_drive") == 2 and c_mv == "chain free rev,split,eq,mod,drive,delay,delay2",
          f"{mv0} {c_mv!r} {getf('row_drive')}")
    mu.mem_write(sym["PF"] + 9, pf9)
    call("chain_remove", 18); c_rm = reply("chain")
    check("app (build 83): the Split removed: its rows' blocks stay where they were, in the main chain",
          c_rm == "chain free rev,eq,mod,drive,delay,delay2" and getf("row_eq") == 0 and getf("row_delay") == 0, c_rm)
    call("ui_input", 0, 0, 1)
    reply("chain fixed"); wr(sym["preset_cur"], pc_cur_)                       # (as before: no preset in use)
    for k_, v_ in (("s_exp_en", 0.0), ("s_exp_lo", 960.0), ("s_exp_hi", 3376.0)):
        wf(sym[k_], v_)
    wr(sym["hw_model"], 0); pd_clear(); call("pd_poll"); call("groups_order"); wr(G1, g1_0); setf("delay_mix", dm0); feed()
    for h in hk:
        mu.hook_del(h)

    # 9. DSP overload: the heaviest block that is on goes off first (Amp, then Cab, then Reverb ...)
    sovl = lambda v: mu.mem_write(sym["s_ovl"], struct.pack("<f", v))
    sovl(2.0)                                                 # (issue #49: Switch blocks off, the old way)
    setf("amp", 1); setf("cab", 1); setf("rev", 0)
    call("overload_relief"); a1, c1 = getf("amp"), getf("cab")
    call("overload_relief"); c2 = getf("cab")
    check("app: overload switches off the Amp first, then the Cab", a1 == 0 and c1 == 1 and c2 == 0, f"{a1} {c1} {c2}")
    # issue #49: Overload protection 0 Off: nothing goes off; 1 Lighten first: the Amp to Light (its model has Light
    # data), then a Cab longer than 21 ms to 21 ms, then blocks as before; no Light data, a short IR: blocks at once
    def returns(name, v):                                     # the firmware function returns v
        def h(uc, a, sz, d):
            uc.reg_write(UC_ARM_REG_R0, v); uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
        a0 = sym[name] & ~1
        hd = mu.hook_add(UC_HOOK_CODE, h, begin=a0, end=a0)
        mu.ctl_remove_cache(a0, a0 + 4)
        return hd
    sovl(0.0); setf("amp", 1); setf("cab", 1)
    call("overload_relief"); o0 = (getf("amp"), getf("cab"), um())
    sovl(1.0); setf("amp_mode", 0); setf("cab_len", 0)
    hl = [returns("light_loaded", 1), returns("ir_used", 2048)]
    call("overload_relief"); l1 = (getf("amp"), getf("amp_mode"), getf("cab_len"), um())
    call("overload_relief"); l2 = (getf("amp"), getf("cab"), getf("cab_len"), um())
    call("overload_relief"); l3 = (getf("amp"), getf("cab"))
    for h in hl: mu.hook_del(h)
    setf("amp", 1); setf("amp_mode", 0); setf("cab_len", 0)
    hl = [returns("light_loaded", 0), returns("ir_used", 1024)]
    call("overload_relief"); l4 = (getf("amp"), getf("amp_mode"), getf("cab_len"))
    for h in hl: mu.hook_del(h)
    check("app (issue #49): Overload protection Off: nothing goes off; Lighten first: the Amp to Fitted Filter, then the Cab to "
          "21 ms, then the Amp off; without Light data and with a short IR, the Amp off at once",
          o0 == (1.0, 1.0, "DSP overload") and l1 == (1.0, 1.0, 0.0, "DSP overload: Amp to Fitted Filter")
          and l2 == (1.0, 1.0, 2.0, "DSP overload: Cab length 21 ms") and l3 == (0.0, 1.0)
          and l4 == (0.0, 0.0, 0.0), f"{o0} {l1} {l2} {l3} {l4}")
    sovl(1.0); setf("amp", 1); setf("cab", 1); setf("amp_mode", 0); setf("cab_len", 0)
    # 8m. v61: the Tiny Stomp (model 3, tiny_setup): its footswitches (GPIO1_14 left, GPIO1_19 right) and knob press
    # (GPIO1_20) count presses; the Lite's other buttons, whose pins float low on the Tiny, never do; the knob turns on
    # GPIO1_21 (A) / GPIO1_17 (B), not the Lite's GPIO1_9 / 10; volume from ADC1 IN12; its outputs made outputs, its
    # inputs inputs; no expression pedal; then everything back as the Lite
    G1, G2, G3 = 0x401B8000, 0x401BC000, 0x401C0000
    t_save = [(a_, rd(a_)) for a_ in (G1, G1 + 4, G2, G2 + 4, G3)]
    bp0 = bytes(mu.mem_read(sym["bt_pin"], 8 * 7))
    sv0 = {k_: rd(sym[k_]) for k_ in ("bt_used", "enc_a", "enc_b", "vol_ch", "tiny", "hw_model", "bat_ch")}
    mu.mem_write(0x60010000, b"BOOT JME=3"); call("model_read"); wr(G1 + 4, 0x00200000)   # (GPIO1_21 an output, as the Lite)
    call("tiny_setup")
    gd1, gd2 = rd(G1 + 4), rd(G2 + 4)
    pres = lambda: list(mu.mem_read(sym["bt_presses"], 7))
    def tick(g1_, n_=10):
        wr(G1, g1_)
        for _ in range(n_):
            call("input_tick")
    wr(G2, 0); wr(G3, 0)                                   # (the Lite's button pins: low, as they float on the Tiny)
    tick(0xFFFFFFFF); p0 = pres()
    tick(0xFFFFFFFF & ~(1 << 14)); tick(0xFFFFFFFF); p1 = pres()
    tick(0xFFFFFFFF & ~(1 << 19)); tick(0xFFFFFFFF); p2 = pres()
    tick(0xFFFFFFFF & ~(1 << 20)); tick(0xFFFFFFFF); p3 = pres()
    tick(0xFFFFFFFF & ~(1 << 9)); tick(0xFFFFFFFF & ~(1 << 10)); tick(0xFFFFFFFF); p4 = pres()   # (the Lite's knob pins)
    d_ = lambda a_, b_: [(b_[i] - a_[i]) & 0xFF for i in range(7)]
    wr(sym["enc_steps"], 0)
    A_, B_ = 1 << 21, 1 << 17
    for g_ in (A_ | B_, B_, 0, A_):                        # A low (B high recorded), B low, A high: a step clockwise
        tick(0xFFFFFFFF & ~(A_ | B_) | g_, 1)
    cw = rd(sym["enc_steps"])
    for g_ in (A_, 0, B_, A_ | B_):                        # A low (B low recorded), B high, A high: counter-clockwise
        tick(0xFFFFFFFF & ~(A_ | B_) | g_, 1)
    ccw = (rd(sym["enc_steps"]) - cw) & 0xFFFFFFFF
    wr(sym["enc_steps"], 0)
    for g_ in (0xFFFFFFFF, 0xFFFFFFFF & ~(1 << 9), 0xFFFFFFFF & ~((1 << 9) | (1 << 10)), 0xFFFFFFFF & ~(1 << 10), 0xFFFFFFFF):
        tick(g_, 1)                                         # (the Lite's knob pins turning: nothing)
    lite_knob = rd(sym["enc_steps"])
    wf(sym["s_exp_en"], 2.0); ex_on = call("exp_here"); wf(sym["s_exp_en"], 0.0)
    check("app (v61): the Tiny Stomp (model 3): left / right footswitch and knob press count (GPIO1_14 / 19 / 20), the "
          "Lite's other buttons never (pins low), nor its knob pins; the knob turns on GPIO1_21 / 17; volume ADC1 IN12, "
          "the battery IN7 (v61b); "
          "outputs GPIO1_10 / 15 / 16, GPIO2_25; inputs 9 / 12 / 13 (build 122: the Exp / Ctrl jack) / 14 / 17 / 19 / 20 / 21 / 23; "
          "Jack forced to Expression: in use (build 122)",
          rd(sym["tiny"]) == 1 and d_(p0, p1) == [1, 0, 0, 0, 0, 0, 0] and d_(p1, p2) == [0, 1, 0, 0, 0, 0, 0]
          and d_(p2, p3) == [0, 0, 1, 0, 0, 0, 0] and d_(p3, p4) == [0] * 7
          and cw == 1 and ccw == 0xFFFFFFFF and lite_knob == 0 and rd(sym["vol_ch"]) == 12 and rd(sym["bat_ch"]) == 7
          and gd1 & 0x00018400 == 0x00018400 and gd1 & 0x00BA7200 == 0 and gd2 >> 25 & 1 and ex_on == 1,
          f"{d_(p0, p1)} {d_(p1, p2)} {d_(p2, p3)} {d_(p3, p4)} cw {cw} ccw {ccw:#x} lite {lite_knob} gdir {gd1:#x} {gd2:#x} exp {ex_on}")
    # build 93: a saved crash record, shown at start, goes away with the Tiny Stomp's own knob press (GPIO1_20), the
    # Lite's knob pin (GPIO2_24) floating low there (build 92 waited on it for ever: no screen change, no USB)
    mu.mem_write(BUF2, bytes(64)); call("crash_fill", BUF, 1, BUF2, 0); call("crash_save", BUF)
    saved_ = struct.unpack_from("<I", bytes(flash[0xF5A000:0xF5A004]))[0]
    knob_ = {"n": 0}
    def knob_read(uc, acc, a, size, v, d):                 # GPIO1_DR: released, pressed, then released again
        knob_["n"] += 1
        n_ = knob_["n"]
        wr(G1, 0xFFFFFFFF & ~(1 << 20) if 20 <= n_ < 40 else 0xFFFFFFFF)
    hk_ = mu.hook_add(UC_HOOK_MEM_READ, knob_read, begin=G1, end=G1 + 3)
    wr(G2, 0)                                              # (the Lite's knob pin: low, as it floats on the Tiny)
    call("crash_show_saved")
    mu.hook_del(hk_)
    gone_ = struct.unpack_from("<I", bytes(flash[0xF5A000:0xF5A004]))[0]
    check("app (build 93): on the Tiny Stomp a saved crash record goes away with its own knob press (GPIO1_20), not "
          "the Lite's pin (low there)", saved_ == 0x3243534F and knob_["n"] >= 40 and gone_ == 0xFFFFFFFF,
          f"saved {saved_:#x} reads {knob_['n']} after {gone_:#x}")
    # 8n. v62: knob only (the Tiny): Settings shows Menu after Footswitches, not Buttons / Footswitch lights; Home's
    # menu icon (after the preset name) opens the menu; a row picked closes it, then does it; a hold is Back (Home: the
    # menu; a block tile: still moves it); the Name page's hold: Store / Delete letter / Back to the list (on its slot);
    # Settings > Menu > Footswitches in menus: as on Home (default), left Back / right Home, left Back / right a press
    call("groups_order"); tgn = gcards(); tfs_n = mu.mem_read(sym["groups"] + 8, 1)[0]; tkb_p = gfield(1, 4)
    call("prefs_apply"); call("ui_set_menu", sym["menu_page"]); call("ui_home_button")
    call("ui_input", -30, 0, 0); k1 = ustr()               # (v62b: the menu icon first, left of the name)
    call("ui_input", 0, 1, 0); k2 = ustr()
    call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); kgo = rd(sym["menu_go"])
    wr(sym["menu_go"], 0); call("ui_home_button"); k3 = ustr()
    call("menu_do", 1); k4 = ustr()
    call("ui_input", 0, 1, 0); k5 = ustr()                  # a slot -> the Name page
    kw = call("ui_wants_hold"); call("ui_hold"); k6 = ustr()
    call("ui_input", 2, 0, 0); call("ui_input", 0, 1, 0); k7 = ustr()
    call("ui_hold"); k8 = ustr()                            # the save list: Back -> Home
    call("ui_hold"); k9 = ustr(); call("ui_hold"); k10 = ustr()   # Home (on the icon): the menu; again: Back
    call("ui_input", 5, 0, 0); kt = ustr(); call("ui_hold"); k11 = ustr(); call("ui_input", 0, 0, 1); k11b = ustr()
    call("ui_home_button"); call("menu_do", 0); k12 = ustr()
    kfs0 = rd(sym["s_ko_fs"]); kfm0 = call("fs_menus", 0)
    wf(sym["s_ko_fs"], 1.0); fsi(1, 0, 1, 50000); fsi(0, 0, 0, 50100); k13 = ustr()
    call("menu_do", 0); call("ui_input", 0, 1, 0); fsi(0, 1, 2, 50200); fsi(0, 0, 0, 50300); k14 = ustr()
    wf(sym["s_ko_fs"], 2.0); call("menu_do", 0); fsi(0, 1, 2, 50400); fsi(0, 0, 0, 50500); k15 = ustr()
    kfh = call("fs_menus", 0); k16 = ustr()
    wf(sym["s_ko_fs"], 0.0); call("ui_home_button")
    # v62b: the Back button: a knob stop above the first row (lists, Settings, the menu, a picker, a block page)
    call("menu_do", 0); call("ui_input", -1, 0, 0); kb1 = ustr(); call("ui_input", 0, 1, 0); kb2 = ustr()
    lh0 = rf(sym["s_list_hold"]); wf(sym["s_list_hold"], 0.0); call("prefs_apply")   # (a press opens a list)
    call("menu_do", 0); call("ui_input", 0, 1, 0); call("ui_input", 0, 1, 0); call("ui_input", -9, 0, 0); kb3 = ustr()
    call("ui_input", 0, 1, 0); kb4 = ustr(); call("ui_home_button"); wf(sym["s_list_hold"], lh0); call("prefs_apply")
    call("ui_block_button", 4, 0); call("ui_input", -3, 0, 0); kb5 = ustr(); call("ui_input", 0, 1, 0); kb6 = ustr()
    call("ui_home_button"); call("ui_input", -30, 0, 0); call("ui_input", 0, 1, 0); call("ui_input", -1, 0, 0)
    kb7 = ustr(); call("ui_input", 0, 1, 0); kb8 = ustr()
    call("menu_do", 1); call("ui_input", -9, 0, 0); kb9 = ustr(); call("ui_input", 0, 1, 0); kb10 = ustr()
    check("app (v62b): knob only: Back, a knob stop above the first row: Settings, a picker, a block page, the menu, the "
          "save list; pressed: back",
          kb1 == "settings:back" and kb2 == kt and kb3 == "pick:back" and kb4 == "settings:0.1" and kb5.endswith(":back")
          and kb6 == "home:4" and kb7 == "menu:back" and kb8 == "home:menu" and kb9 == "save:back" and kb10 == "home:menu",
          f"{kb1} {kb2} {kb3} {kb4} {kb5} {kb6} {kb7} {kb8} {kb9} {kb10}")
    call("ui_home_button")
    # build 111: knob only: a double press on Home opens the menu (Knob and Buttons > Double Press Opens It, on): the
    # first press acts at once, a second within 400 ms goes back Home and opens the menu; later, or off: a press
    kp_ = lambda t_: (wr(sym["rem_press"], 1), call("knob_input", t_))
    call("ui_input", 1, 0, 0); d0 = ustr()                  # (Home, on the preset name)
    kp_(100000); d1 = ustr(); kp_(100200); d2 = ustr()
    call("ui_home_button"); call("ui_input", -30, 0, 0); call("ui_input", 1, 0, 0)
    call("ui_home_button"); call("ui_input", -30, 0, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0); d6 = ustr()
    call("ui_home_button"); call("ui_input", -30, 0, 0); call("ui_input", 1, 0, 0)
    kp_(101000); d3 = ustr(); kp_(101600); d4 = ustr()      # (the second too late: a press in the list)
    call("ui_home_button"); call("ui_input", -30, 0, 0); call("ui_input", 1, 0, 0); call("ui_input", 0, 1, 0)
    call("ui_input", 0, 1, 0); d5 = ustr()
    call("ui_home_button"); call("ui_input", -30, 0, 0); call("ui_input", 1, 0, 0)
    wf(sym["s_ko_dbl"], 0.0); kp_(102000); d7 = ustr(); kp_(102100); d8 = ustr(); wf(sym["s_ko_dbl"], 1.0)
    call("ui_home_button")
    check("app (build 111): knob only: a press on Home acts at once; a second within 400 ms goes back Home and opens "
          "the menu; later, or with Double Press Opens It off, it's a press",
          d0.startswith("home:") and d1 == d6 != d0 and d2.startswith("menu:") and d3 == d6 and d4 == d5
          and d7 == d6 and d8 == d5, f"{d0} {d1} {d2} {d6} {d3} {d4} {d5} {d7} {d8}")
    check("app (v62; build 104): knob only (the Tiny): Settings: Knob and Buttons has the menu's rows, not the buttons'; "
          "Footswitches without Footswitch Lights; Expression Pedal (build 122: its Exp / Ctrl jack); Home's menu "
          "icon opens the menu, a row closes it and does it (Save: the save list); a hold is Back (the Name page: Store / "
          "Delete letter / Back to the list, on its slot; Home: the menu; a block tile: moves it); Footswitches in "
          "menus: as on Home by default, left Back / right Home, right a press",
          tgn[:2] == ["Footswitches", "Knob and Buttons"] and "Expression Pedal" in tgn and tfs_n == 15
          and tkb_p == sym["g_kb_tiny"]
          and k1 == "home:menu" and k2 == "menu:0" and kgo == 3 and k3 == "home:menu" and k4.startswith("save:")
          and k5 == "name:0" and kw == 1 and k6 == "pick:0" and k7 == k4 and k8 == "home:menu" and k9 == "menu:0"
          and k10 == "home:menu" and kt.startswith("home:") and kt[5:].isdigit() and k11.startswith("move:")
          and k11b == kt and k12 == "settings:0" and kfs0 == 0 and kfm0 == 0 and k13 == kt
          and k14 == kt and k15 == "settings:0.1" and kfh == 1 and k16 == "settings:0",
          f"{tgn[:3]} {k1} {k2} {kgo} {k3} {k4} {k5} {kw} {k6} {k7} {k8} {k9} {k10} {kt} {k11} {k11b} {k12} {kfs0} {kfm0} "
          f"{k13} {k14} {k15} {kfh} {k16}")
    mu.mem_write(sym["bt_pin"], bp0)
    for k_, v_ in sv0.items():
        wr(sym[k_], v_)
    for a_, v_ in t_save:
        wr(a_, v_)
    call("ble_set_power_pin", G2, 10)
    tick(rd(G1), 10)
    call("groups_order"); call("prefs_apply"); call("ui_set_menu", 0); call("ui_home_button")   # (v62: the Lite again)
    call("ui_input", -30, 0, 0); call("ui_input", 1, 0, 0); kl = ustr(); klh = call("ui_wants_hold")
    call("ui_sys_button"); klb = (mu.mem_read(sym["groups"] + 8, 1)[0], gfield(1, 4)); call("ui_input", -1, 0, 0)
    klbk = ustr(); call("ui_sys_button")
    check("app (v62): the Lite: no menu icon (the gear or the scenes after the name), no hold on Home's gear, Settings as before "
          "(Footswitch Lights, the buttons' rows), no Back stop", klbk == "settings:0" and kl in ("home:gear", "home:scenes")
          and klh == 0 and klb == (17, sym["g_kb"]), f"{kl} {klh} {klb} {klbk}")

    # 8z. v73: the Light amp: its data in a NAM slot's last 4 KB (datawrite: tools/oslink.py light), used only with the
    # model it was made for; the Amp's Mode plays it (amp_light_run), Native without it (its label says so); a new
    # preset, and an Amp / Cab added to a free chain, take Settings > Amp and Cab's defaults; a saved preset keeps its own
    def light_blob(model_crc):                        # (dsp/nam_light.h: unit taps, a 4-segment line)
        body = struct.pack("<I2H4fI", model_crc, 1, 1, 1 / 32767, 1 / 32767, 1.0, 0.0, 4)
        body += struct.pack("<5f", -0.5, -0.25, 0.0, 0.25, 0.5) + struct.pack("<2h", 32767, 32767)
        return (b"OSLT" + struct.pack("<3I", 1, 16 + len(body), zlib.crc32(body)) + body).ljust(4096, b"\xff")
    lstr = lambda a_: bytes(mu.mem_read(a_, 24)).split(b"\0")[0].decode()
    lab1 = lambda: "shown" if call("amp_engine_shown") else "hidden"
    def lwrite(off_, data_):                          # (as 'datawrite' after its bytes arrived)
        mu.mem_write(sym["rx_buf"], data_)
        wr(upa + 4, len(data_)); wr(upa + 8, len(data_)); wr(upa + 12, zlib.crc32(data_)); wr(upa + 24, off_ + 1)
        e_ = call("accept_datawrite"); wr(upa + 24, 0)
        return lstr(e_) if e_ else "ok"
    run_ = lambda: fl(sym["amp_light_run"])
    upload(img2); cmd("save 7")
    S7 = LO + 6 * 0x4000
    wf(sym["amp_model"], 6.0); wf(sym["amp_mode"], 1.0); call("pk_update", pk_nam)
    l0, lb0, r0 = call("light_loaded"), lab1(), run_()
    dw1 = lwrite(S7 + 0x3000, light_blob(zlib.crc32(blob2) & 0xFFFFFFFF))
    call("pk_update", pk_nam)
    l1, lb1, r1 = call("light_loaded"), lab1(), run_()
    wf(sym["amp_mode"], 0.0); call("amp_sync"); r2 = run_()
    wf(sym["amp_mode"], 1.0); call("amp_sync"); r3 = run_()
    dw2 = lwrite(S7 + 0x3000, light_blob((zlib.crc32(blob2) ^ 1) & 0xFFFFFFFF))
    call("pk_update", pk_nam)
    l2, lb2, r4 = call("light_loaded"), lab1(), run_()
    check("app (v73): a fitted filter written to a model's slot loads with it (the Engine row shows; Fitted Filter "
          "plays it; Native at once); one made for another model is ignored: no Engine row, Native plays",
          (l0, lb0, r0) == (0, "hidden", 0.0) and dw1 == "ok" and (l1, lb1, r1) == (1, "shown", 1.0)
          and r2 == 0.0 and r3 == 1.0 and dw2 == "ok" and (l2, lb2, r4) == (0, "hidden", 0.0)
          and lstr(call("amp_mode_label", 0)) == "Native NAM A2 Lite" and lstr(call("amp_mode_label", 1)) == "Fitted Filter",
          f"{l0} {lb0!r} {r0} {dw1} {l1} {lb1!r} {r1} {r2} {r3} {dw2} {l2} {lb2!r} {r4}")
    # the Cab's Length row: Full with the IR's own length, then only the lengths shorter than the IR; a view of cab_len
    mu.mem_write(BUF, ir_blob); call("ir_load_at", 0, BUF, len(ir_blob))     # (1000 samples: 21 ms)
    wf(sym["cab_len"], 0.0); call("cab_len_rows")
    n1_, f1_ = call("cab_len_rows_n"), lstr(call("cab_len_ui_label", 0)); l1_ = lstr(call("cab_len_ui_label", 1))
    wf(sym["cab_len_ui"], 1.0); call("cab_len_rows"); c1_ = fl(sym["cab_len"])
    call("amp_sync"); u1_ = call("ir_used")
    wf(sym["cab_len"], 2.0); call("cab_len_rows"); r1_ = fl(sym["cab_len_ui"])
    long_ = b"OSIR" + struct.pack("<IIf", 1, 4096, 48000.0) + struct.pack("<4096f", *[(0.999 ** i) * (1 if i % 3 else -1) for i in range(4096)])
    mu.mem_write(BUF, long_); call("ir_load_at", 0, BUF, len(long_)); call("cab_len_rows")
    n2_, f2_, r2_ = call("cab_len_rows_n"), lstr(call("cab_len_ui_label", 0)), fl(sym["cab_len_ui"])
    check("app (v73): Cab Length row: 'Full (21 ms)', then only 11 / 5 ms for a 1000-sample IR (turning it sets cab_len, "
          "the IR plays 512 samples); a stored 21 ms shows as Full there; a 4096-sample IR: 'Full (85 ms)' and all five",
          (n1_, f1_, l1_, c1_, u1_, r1_) == (3, "Full (21 ms)", "11 ms", 3.0, 512, 0.0) and (n2_, f2_, r2_) == (5, "Full (85 ms)", 2.0),
          f"{n1_} {f1_!r} {l1_!r} {c1_} {u1_} {r1_} {n2_} {f2_!r} {r2_}")
    wf(sym["cab_len"], 0.0); call("cab_len_rows"); call("amp_sync"); call("ir_unload_at", 0)
    used_ = list(mu.mem_read(sym["preset_used"], 100))
    old_ = used_.index(1) if 1 in used_ else -1
    new_ = max(i_ for i_ in range(100) if not used_[i_])
    wf(sym["s_def_amp"], 1.0); wf(sym["s_def_cab"], 3.0)
    pl_ = call("p_load", old_) if old_ >= 0 else -1
    om_, oc_ = fl(sym["amp_mode"]), fl(sym["cab_len"])
    pc_ = call("p_create", new_, 1)
    nm_, nc_ = fl(sym["amp_mode"]), fl(sym["cab_len"])
    wf(sym["amp_mode"], 0.0); wf(sym["cab_len"], 0.0)
    a2_ = call("chain_add", 2, 0); a3_ = call("chain_add", 3, 0)
    am_, ac_ = fl(sym["amp_mode"]), fl(sym["cab_len"])
    check("app (v73): Settings > Amp and Cab: a new preset and an Amp / Cab added take the defaults (Light, 11 ms); a "
          "saved preset without the keys loads Native, Full",
          pl_ == 0 and (om_, oc_) == (0.0, 0.0) and pc_ == 0 and (nm_, nc_) == (1.0, 3.0) and a2_ == 2 and a3_ == 3
          and (am_, ac_) == (1.0, 3.0), f"{pl_} {om_} {oc_} {pc_} {nm_} {nc_} {a2_} {a3_} {am_} {ac_}")
    # build 139: a second Amp and Cab (instances 19, 20): added after the first, with its model / IR and Settings > Amp
    # and Cab's defaults; loaded into NAM / IR engine 1 while in the chain; a third is refused; Amps and Cabs can go in
    # the Split's rows
    s32_ = lambda v_: v_
    xt_ = lambda i_: fl(sym["x_type"] + 4 * i_)
    xk_ = lambda i_, j_: fl(sym["xk"] + 4 * (16 * i_ + j_))
    pos_ = lambda b_: fl(sym["chain_pos"] + 4 * b_)
    row_ = lambda b_: fl(sym["chain_row"] + 4 * b_)
    pn2, pi2 = sym["pk_nam2"], sym["pk_ir2"]
    eng1 = lambda pk_: rd(pk_ + 92) < 0x80000000 and rd(pk_ + 96) == 0   # (struct picker: loaded 92, err 96)
    m2a, m2b = int(eng1(pn2)), int(eng1(pi2))
    b2_ = s32_(call("chain_add", 2, 0)); b3_ = s32_(call("chain_add", 3, 0)); b4_ = s32_(call("chain_add", 2, 0))
    am2, cm2 = xt_(11), xt_(12)
    md2, ln2 = xk_(11, 2), xk_(12, 3)
    for pk_ in (pn2, pi2): call("pk_groups", pk_); call("pk_update", pk_)
    m2c, m2d = int(eng1(pn2)), int(eng1(pi2))
    sp_ = s32_(call("chain_add", 9, 0)); call("chain_remove", 20); c2r = s32_(call("chain_add", 3, 2)); a2r = row_(20)
    call("chain_remove", 3); c1r = s32_(call("chain_add", 3, 3)); a1r = row_(3)
    check("app (build 139): a second Amp and Cab (19, 20) come after the first, with its model / IR and the default "
          "engine / length; engine 1 loads them once they're in the chain; a third Amp is refused; a Cab can go in "
          "the Split's row A and B",
          (m2a, m2b) == (0, 0) and (b2_, b3_, b4_) == (19, 20, -1) and am2 == fl(sym["amp_model"]) and cm2 == fl(sym["cab_ir"])
          and (md2, ln2) == (1.0, 3.0) and m2c == 1 and m2d == 1 and sp_ == 18 and (c2r, a2r) == (20, 1.0)
          and (c1r, a1r) == (3, 2.0),
          f"{m2a} {m2b} {b2_} {b3_} {b4_} {am2} {cm2} {md2} {ln2} {m2c} {m2d} {sp_} {c2r} {a2r} {c1r} {a1r}")
    for b_ in (19, 20, 18, 3): call("chain_remove", b_)
    cmd(f"preset_delete {new_ + 1}")
    wf(sym["s_def_amp"], 0.0); wf(sym["s_def_cab"], 0.0); wf(sym["amp_mode"], 0.0); wf(sym["cab_len"], 0.0)
    # build 139: 'slotname 7 <name>' renames slot 7 in place: only its first 4 KB sector is rewritten, so the model
    # and the fitted filter in its last sector stay; an empty slot, a bad number or no name: an error, nothing written
    before7 = bytes(flash[S7:S7 + 0x4000])
    st["ops"].clear()
    rn1 = reply("slotname 7 Renamed Amp | Crunch")
    ops_rn = list(st["ops"])
    lab7 = label(pk_nam, 6)
    st["ops"].clear()
    rn2 = reply("slotname 8 Nothing Here"); rn3 = reply("slotname 7 ir Nope"); rn4 = reply("slotname 101 X"); rn5 = reply("slotname 7")
    check("app (build 139): 'slotname 7 <name>' renames slot 7 in place (first sector only: the model and its fitted "
          "filter stay); an empty slot, IR slot 7 (empty), slot 101 and no name are refused, nothing written",
          lab7 == "7 Renamed Amp | Crunch"
          and ops_rn and all(S7 <= a_ and a_ + n_ <= S7 + 0x1000 for _, a_, n_, _w in ops_rn)
          and bytes(flash[S7 + 72:S7 + 0x4000]) == before7[72:] and bytes(flash[S7:S7 + 24]) == before7[:24]
          and bytes(flash[S7 + 24:S7 + 72]).rstrip(b"\0") == b"Renamed Amp | Crunch"
          and not st["ops"] and label(pk_nam, 7) == "8 (empty)" and label(pk_nam, 6) == lab7,
          f"{rn1} {lab7!r} {ops_rn} {rn2} {rn3} {rn4} {rn5} {st['ops']}")
    # build 163 (#98) Normalize: the Amp's level match = the file's (-18 - loudness) + its model's Normalize (by the slot
    # header's CRC, in its sector 0x00F5C000). Learn Normalize ends after 8 s of playing (the DSP's totals, written
    # here as the audio interrupt would) and sets it; turning it applies at once and saves once it rests 1 s; 0 dB
    # drops the entry; both Amps playing the model follow; a double press resets it to 0; a model change or 30 s
    # without playing stops learning
    LVL = 0x00F5C000
    LRN = sym["_ZN12_GLOBAL__N_1L5learnE"]                # (struct AmpLearn: on, two filters, e_in 36, e_out 40, n 44)
    NZ = sym["amp_nz"]
    nd_ = lambda: fl(sym["amp_norm_db"])
    eng_ = lambda: bytes(mu.mem_read(sym["lv_eng"], 1))[0]
    def rows_():                                      # the Amp page's row names
        a_ = call("amp_variant", BUF); n_ = bytes(mu.mem_read(BUF, 1))[0]
        return [lstr(rd(a_ + 28 * i_)) for i_ in range(n_)]
    def played(g_db):                                 # 8 s counted, the model's gain g_db
        mu.mem_write(LRN + 36, struct.pack("<ffI", 1.0, 10 ** (g_db / 10), 8 * 48000))
    def entries():                                    # magic, version, the entries (and the level they are at: lvl_at_())
        h_ = bytes(flash[LVL:LVL + 20])
        n_ = struct.unpack("<I", h_[8:12])[0] if h_[:4] == b"OSLV" else 0
        return h_[:4], struct.unpack("<I", h_[4:8])[0], [struct.unpack("<If", bytes(flash[LVL + 20 + 8 * i_:LVL + 28 + 8 * i_])) for i_ in range(min(n_, 8))]
    lvl_at_ = lambda: struct.unpack("<f", bytes(flash[LVL + 16:LVL + 20]))[0]
    later = lambda ms_: wr(sym["main_ms"], rd(sym["main_ms"]) + ms_)
    hk_lv = [stub("usb_write", grab_write)]
    wf(sym["amp_model"], 6.0); wf(sym["amp_on"], 1.0); call("pk_update", pk_nam)
    crc7 = struct.unpack("<I", bytes(flash[S7 + 16:S7 + 20]))[0]
    file7 = -18 - struct.unpack("<f", bytes(flash[S7 + 20:S7 + 24]))[0]
    lv0, nd0, rw0 = reply("normalize"), nd_(), rows_()
    st["ops"].clear()
    lv1 = reply("normalize 1 learn"); e1_ = eng_()
    played(-6.0); call("lv_poll")
    ops_l, m1_ = list(st["ops"]), um()
    nz1, nd1, lv2, en1 = fl(NZ), nd_(), reply("normalize"), entries()
    wr(sym["lvl_n"], 0); call("lvl_init"); wf(NZ, 0.0)   # (as after a restart: the sector read, the model loaded again)
    wr(pk_nam + 88, rd(pk_nam + 88) + 1); call("pk_update", pk_nam)   # (struct picker: slot_gen 88)
    nz2 = fl(NZ)
    check("app (build 163): Normalize: 0 dB (the file's level match) until set; Learn Normalize with 8 s of playing at "
          "-6 dB gain sets the level match to 5.8 + 6 = 11.8 dB (Normalize = 9.8 - the file's), saved in its own sector, "
          "kept after a restart; the Amp page's last rows: Normalize, Learn Normalize",
          lv0.startswith("amp1 file=%.1f normalize=0.0 learning=- crc=%d " % (file7, crc7)) and abs(nd0 - file7) < 1e-4
          and rw0[-2:] == ["Normalize", "Learn Normalize"]
          and lv1 == "ok normalize learning" and e1_ == 0 and abs(nd1 - 11.8) < 1e-4 and abs(nz1 - (11.8 - file7)) < 1e-4
          and "normalize=%.1f learning=-" % (11.8 - file7) in lv2 and m1_.startswith("Normalize learned: +")
          and ops_l and all(LVL <= a_ and a_ + n_ <= LVL + 0x1000 for _, a_, n_, _w in ops_l)
          and en1[:2] == (b"OSLV", 3) and lvl_at_() == 0.0 and len(en1[2]) == 1 and en1[2][0][0] == crc7 and abs(en1[2][0][1] - nz1) < 1e-6
          and abs(nz2 - nz1) < 1e-6,
          f"{lv0!r} {nd0} {rw0} {lv1!r} {e1_} {nd1} {nz1} {lv2!r} {m1_!r} {ops_l[:2]} {en1} {nz2}")
    # turned on the pedal: used at once (both Amps, the second plays the same model), saved once it rests
    crc2_ = rd(sym["amp_crc"] + 4)
    st["ops"].clear()
    wf(NZ, 3.0); call("lv_poll")
    nd3, nz2b, ops_a = nd_(), fl(NZ + 4), list(st["ops"])
    later(1100); call("lv_poll")
    ops_b, en3, m3a_ = list(st["ops"]), entries(), um()
    ok_def = call("ctl_default", NZ, BUF); def_ = fl(BUF)
    wf(NZ, 0.0); call("lv_poll"); later(1100); call("lv_poll"); en4, nd4 = entries(), nd_()
    check("app (build 163): Normalize turned to +3 dB: the level match follows at once (the second Amp too, same model), "
          "saved 1 s after it rests (a message says: to the model); a double press's default is 0 dB; 0 dB drops the entry",
          abs(nd3 - (file7 + 3.0)) < 1e-4 and (crc2_ != crc7 or abs(nz2b - 3.0) < 1e-6) and not ops_a and ops_b
          and m3a_ == "Normalize saved to the model (all presets)"
          and en3[2] == [(crc7, 3.0)] and ok_def == 1 and def_ == 0.0 and en4[2] == [] and abs(nd4 - file7) < 1e-4,
          f"{nd3} {crc2_} {nz2b} {ops_a} {len(ops_b)} {en3} {m3a_!r} {ok_def} {def_} {en4} {nd4}")
    # USB: set, back to 0; stopped: a model change, 30 s without playing, 'stop'; refused: no Amp 3, the Amp off
    u1_ = reply("normalize 1 -2.5"); nd5 = nd_(); en5a = entries(); later(1100); call("lv_poll"); en5, nz5 = entries(), fl(NZ)
    u2_ = reply("normalize 1 +0"); later(1100); call("lv_poll"); en6 = entries()
    reply("normalize 1 learn"); wr(sym["amp_crc"], crc7 ^ 1); call("lv_poll"); s1_, m2_ = eng_(), um()
    wr(sym["amp_crc"], crc7)
    reply("normalize 1 learn"); later(31000); call("lv_poll"); s2_, m3_ = eng_(), um()
    reply("normalize 1 learn"); mu.mem_write(LRN + 44, struct.pack("<I", 4 * 48000))   # (half way)
    mu.mem_write(BUF, b"\0" * 64); call("nz_status", BUF); stl_ = bytes(mu.mem_read(BUF, 64)).split(b"\0")[0].decode()
    s3_ = reply("normalize 1 stop"); s4_ = eng_(); on_ = bytes(mu.mem_read(LRN, 1))[0]
    mu.mem_write(BUF, b"\0" * 64); call("nz_status", BUF); stl2_ = bytes(mu.mem_read(BUF, 64)).split(b"\0")[0].decode()
    e3_ = reply("normalize 3 learn")
    wf(sym["amp_on"], 0.0); e4_ = reply("normalize 1 learn"); wf(sym["amp_on"], 1.0)
    check("app (build 163): 'normalize 1 -2.5' sets it (used at once, saved once it rests 1 s, as the knob), '+0' drops it; Learn Normalize stops when the model "
          "changes, after 30 s without playing and on 'stop' (the DSP no longer measures); Amp 3 and an Amp that is "
          "off are refused; the status line's nz= nz_learn= (for the Manager)",
          u1_ == "ok normalize" and abs(nd5 - (file7 - 2.5)) < 1e-4 and en5a[2] == [] and en5[2] == [(crc7, -2.5)] and nz5 == -2.5 and u2_ == "ok normalize" and en6[2] == []
          and s1_ == 0xFF and m2_ == "Learn Normalize stopped: the model changed" and s2_ == 0xFF
          and m3_ == "Learn Normalize stopped: nothing played" and s3_ == "ok normalize stopped" and s4_ == 0xFF
          and on_ == 0 and e3_.startswith("err normalize") and e4_ == "err normalize Turn the Amp on first"
          and stl_ == " nz=0.0,0.0 nz_learn=1:50" and stl2_ == " nz=0.0,0.0 nz_learn=-",
          f"{u1_!r} {en5} {nz5} {u2_!r} {en6} {s1_} {m2_!r} {s2_} {m3_!r} {s3_!r} {s4_} {on_} {e3_!r} {e4_!r} {stl_!r} {stl2_!r}")
    # Settings > Sound > Normalize Level: changed, it waits for the setting to rest 1 s, then every model's Normalize
    # moves by the change (one landing on 0 dB: dropped) and the table keeps the level; a learn aims 1 dB louder per dB
    other_ = crc7 ^ 0x55
    reply("normalize 1 1.5"); later(1100); call("lv_poll"); from unicorn.arm_const import UC_ARM_REG_S0
    def lvl_put_(c_, d_):                             # (a float argument: in s0, hard-float)
        mu.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", d_))[0]); return call("lvl_put", c_)
    lvl_put_(other_, -1.0); en6b = entries()
    SNZ = sym["s_nz_level"]
    st["ops"].clear(); wf(SNZ, 1.0); call("lv_poll"); later(500); call("lv_poll"); ops_w = list(st["ops"])
    later(600); call("lv_poll")
    en7, at7, nz7, nd7 = entries(), lvl_at_(), fl(NZ), nd_()
    reply("normalize 1 learn"); played(-6.0); call("lv_poll"); nz8 = fl(NZ)
    wr(sym["lvl_n"], 0); call("lvl_init"); at8 = fl(sym["lvl_at"])
    check("app (build 163): Normalize Level +1 dB: after it rests 1 s every model's Normalize moves 1 dB (+1.5 -> +2.5, "
          "-1 -> 0: dropped), the level match follows at once, the table keeps the level; a learn then aims 1 dB louder",
          en6b[2] == [(crc7, 1.5), (other_, -1.0)] and not ops_w and en7[2] == [(crc7, 2.5)] and at7 == 1.0 and nz7 == 2.5 and abs(nd7 - (file7 + 2.5)) < 1e-4
          and abs(nz8 - (12.8 - file7)) < 1e-4 and at8 == 1.0,
          f"{en6b} {ops_w[:1]} {en7} {at7} {nz7} {nd7} {nz8} {at8}")
    # build 165's table (version 2: no level, entries at 16; its target 2 dB lower) is read as at -2 dB, so at Normalize
    # Level 0 its models move up 2 dB once
    old_ = bytearray(b"\xff" * 0x1000)
    ent_ = struct.pack("<If", crc7, 1.5)
    old_[:16] = b"OSLV" + struct.pack("<III", 2, 1, zlib.crc32(ent_) & 0xFFFFFFFF); old_[16:24] = ent_
    flash[LVL:LVL + 0x1000] = old_
    wf(SNZ, 0.0); wf(sym["nzl_seen"], 0.0)
    wr(sym["lvl_n"], 0); call("lvl_init"); at9, n9 = fl(sym["lvl_at"]), rd(sym["lvl_n"])
    call("lv_poll"); later(1100); call("lv_poll")
    en10, nz10 = entries(), fl(NZ)
    check("app (build 163): build 165's Normalize table (version 2) is read as at -2 dB: at Normalize Level 0 its models "
          "move up 2 dB once (+1.5 -> +3.5), saved as version 3",
          at9 == -2.0 and n9 == 1 and en10[:2] == (b"OSLV", 3) and en10[2] == [(crc7, 3.5)] and lvl_at_() == 0.0 and nz10 == 3.5,
          f"{at9} {n9} {en10} {nz10}")
    reply("normalize 1 0")
    for h in hk_lv:
        mu.hook_del(h)
    # build 139: 'upload .. keep' and 'save N keep' leave the Amp's pick alone; without keep they select, as before
    wf(sym["amp_model"], 6.0)
    wr(up + 32, 1); k1 = upload(img2); p1 = fl(sym["amp_model"]); wr(up + 32, 0)
    cmd("save 9 keep"); p2 = fl(sym["amp_model"])
    k3 = upload(img2); p3 = fl(sym["amp_model"])
    cmd("save 10"); p4 = fl(sym["amp_model"])
    check("app (build 139): 'upload .. keep' and 'save 9 keep' keep the Amp's model (slot 7); a plain upload selects "
          "the USB entry and a plain 'save 10' slot 10, as before",
          (k1, p1, p2, k3, p3, p4) == ("", 6.0, 6.0, "", 100.0, 9.0), f"{k1!r} {p1} {p2} {k3!r} {p3} {p4}")
    cmd(f"upload {len(img2)} 5 keep"); kp1 = rd(up + 32); cmd(f"upload {len(img2)} 5"); kp2 = rd(up + 32); wr(up, 0)
    check("app (build 139): the 'upload' command takes 'keep' after the CRC", (kp1, kp2) == (1, 0), f"{kp1} {kp2}")
    cmd("delete 9"); cmd("delete 10"); wf(sym["amp_model"], 6.0)
    cmd("delete 7"); call("amp_sync")

    diff = [i for i in range(0, 0x1000000, 0x1000) if flash[i:i + 0x1000] != FLASH0[i:i + 0x1000]]
    check("app: presets: nothing outside the writable ranges changed", all(inside(i) for i in diff))
    check("display (v35): the framebuffer works and the DMA passed its start-up check", fb_on == 1 and rd(sym["lcd_st"]) == 1)
    check(f"display (v35): after each of {panel['checks']} UI calls the panel equals the framebuffer (only changes "
          f"sent, by DMA: {panel['dma'][0]} transfers, {panel['dma'][1]} pixels)", panel["checks"] > 100 and not panel["bad"],
          "; ".join(panel["bad"]))
    # 8h. v77: installed effect modules (drivers/fxstore.c, apps/v7-ui/fxtypes.h): fxput / fxlist / fxinfo / fxdel /
    # fxrestore in the store's own flash range; a block's type holds an installed module's number (presets, scenes,
    # USB); the Type row lists it after the factory types; a module that isn't there shows as Missing
    HDR1, HDR2 = "<IHHIIIIIIIIIIIBBBB24s", "<IHHIIIIIIIIIIIBBBB24s24s16sHHI"
    def osfx2(f, id_, name=None, ver=1, fmt=2, abi=2):    # a module file in format 2, from a factory one (1 or 2)
        h = list(struct.unpack_from(HDR1, f))
        body = f[80:] if h[1] == 1 else f[128:]
        if name: h[18] = name.encode()[:23]
        h[1], h[2] = fmt, abi
        out = bytearray(struct.pack(HDR2, *h, id_.encode(), b"Test", ver, 0, 0) + body)
        struct.pack_into("<II", out, 8, len(out), 0)
        struct.pack_into("<I", out, 12, zlib.crc32(out) & 0xFFFFFFFF)
        return bytes(out)
    fxdir = Path(elf_path).parent / "fxmods"
    UP = sym["up"]                                         # {int active; u32 len, got, crc, last_ms; int ble; u32 dw; int fx}
    def fxput(f, crc=None):
        mu.mem_write(sym["rx_buf"], f)
        wr(UP + 4, len(f)); wr(UP + 8, len(f)); wr(UP + 12, zlib.crc32(f) & 0xFFFFFFFF if crc is None else crc); wr(UP + 28, 1)
        e = call("accept_fxput", BUF)
        return bytes(mu.mem_read(BUF, e - BUF)).decode()
    fxraw = bytearray()
    def grab_fx(uc):
        a_, b = uc.reg_read(UC_ARM_REG_R0), b""
        while b"\0" not in b:
            b += bytes(uc.mem_read(a_ + len(b), 64))
        fxraw.extend(b.split(b"\0")[0])
    def fxcmd(c_):
        fxraw.clear()
        hk_ = stub("usb_write", grab_fx)
        cmd(c_)
        mu.hook_del(hk_)
        return bytes(fxraw).decode().strip()
    def fxinfo(i):
        return dict(t.split("=", 1) for t in fxcmd(f"fxinfo {i}").split()[1:] if "=" in t)
    def fnv(id_):
        h = 2166136261
        for ch in id_.encode(): h = ((h ^ ch) * 16777619) & 0xFFFFFFFF
        return 0x800000 | (h & 0x7FFFFF)
    wr(sym["flash_ok"], 1)
    for a_ in range(LO3, HI3, 0x1000): flash[a_:a_ + 0x1000] = b"\xff" * 0x1000   # (the stock image's old data: as if
    call("fxreg_build")                                                             # erased... the store reads its records)
    n0 = call("fxreg_count")
    l0 = fxcmd("fxlist")
    check("app (v77): fxlist: the factory modules, an empty store", n0 == 29 and l0.startswith("fxlist n=29 store=0/63 "), l0)
    raw_ = open(os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), "fxpack.bin"), "rb").read()
    check("app (v77): the compressed factory pack unpacks (into SDRAM) to the pack, byte for byte",
          bytes(mu.mem_read(sym["fxpack_ram"], len(raw_))) == raw_, len(raw_))
    i10 = fxinfo(10)                                       # (after the ten OD/FX types)
    check("app (v77): fxinfo: a factory module (Chorus: Mod, type 0)", i10.get("where") == "factory" and i10.get("kind") == "5"
          and i10.get("val") == "0" and i10.get("name") == "Chorus", str(i10)[:160])
    chorus = (fxdir / "mod-0.osfx").read_bytes()
    m2 = osfx2(chorus, "test.chorus-two", "Chorus Two")
    st["ops"].clear()
    r_ = fxput(m2)
    num = fnv("test.chorus-two")
    check("app (v77): fxput installs a module in the first place (0x708000: its record, then the file)",
          r_ == f"ok fxput num={num} val={num} id=test.chorus-two" and bytes(flash[0x708040:0x708040 + len(m2)]) == m2
          and flash[0x708000:0x708004] == b"FXST" and all(LO3 <= a and a + n <= HI3 for _, a, n, _w in st["ops"]), r_)
    l1 = fxcmd("fxlist"); i29 = fxinfo(29)
    sum_ = lambda l_: dict(kv.split("=", 1) for kv in l_.split()[1:] if "=" in kv).get("sum")
    check("app (build 131): fxlist's sum= changes when the list does, and stays the same while it doesn't",
          sum_(l0) and sum_(l1) and sum_(l0) != sum_(l1) and sum_(fxcmd("fxlist")) == sum_(l1), f"{l0} | {l1}")
    check("app (v77): fxlist / fxinfo show it (installed, its number, id, name, author, version)",
          l1.startswith("fxlist n=30 store=1/63 ") and i29.get("where") == "installed" and i29.get("num") == str(num)
          and i29.get("id") == "test.chorus-two" and i29.get("name") == "Chorus%20Two" and i29.get("author") == "Test"
          and i29.get("ver") == "1" and i29.get("kind") == "5", str(i29)[:200])
    bad = bytearray(m2); bad[-1] ^= 1
    outs = [fxput(bytes(bad)), fxput(m2, crc=1), fxput(osfx2(chorus, "Bad Id")), fxput(osfx2(chorus, "x.y", fmt=1, abi=1)),
            fxput(osfx2(chorus, "x.y", fmt=3)), fxput(m2[:200])]
    check("app (v77): refused: a damaged file, a bad transfer, a bad id, older / newer formats, a cut-off file",
          outs == ["err fxput damaged", "err fxput crc", "err fxput bad id", "err fxput made for older firmware",
                   "err fxput made for newer firmware", "err fxput length"], str(outs))
    clash = fxput(osfx2((fxdir / "dly-0.osfx").read_bytes(), "test.chorus-two"))
    check("app (v77): an id already used by another kind is refused", clash == "err fxput id taken by another kind", clash)
    m3 = osfx2(chorus, "test.chorus-two", "Chorus Two", ver=2)
    r_ = fxput(m3)
    check("app (v77): installing the same id again replaces it (a new place, the old one erased)",
          r_.startswith("ok fxput") and flash[0x708000:0x708004] == b"\xff\xff\xff\xff" and
          bytes(flash[0x710040:0x710040 + len(m3)]) == m3 and fxinfo(29).get("ver") == "2" and call("fxreg_count") == 30, r_)
    # the Type row, the knobs, the DSP
    tvu = sym["tv_ui"]
    cmd(f"mod_type {num}"); call("tv_poll"); call("x_poll")
    mk1 = struct.unpack("<8f", mu.mem_read(sym["mk"] + 32, 32))
    chorus_def = struct.unpack_from("<f", m3, 128 + 32 * 0 + 24)[0]
    check("app (v77): 'mod_type <num>' picks it: the Type row's last place, its knobs at their defaults",
          getf("mod_type") == num and fl(tvu + 4) == 9.0 and mk1[0] == chorus_def, f"{getf('mod_type')} {fl(tvu + 4)} {mk1}")
    mcost = fl(sym["ovl_mcost"] + 4 * 5)                   # (issue #34: the Mod block, instance 5)
    check("app: the overload guard costs an installed module by its file's own cost (instructions / 2000), not as the "
          "kind's first factory type", abs(mcost - struct.unpack_from("<I", m3, 44)[0] / 2000.0) < 1e-3 and mcost > 0,
          f"{mcost}")
    # build 127: a CC (or a pedal) on a module's knob moves across that knob's own range and taper (the key says
    # -1e6..1e6: a pedal at the toe wrote 1e6 ms into Talker's Attack); a knob the module doesn't have: 0..1
    k0 = struct.unpack_from("<16s3f2B", m3, 128)
    lo0, hi0, tp0 = k0[1], k0[2], k0[5]
    ccl("cc clear g"); mk_set = ccl("cc set g 30 mod_m0"); ccl("cc set g 31 mod_m7")
    midi((0xB0, 30, 127)); mk_hi = getf("mod_m0"); midi((0xB0, 30, 0)); mk_lo = getf("mod_m0")
    midi((0xB0, 30, 64)); mk_mid = getf("mod_m0"); midi((0xB0, 31, 127)); mk_none = getf("mod_m7")
    want_mid = (lo0 * (hi0 / lo0) ** (64 / 127)) if tp0 == 1 and lo0 > 0 else lo0 + (hi0 - lo0) * 64 / 127
    ccl("cc clear g"); setf("mod_m7", 0.0)
    check("app (build 127): a CC on a module's knob (mod_m0 of Chorus Two) moves across the knob's own range and taper "
          "(not the key's -1e6..1e6); a knob it doesn't have: 0..1",
          abs(mk_hi - hi0) < 1e-3 * max(1.0, abs(hi0)) and abs(mk_lo - lo0) < 1e-3 * max(1.0, abs(lo0))
          and abs(mk_mid - want_mid) < 0.02 * max(1.0, abs(hi0 - lo0)) and mk_none == 1.0,
          f"{mk_set!r} {k0} {mk_lo} {mk_mid} {want_mid} {mk_hi} {mk_none}")
    setf("mod_m0", 0.77)
    cmd("preset_save 9 Module Preset")
    setf("mod_type", 2); setf("mod_m0", 0.0); call("tv_poll")
    check("app (v77): the row follows the type (Flanger: place 2); a factory type: the guard's own table again",
          fl(tvu + 4) == 2.0 and fl(sym["ovl_mcost"] + 4 * 5) == 0.0, str(fl(tvu + 4)))
    cmd("preset 9"); call("tv_poll"); call("x_poll")
    check("app (v77): a preset keeps the module's number and its knobs", getf("mod_type") == num and abs(getf("mod_m0") - 0.77) < 1e-6
          and fl(tvu + 4) == 9.0, f"{getf('mod_type')} {getf('mod_m0')}")
    seen.clear()
    hk = [stub("dsp_process", grab_dsp), stub("usb_audio_record"), stub("usb_audio_play")]
    run(0, 1.0, 1.0, 1.0)
    for h in hk:
        mu.hook_del(h)
    pv = struct.unpack_from("<87f", seen["params"])
    check("app (v77): the DSP gets the module's number as the Mod type", pv[71] == num, str(pv[71]))
    st["ops"].clear()
    d_ = fxcmd(f"fxdel {num}"); call("tv_poll")
    check("app (v77): fxdel erases its record; a preset's block shows Missing (an extra last place)",
          d_ == "ok fxdel" and flash[0x710000:0x710004] == b"\xff\xff\xff\xff" and call("fxreg_count") == 29
          and fl(tvu + 4) == 9.0 and getf("mod_type") == num and bytes(mu.mem_read(sym["tv_mname"] + 32, 8)).startswith(b"Missing"),
          f"{d_} {fl(tvu + 4)}")
    check("app (v77): fxdel of a number the pedal doesn't know", fxcmd("fxdel 12345") == "err fxdel no such module")
    fid = fxinfo(10).get("id", "")
    if fid:                                                # (the factory pack in format 2: ids)
        h_ = fxcmd(f"fxdel {fnv(fid)}"); call("tv_poll")
        hid = fxinfo(10).get("where")
        setf("mod_type", 0); call("tv_poll")
        miss = bytes(mu.mem_read(sym["tv_mname"] + 32, 24)).split(b"\0")[0].decode()
        rs = fxcmd("fxrestore"); call("tv_poll")
        check("app (v77): a factory module: fxdel hides it (a block of it: '<name> (deleted)'), fxrestore shows it again",
              h_ == "ok fxdel" and hid == "hidden" and miss == "Chorus (deleted)" and rs == "ok fxrestore" and
              fxinfo(10).get("where") == "factory" and fl(tvu + 4) == 0.0, f"{h_} {hid} {miss!r} {rs}")
        vid = fxinfo(11).get("id", "")
        a_, b_ = fxcmd(f"fxdel {fnv(fid)}"), fxcmd(f"fxdel {fnv(vid)}")
        one = fxcmd(f"fxrestore {fnv(fid)}")
        w1 = (fxinfo(10).get("where"), fxinfo(11).get("where"))
        bad = fxcmd(f"fxrestore {fnv(fid)}")               # (not hidden now)
        all_ = fxcmd("fxrestore")
        check("app (v78): fxrestore <num> shows one hidden factory module again, the others stay hidden",
              (a_, b_, one) == ("ok fxdel",) * 2 + ("ok fxrestore",) and w1 == ("factory", "hidden") and
              bad == "err fxrestore no such module" and all_ == "ok fxrestore" and fxinfo(11).get("where") == "factory",
              f"{a_} {b_} {one} {w1} {bad} {all_}")
        # replacing one: an installed module with a factory id stands in for it (same type value, presets unchanged)
        r_ = fxput(osfx2(chorus, fid, "Better Chorus", ver=5))
        ib = call("fxreg_count") - 1; inf = fxinfo(ib)
        out_ = struct.pack("<II", 0, 0)
        mu.mem_write(BUF2, out_)
        g_ = call("fxreg_play", 5, 0, BUF2, BUF2 + 4)
        fo_ = struct.unpack("<II", bytes(mu.mem_read(BUF2, 8)))
        check("app (v77): installing a factory module's id replaces it: the same type value (0) plays the installed one",
              r_.startswith("ok fxput") and "val=0 " in r_ and fxinfo(10).get("where") == "replaced" and
              inf.get("val") == "0" and inf.get("name") == "Better%20Chorus" and g_ and fo_[0] == 0 and
              LO3 <= fo_[1] < HI3, f"{r_} {fxinfo(10).get('where')} {inf.get('val')} {fo_}")
        d_ = fxcmd(f"fxdel {fnv(fid)}")
        check("app (v77): deleting the replacement brings the factory one back", d_ == "ok fxdel" and
              fxinfo(10).get("where") == "factory" and call("fxreg_count") == 29, d_)
    else:
        print("SKIP  app (v77): hiding a factory module (the pack has no ids yet: format 1)")
    setf("mod_type", 0); setf("mod_m0", 0.0); call("tv_poll")
    diff = [i for i in range(0, 0x1000000, 0x1000) if flash[i:i + 0x1000] != FLASH0[i:i + 0x1000]]
    check("app (v77): still nothing outside the writable ranges changed", all(inside(i) for i in diff))

    # v74: the interrupt code (the audio processor with every block on, the input tick, the overload guard) reads
    # nothing from the resource area (the app's read-only data in flash: unreadable while a flash command runs).
    # (Only while they run: a read hook on the whole run changes the emulator's timing.) Statically: res_check.py.
    import math
    hits = []
    hres = mu.hook_add(UC_HOOK_MEM_READ, lambda uc, acc, a, size, v, d: hits.append(uc.reg_read(UC_ARM_REG_PC)),
                       begin=0x600C0000, end=0x600FFFFF)
    sym["app_proc"] = next(x["st_value"] & ~1 for x in elf.get_section_by_name(".symtab").iter_symbols()
                           if x.name == "proc" and x["st_info"]["type"] == "STT_FUNC")   # (main.c's; audio.c has a proc too)
    IOB = 0x81F00000
    mu.mem_write(IOB, struct.pack("<32f", *[0.3 * math.sin(0.2 * i) for i in range(32)]))
    ons = ("gate_on", "drive_on", "amp_on", "cab_on", "eq_on", "mod_on", "delay_on", "rev_on")
    was_on = [fl(sym[k]) for k in ons]
    for k in ons:
        wf(sym[k], 1.0)
    for _ in range(8):
        call("app_proc", IOB, IOB + 0x1000, IOB + 0x2000, 32)
        call("input_tick")
    call("ovl_guard", rd(sym["chain_len"]) & 0xFF)
    mu.hook_del(hres)
    for k, v in zip(ons, was_on):
        wf(sym[k], v)
    check("app (v74): read-only data in flash: the audio processor (every block on), the input tick and the overload "
          "guard read nothing from the resource area", not hits, " ".join(hex(x) for x in sorted(set(hits))[:8]))
    sys.exit(0 if ok else 1)
