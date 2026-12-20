#!/usr/bin/env python3
"""The firmware in the emulator, as a pedal on a serial port: for working on Open Stomp Manager without a pedal.

    cd firmware && nix develop -c sh -c 'make OUT=build build/v7-ui.bin && python3 -I ../tools/pedal_pty.py'
    # then, in the Manager's checkout (a debug build):
    STOMP_FIRMWARE_PORT=/tmp/open-stomp-pty pnpm tauri dev

It starts firmware/build/v7-ui.elf the way tools/guide_screens.py does (the same slots and presets), opens a
pseudo-terminal and links it at /tmp/open-stomp-pty (--link), and passes each line that comes in to the firmware's
own command(): what the firmware writes back goes out unchanged. Once a second it sends a status line, which the
real firmware builds inside main() and the emulator can't run: this one has the values the Manager shows (every
key, the preset, the scene, the chain, the amp model and IR, a battery), not the audio and timing figures.

Not there: audio, uploads (importing a model or IR), screen sharing, Bluetooth. The pedal starts fresh each time;
nothing is saved.
"""
import argparse
import fcntl
import os
import select
import struct
import sys
import termios
import time
import tty
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import guide_screens as gs  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--link", default="/tmp/open-stomp-pty", help="a symlink to the pseudo-terminal")
    ap.add_argument("--tiny", action="store_true", help="a Tiny Stomp")
    ap.add_argument("--preset", type=int, default=4, help="the preset to start on")
    a = ap.parse_args()

    elf = gs.ROOT / "firmware" / "build" / "v7-ui.elf"
    if not elf.exists():
        sys.exit(f"no {elf}: build the firmware first (cd firmware && make OUT=build build/v7-ui.bin)")
    import subprocess
    nam = subprocess.run([str(gs.ROOT / "tests" / "test_nam.sh")], capture_output=True, text=True, check=True).stdout.strip()
    p = gs.Pedal(elf, nam, tiny=a.tiny)
    p.is_tiny = a.tiny
    gs.presets(p)

    master, slave = os.openpty()
    tty.setraw(slave)
    os.set_blocking(master, False)                         # (no one reading: the output is dropped, as USB's is)
    out = p.usb_out
    p.usb_host = True

    p.cmd(f"preset {a.preset}")
    out.clear()

    link = Path(a.link)
    if link.is_symlink() or link.exists():
        link.unlink()
    link.symlink_to(os.ttyname(slave))
    print(f"an emulated {'Tiny Stomp' if a.tiny else 'Dual Stomp Lite'} on {os.ttyname(slave)} ({link}); Ctrl-C ends it")

    start, last_status, line = time.monotonic(), 0.0, bytearray()
    try:
        while True:
            r, _, _ = select.select([master], [], [], 0.05)
            if r:
                try:
                    got = os.read(master, 4096)
                except (BlockingIOError, OSError):
                    got = b""
                for b in got:
                    if b in (10, 13):
                        if line:
                            text = line.decode(errors="replace")
                            line.clear()
                            p.cmd(text)
                            if not out.endswith(b"\n"):
                                out.extend(b"\r\n")
                    else:
                        line.append(b)
            now = time.monotonic()
            if now - last_status >= 1.0:
                last_status = now
                fcntl.ioctl(slave, termios.TIOCNXCL)           # (the Manager opens it exclusive; the flag outlives
                                                               # it while this end is open: the next open would fail)
                p.tick()
                p.call("pd_poll")                              # (build 124: the pedals: learning, their pages)
                out.extend(status(p, now - start).encode())
            if out:
                try:
                    del out[:os.write(master, bytes(out))]
                except (BlockingIOError, OSError):
                    if len(out) > 32768:                    # nobody has read for a while: drop it
                        out.clear()
    except KeyboardInterrupt:
        pass
    finally:
        if link.is_symlink():
            link.unlink()


def status(p, t):
    """A status line (main.c builds the real one): the fields the Manager reads. (No volume knob: 75 %.)"""
    s, rd = p.sym, p.rd
    i32 = lambda name: struct.unpack("<i", p.mu.mem_read(s[name], 4))[0]
    f = [f"t={t:.3f}", f"dsp={p.dsp_load() / 10:.1f}", "max=0", "ovl=0", "err=0", "rate=48000", "ui=home",
         "midi_rx=0", "midi_tx=0", "ble=off", "bpm=0", f"scene={i32('scene_cur') + 1}", "loop=empty",
         "loop_len_ms=0", "loop_pos_ms=0", "loop_undo=0", "drums=0", "cc=0/0", "cc_learn=0", "btn_learn=-",
         f"fs_mode={round(p.getf('s_fs_mode'))}", "scene_vals=0", f"preset={i32('preset_cur') + 1}",
         f"edited={p.call('p_edited')}", f"model={3 if p.is_tiny else 2}", f"exp=0,0,0,A,0,0,0,0,0,0,0,{i32('pl_mode')}"]
    pd = []                                                # (build 124: each pedal's state, position, reading: pdr[])
    for d in range(8):
        pos, _, st, raw = struct.unpack("<ffii", p.mu.mem_read(s["pdr"] + 24 * d, 16))
        pd.append(f"{st}:{'-' if pos < 0 else round(pos * 100)}:{'-' if raw < 0 else raw}")
    f.append("pd=" + ",".join(pd))
    for k in range(p.size["keys"] // 20):
        e = s["keys"] + 20 * k
        name = bytes(p.mu.mem_read(rd(e), 32)).split(b"\0")[0].decode()
        v = struct.unpack("<f", p.mu.mem_read(rd(e + 4), 4))[0]
        f.append(f"{name}={v:.3f}")
    f += [f"level={p.getf('level') or 0.75:.3f}", "in=-24.0", "fb=1", f"theme={round(p.getf('set_theme'))}", "bat=78", "bat_mv=3950", "vbus=1", "host=1",
          "charging=0", "paused=0"]
    for kind, key, names in (("nam", "amp_model", gs.NAM_NAMES), ("ir", "cab_ir", gs.IR_NAMES)):
        i = round(p.getf(key))
        f.append(f"{kind}={names[i].replace(' ', '_') if 0 <= i < len(names) else 'none'}")
    if "nz_status" in s:                                   # (#98, build 163: the firmware's own nz= nz_learn=)
        p.mu.mem_write(gs.BUF, b"\0" * 64)
        p.call("nz_status", gs.BUF)
        f.append(bytes(p.mu.mem_read(gs.BUF, 64)).split(b"\0")[0].decode().strip())
    return " ".join(f) + " ir_skip=0\r\n"


if __name__ == "__main__":
    main()
