"""Run an app in the emulator, model the ST7789, and render what the panel would show.

    python3 -I tests/emu_lcd.py firmware/build/v1-display.bin out.png [left|right|both|none] [--audio]
Fails if the app writes any peripheral register outside the allowed set. With --audio, also allows
the audio clock/SAI/NVIC registers and requires their final values to match the stock app's live
snapshot (tests/data/regs-stock-audio.txt: register values read from a pedal running the stock firmware).
"""
import os
import struct
import sys
from pathlib import Path

from PIL import Image
from unicorn.arm_const import UC_CPU_ARM_CORTEX_M7
from unicorn import UC_ARCH_ARM, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc

app, out = sys.argv[1], sys.argv[2]
fs = sys.argv[3] if len(sys.argv) > 3 and not sys.argv[3].startswith("--") else "none"
AUDIO = "--audio" in sys.argv
USB = "--usb" in sys.argv
ALLOWED = {0x402F0004, 0x402F002C, 0x402F0080, 0x402F0084, 0x402F0094, 0x402F0098,
           0x401BC084, 0x401BC088} | {0x402F0010 + 4 * n for n in (1, 2, 3, 4, 5, 6, 8)}
# module button lights (stock's light table): only these pins may be driven on GPIO1/GPIO3
LIGHTS = {"Gate": (0x401BC000, 26, 0), "OD/FX": (0x401BC000, 23, 0), "Amp": (0x401B8000, 21, 0),
          "Cab": (0x401BC000, 27, 0), "EQ": (0x401C0000, 17, 0), "Mod": (0x401B8000, 17, 0),
          "Delay": (0x401B8000, 11, 0), "Reverb": (0x401BC000, 14, 1)}
LIGHT_OK = {base: sum(1 << b for p, b, _ in LIGHTS.values() if p == base) for base in (0x401B8000, 0x401BC000, 0x401C0000)}
ALLOWED |= {0x401B8084, 0x401B8088, 0x401C0084, 0x401C0088}
pins = {}                                       # (port, bit) -> last level driven
USB_RANGES = [(0x402A8000, 0x402A8400),       # FlexSPI (flash_init; no flash chip here)
              (0x402E0000, 0x402E0200), (0x400D9000, 0x400D9100), (0x400D8010, 0x400D801C),
              (0x400D8120, 0x400D8124), (0x400D81A0, 0x400D8260), (0x400FC080, 0x400FC084)]
# SEMC base registers as the boot DCD leaves them (BR0..BR8)
DCD_BR = [0x8000001B, 0x8200001B, 0x8400001B, 0x8600001B, 0x90000021, 0xA0000019, 0xA8000017,
          0xA900001B, 0x00000021]
# v35: the panel's DMA (eDMA channel 0, lcd.c) and its clock gate (CCGR5)
DMA_BASE, TCD0 = 0x400E8000, 0x400E9000
ALLOWED |= {0x400FC07C, DMA_BASE, DMA_BASE + 0x1C, DMA_BASE + 0x1E} | {TCD0 + o for o in range(0, 32, 2)} | {TCD0 + o for o in range(0, 32, 4)}
GPIO2_OK_BITS = (1 << 4) | (1 << 11) | (1 << 12) | LIGHT_OK[0x401BC000]
GPIO2_OK_BITS |= 1 << 15                       # charge enable (stock FUN_00007892: low = charge; boot leaves it high)
# v47: the Bluetooth module (ble.c): LPUART5 and its pins / daisy chain / clock gates as stock, the module's power
# pin GPIO2_10 (low = on; GDIR may only gain that bit, checked below)
GPIO2_OK_BITS |= 1 << 10
ALLOWED |= {0x40194000 + o for o in (0x08, 0x10, 0x14, 0x18, 0x1C, 0x28, 0x2C)} | \
           {0x401F81AC, 0x401F81B0, 0x401F8548, 0x401F854C, 0x400FC074, 0x400FC078, 0x401BC004}
