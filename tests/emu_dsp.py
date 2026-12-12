"""Run the ARM-compiled DSP chain from a firmware ELF in Unicorn and compare it with the desktop
harness, sample by sample. Also reports instructions per block (rough CPU estimate).

    python3 -I tests/emu_dsp.py firmware/build/v7-ui.elf in.wav [key=value ...] [block=32]
        model=<file.osnam> (required: any A2-Lite .nam made with tools/nam2os.py)  ir=<file.osir> (cab=1)
        light=<file.oslt> amp_light=1 (v73: the Light amp, tools/namlight.py)  cab_len=N (v73: the Cab's samples)
        order=7,0,1,2,3,4,5,6 (chain order, block ids; default: os_dsp.h order)
        od_type=N k0=.. k1=.. k2=.. k3=.. (OD/FX type 0..9 and its knobs)
        eq_type=N eq0..eq15=.. (EQ type and its knobs, dsp/eq_design.h; eq_bass / eq_mid / eq_mid_hz / eq_treble set
        Parametric's eq1 / eq6 / eq7 / eq12), geq=0|1 geq0..geq15=.. (the global EQ)
"""
import struct, subprocess, sys, tempfile, os
import numpy as np, soundfile as sf
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS, UC_HOOK_CODE, UcError
from unicorn.arm_const import (UC_CPU_ARM_CORTEX_M7, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_R3, UC_ARM_REG_S0, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC)

elf_path, wav = sys.argv[1], sys.argv[2]
# key=value args, same names as the harness
KEYS = ["gate", "gate_thresh", "drive_on", "drive", "tone", "mix", "amp", "amp_in", "amp_out", "delay", "delay_ms",
        "delay_fb", "delay_mix", "level", "cab", "cab_level",
        "eq", "eq_bass", "eq_mid", "eq_mid_hz", "eq_treble", "mod", "mod_rate", "mod_depth", "mod_mix",
        "rev", "rev_decay", "rev_tone", "rev_mix"]
prm = dict(gate=1, gate_thresh=-60, drive_on=1, drive=0.3, tone=0.7, mix=1, amp=1, amp_in=0, amp_out=0, delay=1,
           delay_ms=300, delay_fb=0.4, delay_mix=0.4, level=1, cab=0, cab_level=0,
           eq=0, eq_bass=0, eq_mid=0, eq_mid_hz=800, eq_treble=0, mod=0, mod_rate=0.8, mod_depth=0.5, mod_mix=0.5,
           rev=0, rev_decay=0.5, rev_tone=0.6, rev_mix=0.3)
MODEL = IR = LIGHT = None
AMP_LIGHT, CAB_LEN = 0.0, 0
P_AMP_LIGHT = 0x448                                  # offsetof(struct dsp_params, amp_light) on the ARM
ORDER = None                                         # order=7,0,1,... block ids (os_dsp.h DSP_BLOCKS)
OD = {"od_type": 0.0, "k0": 0.0, "k1": 0.0, "k2": 0.0, "k3": 0.0}   # OD/FX type and its knobs (after `tap`)
PAR = [20, 0, 100, 0, 250, 1, 0, 800, 0.9, 0, 2500, 1, 0, 3000, 20000, 0]   # Parametric defaults (flat)
EQ = {"eq_type": 0.0, **{f"eq{i}": float(v) for i, v in enumerate(PAR)}, "geq": 0.0, **{f"geq{i}": float(v) for i, v in enumerate(PAR)}}
OLD_EQ = {"eq_bass": "eq1", "eq_mid": "eq6", "eq_mid_hz": "eq7", "eq_treble": "eq12"}
# v34 mod / delay / reverb types and knobs (after the global EQ): mod_type mk0..4, delay_type dk0..3, rev_type rk0..3;
# the v33 names set the type-0 knobs
FX = {"mod_type": 0.0, **{f"mk{i}": 0.0 for i in range(5)}, "delay_type": 0.0, **{f"dk{i}": 0.0 for i in range(4)},
      "rev_type": 0.0, **{f"rk{i}": 0.0 for i in range(4)}}
OLD_FX = {"mod_rate": "mk0", "mod_depth": "mk1", "mod_mix": "mk2", "delay_fb": "dk0", "delay_mix": "dk1",
          "rev_decay": "rk0", "rev_tone": "rk1", "rev_mix": "rk2"}
