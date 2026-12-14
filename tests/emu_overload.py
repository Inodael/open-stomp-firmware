"""DSP overload protection (drivers/audio.c): the real DSP interrupt handler in Unicorn, with input arriving
faster than the processor runs.

    python3 -I tests/emu_overload.py firmware/build/v7-ui.elf

The built-in monitor processor is used; a hook on it adds input to the ring each time it runs, as the SAI interrupt
would while a too-slow processor works. Checks:
  1. 125 % load: the handler returns (before the fix it would loop forever and starve the main loop), counts an
     overload, and is resting (blocks go out silent without the processor)
  2. 90 % load: no overload, the backlog drains
  3. after the rest, the first processed block fades in (no click)
  5. issue #49: 98 % load keeps up (no overload of its own), so the main loop starves; audio_shed() (the hang watch)
     makes it rest once, counted as an overload and in ovl_starved; asked again while resting, nothing more
"""
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc, UcError
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_M7

sys.path.insert(0, str(Path(__file__).resolve().parent))
import thumb_it  # noqa: E402

elf = ELFFile(open(sys.argv[1], "rb"))
symtab = list(elf.get_section_by_name(".symtab").iter_symbols())
sym = {s.name: s["st_value"] for s in symtab}
# several files have a static `st`: audio.c's is the 64-byte struct audio_stats
sym["st"] = next(s["st_value"] for s in symtab if s.name == "st" and s["st_size"] == 76)   # v59g: + ovl_gap, ovl_cyc;
                                                                                          # issue #49: + ovl_starved
mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
for base, size in ((0, 0x40000), (0x20000000, 0x40000), (0x20200000, 0x80000), (0xE0000000, 0x100000),
                   (0x80000000, 0x200000)):          # SDRAM: framebuffer, then the delay line (v34)
    mu.mem_map(base, size)
mu.mem_map(0x600C0000, 0x40000)                         # v48: the resource area (fonts), read in place (v68: 0x600C0000)
mu.mem_map(0x80200000, 0x100000)                        # v48: the tuner's SDRAM (also the Bluetooth rings)
mu.mem_map(0x80400000, 0x1C00000)                       # v58: .looper (the looper; the extra delays' lines)
for seg in elf.iter_segments():
    if seg["p_type"] == "PT_LOAD" and seg["p_filesz"] and seg["p_paddr"] < 0x40000:
        mu.mem_write(seg["p_paddr"], seg.data())
for sec in elf.iter_sections():
    if sec.name == ".data":
        mu.mem_write(sec["sh_addr"], sec.data())
mu.mem_write(0xE000ED88, struct.pack("<I", 0xF << 20))   # FPU on
rd = lambda a: struct.unpack("<I", mu.mem_read(a, 4))[0]
wr = lambda a, v: mu.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))
rdi = lambda a: struct.unpack("<i", mu.mem_read(a, 4))[0]
STOP = 0x3FF00
mu.mem_write(STOP, b"\x00\xbf\x00\xbf")
mu.hook_add(UC_HOOK_CODE, lambda uc, a, s, d: uc.emu_stop(), begin=STOP, end=STOP)
thumb_it.install(mu, elf, default=False)       # (not needed here: tests/thumb_it.py)
IN_RING = OUT_RING = 256
OVL_OFF = 4 * 15                                          # struct audio_stats: ... dsp_cycles_max, overloads
STARVED_OFF = 4 * 18                                      # ... ovl_gap, ovl_cyc, ovl_starved (issue #49)
feed = {"per_block": 0}


def on_proc(uc, a, s, d):                                 # the processor is running: input keeps arriving
    w = rd(sym["in_wr"]) + feed["per_block"]
    wr(sym["in_wr"], w)


PROC = sym["monitor_proc"] & ~1                          # (Thumb function symbols carry bit 0)
mu.hook_add(UC_HOOK_CODE, on_proc, begin=PROC, end=PROC)
# input: a full-scale alternating signal, the monitor on input 0 at unity gain
for i in range(IN_RING):
    mu.mem_write(sym["in_ring"] + 4 * i, struct.pack("<i", (1 << 30) if i & 1 else -(1 << 30)))
wr(sym["mon"], 0)
mu.mem_write(sym["gain"], struct.pack("<f", 1.0))
mu.mem_write(sym["mon_g"], struct.pack("<f", 1.0))


def handler(limit=60_000_000):
    mu.reg_write(UC_ARM_REG_SP, 0x2003F000)
    mu.reg_write(UC_ARM_REG_LR, STOP | 1)
    try:
        mu.emu_start(sym["GPR_IRQ_IRQHandler"] | 1, STOP, timeout=limit)   # (µs: a hang guard, no count=)
    except UcError as e:
        sys.exit(f"handler: {e} at pc {mu.reg_read(UC_ARM_REG_PC):#x}")
    return mu.reg_read(UC_ARM_REG_PC) == STOP


ok = True


def check(name, cond, detail=""):
    global ok
    ok &= bool(cond)
    print(f"{'PASS' if cond else 'FAIL'}  {name} {detail}")


block = rd(sym["block"])
# 1. 125 %: 40 new frames while each 32-frame block is processed
wr(sym["in_rd"], 0); wr(sym["in_wr"], block); wr(sym["out_wr"], block + 16)
feed["per_block"] = block * 5 // 4
returned = handler()
ovl, shed = rd(sym["st"] + OVL_OFF), rd(sym["shed"])
check("125 % load: the handler returns (the main loop gets to run)", returned)
check("... counts an overload and rests (silent blocks without the processor)", ovl >= 1 and shed > 0,
      f"(overloads {ovl}, silent blocks left {shed}, backlog {rd(sym['in_wr']) - rd(sym['in_rd'])} frames)")