SAI_OFFS = [0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x60, 0x88, 0x8C, 0x90, 0x94, 0x98, 0x9C, 0xE0]
if AUDIO:
    GPIO2_OK_BITS |= (1 << 5) | (1 << 6)       # passthrough apps may drive GPIO2_5/6 (stock: high)
    ALLOWED |= {0x400D8070, 0x400D8080, 0x400D8090, 0x400D8178, 0x400FC01C, 0x400FC028, 0x400FC07C,
                0x400AC004, 0x400C4000, 0x400C4044, 0x400C4048,
                0x400FC078, 0x401F80EC, 0x401F80F0, 0x401F80F4, 0x401F82DC, 0x401F82E0, 0x401F82E4,
                0x401F80F8} | \
               {b + o for b in (0x40384000, 0x4038C000) for o in SAI_OFFS}   # last line before: ADC pins as stock

# v61: the Tiny Stomp (EMU_MODEL=3): its pins' mux / pad exactly as tiny_setup writes them (its stock app's values),
# its Exp / Ctrl jack (build 122: AD_B0_09 / 12 / 13) but none of the Lite's other ADC pads (AD_B0_14 is its left footswitch), its outputs GPIO1_10 / 15 / 16 and GPIO2_25 the only
# GPIO it drives besides the panel's reset and the charger (no lights, no GPIO2_5/6, no GPIO2_10).
TINY = os.environ.get("EMU_MODEL") == "3"
TINY_PADS = {0x401F80E4: 5, 0x401F82D4: 0x90B1, 0x401F80F4: 5, 0x401F82E4: 0x18B0, 0x401F80F8: 5, 0x401F82E8: 0x10B0,
             0x401F80FC: 5, 0x401F82EC: 0x10B0, 0x401F8100: 5, 0x401F82F0: 0xF0B0, 0x401F8108: 5, 0x401F82F8: 0x18B0,
             0x401F8104: 5, 0x401F82F4: 0xB0, 0x401F810C: 5, 0x401F82FC: 0x10B0, 0x401F8110: 5, 0x401F8300: 0xF0B0, 0x401F8118: 5, 0x401F8308: 0xB0,
             0x401F81A0: 5, 0x401F8390: 0x10B0,
             0x401F80E0: 5, 0x401F82D0: 0x50A0, 0x401F80EC: 5, 0x401F82DC: 0xB0, 0x401F80F0: 5, 0x401F82E0: 0xB0}   # build 122: the Exp / Ctrl jack
TINY_GPIO1 = (1 << 10) | (1 << 15) | (1 << 16)
TINY_GDIR1 = TINY_GPIO1 | (1 << 9) | (1 << 12) | (1 << 13) | (1 << 14) | (1 << 17) | (1 << 19) | (1 << 20) | (1 << 21) | (1 << 23)
if TINY:
    pass                                                             # (build 122: IN1 / IN2 are its jack's ring / tip: TINY_PADS)
    ALLOWED |= set(TINY_PADS) | {0x401B8004}
    GPIO2_OK_BITS = (1 << 12) | (1 << 15) | (1 << 25)
    LIGHT_OK[0x401B8000] = TINY_GPIO1
    LIGHT_OK[0x401C0000] = 0

mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
for base, size in ((0, 0x40000), (0x20000000, 0x40000), (0x20200000, 0x80000), (0x40000000, 0x10000000),
                   (0x80000000, 0x200000),                   # SDRAM: the UI's framebuffer (lcd.c), the delay line
                   (0x9C000000, 0x40000), (0xE0000000, 0x100000)):
    mu.mem_map(base, size)
img = open(app, "rb").read()
mu.mem_write(0, img)
res_bin = app[:-4] + "-res.bin" if app.endswith(".bin") else None   # v48: the resource area (fonts), beside the app
# the app's slots and its resource area as a solo update leaves them (v68: one layout for every model): the app at
# 0x60040000 and again at 0x60080000, the fonts at 0x600C0000
RES_AT = 0x600C0000
mu.mem_map(0x60040000, 0xC0000)
for at in (0x60040000, 0x60080000):
    mu.mem_write(at, img)