block = 32
FX_SET = set()
for a in sys.argv[3:]:
    k, v = a.split("=")
    if k == "block": block = int(v)
    elif k == "model": MODEL = v
    elif k == "ir": IR = v
    elif k == "light": LIGHT = v
    elif k == "amp_light": AMP_LIGHT = float(v)
    elif k == "cab_len": CAB_LEN = int(v)
    elif k == "order": ORDER = [int(t) for t in v.split(",")]
    elif k in OD: OD[k] = float(v)
    elif k in EQ: EQ[k] = float(v)
    elif k in FX: FX[k] = float(v); FX_SET.add(k)
    elif k in OLD_EQ: EQ[OLD_EQ[k]] = float(v)
    else: prm[k] = float(v)
for old, new in OLD_FX.items():                       # the type-0 knobs from the v33 names (default or given)
    if new not in FX_SET: FX[new] = float(prm[old])
SECONDS = float(os.environ.get('EMU_SECONDS', 3))

elf = ELFFile(open(elf_path, 'rb'))
syms = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
for base, size in ((0, 0x40000), (0x20000000, 0x40000), (0x20200000, 0x80000), (0xE0000000, 0x100000),
                   (0x80000000, 0x2000000),                     # SDRAM: framebuffer, delay line, tuner, looper
                   (0x60000000, 0x1000000)):                    # flash: the app's load address, RES (fonts, tables)
    mu.mem_map(base, size)
for seg in elf.iter_segments():                      # load image at its load addresses
    if seg['p_type'] == 'PT_LOAD' and seg['p_filesz']:
        mu.mem_write(seg['p_paddr'], seg.data())
for sec in elf.iter_sections():                      # .data to its run address, .bss zero
    if sec.name == '.data':
        mu.mem_write(sec['sh_addr'], sec.data())
    if sec.name == '.bss':
        mu.mem_write(sec['sh_addr'], bytes(sec['sh_size']))
mu.mem_write(0xE000ED88, struct.pack('<I', 0xF << 20))   # CPACR: FPU on

STOP = 0x3FF00
mu.mem_write(STOP, b'\x00\xbf\x00\xbf')
count = [0]
def on_code(uc, a, s, d):
    count[0] += 1
    if a == STOP: uc.emu_stop()
mu.hook_add(UC_HOOK_CODE, on_code)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import thumb_it  # noqa: E402  (Unicorn's IT-block bug: tests/thumb_it.py)
print(f"Unicorn IT-block workaround on {thumb_it.install(mu, elf)} instructions")

def call(fn, r=(), s0=None):
    regs = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)
    for reg, v in zip(regs, r):
        mu.reg_write(reg, v)
    if s0 is not None:
        mu.reg_write(UC_ARM_REG_S0, struct.unpack('<I', struct.pack('<f', s0))[0])
    mu.reg_write(UC_ARM_REG_SP, 0x2003F000)
    mu.reg_write(UC_ARM_REG_LR, STOP | 1)
    count[0] = 0
    mu.emu_start(fn | 1, STOP, count=400_000_000)
    return count[0]

for i in range(syms['__init_array_end'] - syms['__init_array_start'] >> 2):  # C++ static ctors
    call(struct.unpack('<I', mu.mem_read(syms['__init_array_start'] + 4 * i, 4))[0])
call(syms['dsp_init'], s0=48000.0)
if not MODEL:
    sys.exit("emu_dsp: give a model: model=<file.osnam> (an A2-Lite .nam converted with tools/nam2os.py)")
SCRATCH = 0x20240000                                 # beyond the real OCRAM, mapped only here
MODEL_AT, IR_AT, IN, OUT, P = SCRATCH, SCRATCH + 0x10000, SCRATCH + 0x20000, SCRATCH + 0x21000, SCRATCH + 0x22000
LIGHT_AT = SCRATCH + 0x23000
if prm['amp']:
    blob = open(MODEL, 'rb').read()
    mu.mem_write(MODEL_AT, blob)
    n_prewarm = call(syms['nam_load'], (MODEL_AT, len(blob)))
    print(f"nam_load({os.path.basename(MODEL)}, {len(blob)}) -> r0 {mu.reg_read(UC_ARM_REG_R0)}, {n_prewarm} instructions incl. prewarm")