# 2. 90 %: 29 new frames per block: drains, no overload
wr(sym["st"] + OVL_OFF, 0); wr(sym["shed"], 0); wr(sym["fade_in"], 0)
wr(sym["in_rd"], 0); wr(sym["in_wr"], 3 * block)
feed["per_block"] = block * 9 // 10
returned = handler()
check("90 % load: returns with no overload, backlog drained", returned and rd(sym["st"] + OVL_OFF) == 0 and
      rd(sym["in_wr"]) - rd(sym["in_rd"]) < block, f"(backlog {rd(sym['in_wr']) - rd(sym['in_rd'])} frames)")

# 3. the rest ends: the first processed block fades in
feed["per_block"] = 0
wr(sym["shed"], 2); wr(sym["fade_in"], 0)
wr(sym["in_rd"], 0); wr(sym["in_wr"], 0); wr(sym["out_wr"], 0)
outs = []
for k in range(4):                                        # one block per interrupt, as in normal running
    wr(sym["in_wr"], rd(sym["in_wr"]) + block)
    w0 = rd(sym["out_wr"])
    handler()
    outs.append([rdi(sym["out_ring"] + 4 * ((w0 + i) % OUT_RING)) for i in range(block)])
silent = all(v == 0 for v in outs[0] + outs[1])
first, second = [abs(v) for v in outs[2]], [abs(v) for v in outs[3]]
check("after the rest: the silent blocks, then a fade-in over one block, then full level",
      silent and first[0] < first[-1] / 8 and min(second) > first[-1] / 2,
      f"(first block |out| {first[0]} .. {first[-1]}, next block from {min(second)})")
# 4. v48c: SAI3's inputs (Bluetooth audio) for the processor: each block the frames after the last, ~16 behind
AUX = 256
for i in range(AUX):                                      # frame i: left i << 20, right -(i << 20)
    mu.mem_write(sym["aux_ring"] + 8 * i, struct.pack("<ii", i << 20, -(i << 20)))
wr(sym["aux_rd"], 0); wr(sym["aux_wr"], 0); wr(sym["shed"], 0); wr(sym["fade_in"], 0)
rdf = lambda a, n: list(struct.unpack(f"<{n}f", mu.mem_read(a, 4 * n)))
frames_ = []
for k in range(6):
    wr(sym["in_wr"], rd(sym["in_wr"]) + block)
    wr(sym["aux_wr"], rd(sym["aux_wr"]) + block + (8 if k == 3 else 0))   # (SAI3 a little ahead once: jitter)
    handler()
    L, R = rdf(sym["faux_l"], block), rdf(sym["faux_r"], block)
    frames_.append([round(x * 2048) % AUX for x in L] + [None] if all(r == -l for l, r in zip(L, R)) else None)
seq = [f for b_ in frames_[1:] if b_ for f in b_[:-1]]
lag = rd(sym["aux_wr"]) - rd(sym["aux_rd"])
check("Bluetooth audio (v48c): SAI3 left and right reach the processor, every frame once, in order, ~16 behind",
      all(frames_) and seq == [(seq[0] + i) % AUX for i in range(len(seq))] and 16 <= lag <= 32,
      f"(lag {lag}, first {seq[:3]}, {len(seq)} frames)")
def call(name):                                           # a void function of the firmware's
    mu.reg_write(UC_ARM_REG_SP, 0x2003F000)
    mu.reg_write(UC_ARM_REG_LR, STOP | 1)
    mu.emu_start(sym[name] | 1, STOP, timeout=1_000_000)


# 5. issue #49: 98 % (31 new frames per 32-frame block) keeps up: no overload, however long it runs; audio_shed() rests
wr(sym["st"] + OVL_OFF, 0); wr(sym["st"] + STARVED_OFF, 0); wr(sym["shed"], 0); wr(sym["fade_in"], 0)
wr(sym["shed_req"], 0)
wr(sym["in_rd"], 0); wr(sym["in_wr"], 2 * block); wr(sym["out_wr"], 0)
feed["per_block"] = block * 31 // 32
returned = handler()
check("98 % load: keeps up, so no overload of its own (the main loop would starve)", returned and
      rd(sym["st"] + OVL_OFF) == 0 and rd(sym["shed"]) == 0)
wr(sym["in_rd"], 0); wr(sym["in_wr"], 2 * block)
call("audio_shed")                                        # (what the hang watch calls)
returned = handler()
ovl, starved, shed = rd(sym["st"] + OVL_OFF), rd(sym["st"] + STARVED_OFF), rd(sym["shed"])
check("... audio_shed(): a rest, counted as an overload and as ovl_starved", returned and ovl == 1 and starved == 1
      and shed > 0 and rd(sym["shed_req"]) == 0, f"(overloads {ovl}, ovl_starved {starved}, silent blocks left {shed})")
call("audio_shed")
wr(sym["in_wr"], rd(sym["in_rd"]) + block)
handler()
check("... asked again while resting: no second overload", rd(sym["st"] + OVL_OFF) == 1 and
      rd(sym["st"] + STARVED_OFF) == 1, f"(overloads {rd(sym['st'] + OVL_OFF)})")
print("PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)