mu.mem_map(0x60010000, 0x1000)                          # v60: the unit config ("BOOT JME=n": which pedal)
if os.environ.get("EMU_MODEL"):                          # (EMU_MODEL=1: a full Dual Stomp; unset: none, as before)
    mu.mem_write(0x60010000, b"BOOT JME=" + os.environ["EMU_MODEL"].encode()[:1])
mu.mem_map(0x80200000, 0x100000)                        # v48: the tuner's SDRAM (also the Bluetooth rings)
mu.mem_map(0x80400000, 0x1C00000)                       # v58: .looper (the looper; the extra delays' lines)
if res_bin and os.path.exists(res_bin):
    mu.mem_write(RES_AT, open(res_bin, "rb").read())
mu.mem_write(0x402F0004, struct.pack("<I", 0x79A8))   # IOCR as the boot DCD leaves it
for n, v in enumerate(DCD_BR):
    mu.mem_write(0x402F0010 + 4 * n, struct.pack("<I", v))
gpio1 = 0xFFFFFFFF & ~({"left": 1 << 20, "right": 1 << 19, "both": 3 << 19}.get(fs, 0))
mu.mem_write(0x401B8000, struct.pack("<I", gpio1))
mu.mem_write(0x401BC000, struct.pack("<I", 0xFFFFFFFF))   # GPIO2 inputs idle high (buttons released)
mu.mem_write(0x401C0000, struct.pack("<I", 0xFFFFFFFF))   # GPIO3 likewise

fb = [[0] * 320 for _ in range(240)]
st = {"cmd": None, "args": [], "x0": 0, "x1": 319, "y0": 0, "y1": 239, "x": 0, "y": 0,
      "cyc": 0, "bad": [], "regs": {}, "cmds": [], "on": False, "rst": None, "dma_done": False, "dma": [0, 0]}
NODMA = "--no-dma" in sys.argv                  # (an eDMA that never finishes: lcd.c's fallback to the CPU)