if IR:
    blob = open(IR, 'rb').read()
    mu.mem_write(IR_AT, blob)
    n = call(syms['ir_load'], (IR_AT, len(blob)))
    print(f"ir_load({os.path.basename(IR)}, {len(blob)}) -> r0 {mu.reg_read(UC_ARM_REG_R0)}, {n} instructions")
    if 'ir_set_len' in syms: call(syms['ir_set_len'], (CAB_LEN,))   # (v73)
if LIGHT:
    import zlib
    blob = open(LIGHT, 'rb').read()
    mu.mem_write(LIGHT_AT, blob)
    n = call(syms['light_load'], (LIGHT_AT, len(blob), zlib.crc32(open(MODEL, 'rb').read()) & 0xFFFFFFFF))
    print(f"light_load({os.path.basename(LIGHT)}, {len(blob)}) -> r0 {mu.reg_read(UC_ARM_REG_R0)}, {n} instructions")

x, fs = sf.read(wav, dtype='float32')
if x.ndim > 1: x = x[:, 0]
x = x[:int(fs * SECONDS)]
n_blocks = len(x) // block
mu.mem_write(P, struct.pack(f'<{len(KEYS)}f', *[prm[k] for k in KEYS]) + bytes(ORDER or [0] * 8)
             + bytes(4)                               # dsp_params.tap = NULL (no USB recording tap)
             + struct.pack('<5f', OD["od_type"], OD["k0"], OD["k1"], OD["k2"], OD["k3"])
             + struct.pack('<34f', EQ["eq_type"], *[EQ[f"eq{i}"] for i in range(16)], EQ["geq"], *[EQ[f"geq{i}"] for i in range(16)])
             + struct.pack('<16f', *FX.values()))
mu.mem_write(P + P_AMP_LIGHT, struct.pack('<f', AMP_LIGHT))
out = np.zeros(n_blocks * block, dtype=np.float32)
counts = []
for b in range(n_blocks):
    mu.mem_write(IN, x[b * block:(b + 1) * block].tobytes())
    counts.append(call(syms['dsp_process'], (IN, OUT, block, P)))
    out[b * block:(b + 1) * block] = np.frombuffer(bytes(mu.mem_read(OUT, 4 * block)), dtype=np.float32)

with tempfile.TemporaryDirectory() as t:
    sf.write(f'{t}/in.wav', x[:n_blocks * block], fs, subtype='FLOAT')
    harness = os.path.join(os.path.dirname(elf_path), '../harness/build/harness')
    subprocess.run([harness, f'{t}/in.wav', f'{t}/out.wav'] + [f'{k}={prm[k]}' for k in KEYS] + [f'{k}={v}' for k, v in OD.items()]
                   + [f'{k}={v}' for k, v in EQ.items()] + [f'{k}={v}' for k, v in FX.items()] + [f'block={block}']
                   + ([f'model={MODEL}'] if prm['amp'] else []) + ([f'ir={IR}'] if IR else [])
                   + ([f'light={LIGHT}'] if LIGHT else []) + [f'amp_light={AMP_LIGHT}', f'cab_len={CAB_LEN}']
                   + ([f'order={",".join(map(str, ORDER))}'] if ORDER else []),
                   check=True, capture_output=True)
    ref, _ = sf.read(f'{t}/out.wav', dtype='float32')
if os.environ.get('EMU_DUMP'):                       # EMU_DUMP=prefix: prefix.arm.npy / prefix.ref.npy
    np.save(os.environ['EMU_DUMP'] + '.arm.npy', out); np.save(os.environ['EMU_DUMP'] + '.ref.npy', ref[:len(out)])
d = np.max(np.abs(out - ref[:len(out)]))
rms = np.sqrt(np.mean(ref ** 2))
print(f"ARM vs desktop: max |diff| {d:.2e} ({20*np.log10(d/rms+1e-30):.1f} dB rel. RMS) over {n_blocks} blocks of {block}")
print(f"instructions per block: median {int(np.median(counts))}, max {max(counts)}; "
      f"budget at 600 MHz {block * 600_000_000 // 48000} cycles")
sys.exit(0 if d < 1e-4 else 1)