def dma_run(uc, csr):
    """eDMA channel 0, software start: the TCD's one minor loop (what lcd.c uses), done at once."""
    rd = lambda a, n=4: int.from_bytes(uc.mem_read(a, n), "little")
    sa, soff, attr, nb = rd(TCD0), rd(TCD0 + 4, 2), rd(TCD0 + 6, 2), rd(TCD0 + 8)
    da, doff = rd(TCD0 + 0x10), rd(TCD0 + 0x14, 2)
    soff -= (soff & 0x8000) << 1
    doff -= (doff & 0x8000) << 1
    ss, ds = 1 << (attr >> 8 & 7), 1 << (attr & 7)
    if ss != 2 or ds != 2 or rd(TCD0 + 0x16, 2) != 1:
        st["bad"].append((f"DMA TCD attr {attr:#x} citer {rd(TCD0 + 0x16, 2)}", "dma model")); return
    for k in range(nb // 2):
        v = rd(sa + k * soff, 2)
        if da == 0x9C000000 and doff == 0:
            if st["cmd"] == 0x2C: pixel(v)
            else: st["bad"].append(("DMA to the panel outside a RAMWR", "dma model")); return
        else:
            uc.mem_write(da + k * doff, v.to_bytes(2, "little"))
    st["dma"][0] += 1; st["dma"][1] += nb // 2
    st["dma_done"] = True

def on_read(uc, access, addr, size, value, data):
    if addr == TCD0 + 0x1C and st["dma_done"]:     # CSR: DONE, START cleared
        v = struct.unpack("<H", uc.mem_read(addr, 2))[0]
        uc.mem_write(addr, struct.pack("<H", (v & ~1) | 0x80))
    elif addr == 0xE0001004:
        st["cyc"] = (st["cyc"] + 2_000_000) & 0xFFFFFFFF
        uc.mem_write(addr, struct.pack("<I", st["cyc"]))
    elif addr == 0x402A80E0:          # FlexSPI STS0: idle
        uc.mem_write(addr, struct.pack("<I", 3))
    elif addr == 0x402A8000:          # FlexSPI MCR0: soft reset done
        v = struct.unpack("<I", uc.mem_read(addr, 4))[0] & ~1
        uc.mem_write(addr, struct.pack("<I", v))
    elif addr == 0x402A80F0:          # IPRXFSTS: data present (reads return 0: no chip -> storage off)
        uc.mem_write(addr, struct.pack("<I", 1))
    elif addr == 0x400D8010:          # PLL_USB1: report LOCK
        v = struct.unpack("<I", uc.mem_read(addr, 4))[0] | (1 << 31)
        uc.mem_write(addr, struct.pack("<I", v))
    elif addr == 0x402E0140:          # USB1 USBCMD: reset completes at once
        v = struct.unpack("<I", uc.mem_read(addr, 4))[0] & ~(1 << 1)
        uc.mem_write(addr, struct.pack("<I", v))
    elif addr == 0x400C4020:          # ADC1 HS: conversion complete
        uc.mem_write(addr, struct.pack("<I", 1))
    elif addr == 0x400C4024:          # ADC1 R0: mid-scale knob
        uc.mem_write(addr, struct.pack("<I", 0x800))
    elif addr == 0x400C4048:          # ADC1 GC: calibration finishes at once
        v = struct.unpack("<I", uc.mem_read(addr, 4))[0] & ~(1 << 7)
        uc.mem_write(addr, struct.pack("<I", v))
    elif addr == 0x400D8070:          # PLL_AUDIO: report LOCK
        v = struct.unpack("<I", uc.mem_read(addr, 4))[0] | (1 << 31)
        uc.mem_write(addr, struct.pack("<I", v))

def pixel(v):
    if st["y"] <= st["y1"]:
        fb[st["y"]][st["x"]] = v
    st["x"] += 1
    if st["x"] > st["x1"]:
        st["x"] = st["x0"]; st["y"] += 1

def on_write(uc, access, addr, size, value, data):
    if addr == TCD0 + 0x1C and value & 1 and not NODMA:
        dma_run(uc, value)
    elif addr == DMA_BASE + 0x1C and value == 0:   # CDNE channel 0
        st["dma_done"] = False
    if addr == 0x9C020000:
        st["cmd"], st["args"] = value & 0xFF, []
        st["cmds"].append(value & 0xFF)
        if st["cmd"] == 0x2C:
            st["x"], st["y"] = st["x0"], st["y0"]
        if st["cmd"] == 0x29:
            st["on"] = True
    elif addr == 0x9C000000:
        c = st["cmd"]
        if c == 0x2C and size == 2:
            pixel(value & 0xFFFF)
        else:
            st["args"].append(value & 0xFF)
            a = st["args"]
            if c == 0x2A and len(a) == 4:
                st["x0"], st["x1"] = a[0] << 8 | a[1], a[2] << 8 | a[3]
            if c == 0x2B and len(a) == 4:
                st["y0"], st["y1"] = a[0] << 8 | a[1], a[2] << 8 | a[3]
    elif 0x40000000 <= addr < 0x50000000:
        if USB and any(a <= addr < b for a, b in USB_RANGES):
            st["regs"][hex(addr)] = hex(value)
            return
        if addr in (0x401B8084, 0x401B8088, 0x401BC084, 0x401BC088, 0x401C0084, 0x401C0088):
            for bit in range(32):
                if value >> bit & 1:
                    pins[(addr & ~0xFFF, bit)] = int(addr & 0xFFF == 0x084)
        gdir_bad = addr == 0x401BC004 and \
            (value ^ struct.unpack("<I", mu.mem_read(addr, 4))[0]) & ~(1 << (25 if TINY else 10))
        if TINY:
            gdir_bad |= addr == 0x401B8004 and bool((value ^ struct.unpack("<I", mu.mem_read(addr, 4))[0]) & ~TINY_GDIR1)
            gdir_bad |= addr in TINY_PADS and value != TINY_PADS[addr]
        if addr not in ALLOWED or gdir_bad or (addr in (0x401BC084, 0x401BC088) and value & ~GPIO2_OK_BITS) or \
                (addr in (0x401B8084, 0x401B8088) and value & ~LIGHT_OK[0x401B8000]) or \
                (addr in (0x401C0084, 0x401C0088) and value & ~LIGHT_OK[0x401C0000]):
            st["bad"].append((hex(addr), hex(value)))
        else:
            st["regs"][hex(addr)] = hex(value)
            if addr in (0x401BC084, 0x401BC088) and value & (1 << 12):
                st["rst"] = "high" if addr == 0x401BC084 else "low"

# Only where the hooks act (peripherals, the panel's bus, the cycle counter): a hook on all of memory made Python run
# on every load and store (2026-12-08: emu_solo 190 s -> see docs/PROJECT.md); RAM accesses need no model or check.
mu.hook_add(UC_HOOK_MEM_READ, on_read, begin=0x40000000, end=0x4FFFFFFF)
mu.hook_add(UC_HOOK_MEM_READ, on_read, begin=0xE0001004, end=0xE0001007)
mu.hook_add(UC_HOOK_MEM_WRITE, on_write, begin=0x40000000, end=0x4FFFFFFF)
mu.hook_add(UC_HOOK_MEM_WRITE, on_write, begin=0x9C000000, end=0x9C020003)
# Unicorn's IT-block bug (tests/thumb_it.py) needs the ELF's code map: use the .elf next to the .bin, if any
import os  # noqa: E402
if os.path.exists(app[:-4] + ".elf") and app.endswith(".bin"):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import thumb_it  # noqa: E402
    from elftools.elf.elffile import ELFFile  # noqa: E402
    thumb_it.install(mu, ELFFile(open(app[:-4] + ".elf", "rb")), default=False)   # (not needed here: tests/thumb_it.py)
reset = struct.unpack("<I", img[4:8])[0]
from unicorn import UcError
try:
    mu.emu_start(reset, 0xFFFFFFFF, count=56_000_000)   # (build 104: 40 M; the boot copy checks the CRC of a larger
                                                        # resource area, then must still reach the first battery reading;
                                                        # build 123: 48 M -> 56 M, more settings and rows at start)
except UcError as e:
    pc = mu.reg_read(15)
    st["bad"].append((f"emulation stopped: {e} at pc {pc:#x}", "cpu"))

# --report=ADDR: then call the app's crash report (app_fault_report, address from nm) with a fake stacked frame,
# as the fault handler would, and render what it draws.
rep = next((int(a.split("=", 1)[1], 16) for a in sys.argv if a.startswith("--report=")), None)
if rep is not None:
    from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_LR, UC_ARM_REG_SP
    FRAME, STOP = 0x2003E000, 0x3FF00
    mu.mem_write(FRAME, struct.pack("<8I", 0xAAAA0000, 1, 2, 3, 12, 0x0000BEEF, 0x00001234, 0x21000000))
    mu.mem_write(STOP, b"\x00\xbf\x00\xbf")
    mu.reg_write(UC_ARM_REG_R0, FRAME); mu.reg_write(UC_ARM_REG_R1, 3)
    mu.reg_write(UC_ARM_REG_SP, 0x2003F000); mu.reg_write(UC_ARM_REG_LR, STOP | 1)
    try:
        mu.emu_start(rep | 1, STOP, count=20_000_000)
        print(f"crash report returned: pc {mu.reg_read(15):#x}")
    except UcError as e:
        print(f"crash report: {e} at pc {mu.reg_read(15):#x}")

if AUDIO:
    stock = {}
    for l in open(Path(__file__).resolve().parent / "data" / "regs-stock-audio.txt"):
        if l.startswith("0x"):
            a, v = l.split(); stock[int(a, 16)] = int(v, 16)
    rd = lambda a: struct.unpack("<I", mu.mem_read(a, 4))[0]
    checks = []
    for b in (0x40384000, 0x4038C000):
        for o in (0x0C, 0x10, 0x14, 0x18, 0x1C, 0x60, 0x8C, 0x90, 0x94, 0x98, 0x9C, 0xE0):
            checks.append((f"SAI@{b:#x}+{o:#x}", rd(b + o), stock[b + o], 0xFFFFFFFF))
        for o in (0x08, 0x88):    # TCSR/RCSR: compare enable + interrupt-enable bits only
            checks.append((f"SAI@{b:#x}+{o:#x} ctl", rd(b + o), stock[b + o], 0x90000500))
    checks += [("PLL_AUDIO", rd(0x400D8070), stock[0x400D8070], 0x7FFFFFFF),
               ("PLL_AUDIO_NUM", rd(0x400D8080), stock[0x400D8080], 0x3FFFFFFF),
               ("PLL_AUDIO_DENOM", rd(0x400D8090), stock[0x400D8090], 0x3FFFFFFF),
               ("CSCMR1.SAI1_SEL", rd(0x400FC01C), stock[0x400FC01C], 3 << 10),
               ("CS1CDR.SAI1", rd(0x400FC028), stock[0x400FC028], (7 << 6) | 0x3F),
               ("GPR1 MCLK", rd(0x400AC004), stock[0x400AC004], (1 << 19) | (1 << 21) | 7),
               ("NVIC ISER1 SAI", rd(0xE000E104), (1 << 24) | (1 << 26) | (1 << 27), (1 << 24) | (1 << 26) | (1 << 27))]
    mism = [(n, hex(o), hex(w)) for n, o, w, m in checks if (o & m) != (w & m)]
    print(f"audio registers vs stock snapshot: {len(checks) - len(mism)}/{len(checks)} match")
    for m in mism:
        st["bad"].append((f"{m[0]}: ours {m[1]} stock {m[2]}", "audio mismatch"))

# SEMC address decode: only BR7 (DBI) may claim the panel's addresses.
brs = [struct.unpack("<I", mu.mem_read(0x402F0010 + 4 * n, 4))[0] for n in range(9)]
for n, v in enumerate(brs):
    if v & 1 and n != 7:
        base, size = v & 0xFFFFF000, 4096 << ((v >> 1) & 0x1F)
        for a in (0x9C000000, 0x9C020000):
            if base <= a < base + size:
                st["bad"].append((f"BR{n} {v:#x} covers {a:#x}", "address decode"))
print("SEMC windows after init:", [hex(v) for v in brs])

im = Image.new("RGB", (320, 240))
for y in range(240):
    for x in range(320):
        v = fb[y][x]
        im.putpixel((x, y), (((v >> 11) & 0x1F) << 3, ((v >> 5) & 0x3F) << 2, (v & 0x1F) << 3))
im.save(out)
print("registers written:", st["regs"])
print("panel commands (first 40):", " ".join(f"{c:02x}" for c in st["cmds"][:40]))
print("display on:", st["on"], "| LCD reset ends", st["rst"], "| DMA transfers / pixels:", st["dma"])
if any((p, b) in pins for p, b, _ in LIGHTS.values()):
    lit = [n for n, (p, b, hi) in LIGHTS.items() if (p, b) in pins and pins[(p, b)] == hi]
    unset = [n for n, (p, b, _) in LIGHTS.items() if (p, b) not in pins]
    print("module lights on:", lit, "| never driven:", unset)
    want = next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--lights=")), None)
    if want is not None and (sorted(lit) != sorted(filter(None, want.split(","))) or unset):
        st["bad"].append((f"module lights {lit}, expected {want}", "lights"))
print("PASS" if not st["bad"] else f"FAIL: unexpected peripheral writes {st['bad'][:5]}")
sys.exit(1 if st["bad"] else 0)
