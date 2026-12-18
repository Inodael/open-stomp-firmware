#!/usr/bin/env python3
"""Render the Settings home's card icons (18 x 18, 2-bit coverage) into firmware/apps/v7-ui/icons.h, and the blocks'
icons (Home's chain view, #79) into firmware/ui/blkicons.h.

    nix shell nixpkgs#librsvg nixpkgs#python3Packages.pillow -c python3 tools/mkicons.py

Each icon is an SVG on a 24 x 24 grid (the Settings mockup's), drawn white on black by rsvg-convert at 4x and averaged
down to 18 x 18, then stored as 2 bits a pixel (0 none .. 3 full), row-major, the first pixel in the low bits.
ui.c draws them in the card's colour (ui_icon). The colours are main.c's (the groups table)."""
import io
import subprocess
from pathlib import Path

from PIL import Image

S = 18
ICONS = {   # name: SVG body (stroke 1.8, round caps / joins, no fill unless given)
    "footswitches": '<rect x="2.5" y="12" width="19" height="9" rx="1.5"/><path d="M5.5 12V10h4v2M14.5 12V10h4v2"/>'
                    '<rect x="6.25" y="3.5" width="2.5" height="6.5" rx="1"/><rect x="15.25" y="3.5" width="2.5" height="6.5" rx="1"/>'
                    '<circle cx="12" cy="16.5" r="1.7"/>',
    "knob": '<circle cx="12" cy="13" r="7"/><path d="M12 13l3-4"/><path d="M4 5l1.5 1.5M20 5l-1.5 1.5M12 2v2"/>',
    "sound": '<path d="M3 9h18"/><path d="M3 15h4l3-6 4 10 3-7 1 3h3"/>',
    "mixer": '<path d="M6 3v18M12 3v18M18 3v18"/><rect x="3.5" y="13" width="5" height="3" rx="1" fill="black"/>'
             '<rect x="9.5" y="6" width="5" height="3" rx="1" fill="black"/><rect x="15.5" y="10" width="5" height="3" rx="1" fill="black"/>',
    "dsp": '<path d="M4 17a8 8 0 1 1 16 0"/><path d="M12 17l4-5"/><path d="M4 20h16"/>',
    "appearance": '<rect x="3" y="4" width="18" height="13" rx="2"/><path d="M8 21h8M12 17v4"/>',
    "midi": '<circle cx="12" cy="12" r="9"/><circle cx="7.5" cy="12" r="1.3" fill="white" stroke="none"/>'
            '<circle cx="16.5" cy="12" r="1.3" fill="white" stroke="none"/><circle cx="9" cy="8.5" r="1.3" fill="white" stroke="none"/>'
            '<circle cx="15" cy="8.5" r="1.3" fill="white" stroke="none"/><circle cx="12" cy="7" r="1.3" fill="white" stroke="none"/>'
            '<path d="M10 17.5h4"/>',
    "usb": '<path d="M9 3v5M15 3v5"/><path d="M6 8h12v3a6 6 0 0 1-12 0z"/><path d="M12 17v4"/>',
    "power": '<rect x="2" y="7" width="17" height="10" rx="2"/><path d="M22 11v2"/><path d="M11 9l-2 3h3l-2 3"/>',
    "expression": '<rect x="2.5" y="16" width="19" height="4.5" rx="1.2"/><path d="M4 12.5L19.5 6.5l1 2.6L5 15z"/><path d="M12 12v4"/>',
    "info": '<circle cx="12" cy="12" r="9"/><path d="M12 11v6"/><path d="M12 7.5v.01"/>',
    "developer": '<path d="M14.7 6.3a4 4 0 0 0-5.4 5.4L4 17l3 3 5.3-5.3a4 4 0 0 0 5.4-5.4l-2.5 2.5-2.4-.6-.6-2.4z"/>',
}
BLOCKS = {  # #79: the blocks, in ui.h's UI_IC_* order (from the Home mockups' drawings)
    "gate": '<path d="M2 12c1.2-7 2.6-7 3.8 0s2.6 5 3.8 0 1.6-2.5 2.6 0"/><path d="M14 5v14"/><path d="M14 12h8"/>',
    "od": '<path d="M2 12l3-6h4l6 12h4l3-6"/>',
    "amp": '<rect x="2" y="5" width="20" height="14" rx="2.5"/><path d="M6 14.5h12"/>'
           '<circle cx="7" cy="9.5" r="1.3" fill="white" stroke="none"/><circle cx="10.3" cy="9.5" r="1.3" fill="white" stroke="none"/>'
           '<circle cx="13.7" cy="9.5" r="1.3" fill="white" stroke="none"/><circle cx="17" cy="9.5" r="1.3" fill="white" stroke="none"/>',
    "cab": '<rect x="3" y="3" width="18" height="18" rx="2.5"/><circle cx="12" cy="12" r="5.5"/>'
           '<circle cx="12" cy="12" r="1.8" fill="white" stroke="none"/>',
    "eq": '<path d="M6 3v18M12 3v18M18 3v18"/><rect x="3.5" y="14" width="5" height="3" rx="1" fill="white"/>'
          '<rect x="9.5" y="6" width="5" height="3" rx="1" fill="white"/><rect x="15.5" y="11" width="5" height="3" rx="1" fill="white"/>',
    "mod": '<path d="M2 12c1.75-5 3.25-5 5 0s3.25 5 5 0 3.25-5 5 0 3.25 5 5 0"/>',
    "delay": '<path d="M5 4v16" stroke-width="2.8"/><path d="M11.3 7v10" stroke-width="2.6"/><path d="M17.3 9.5v5" stroke-width="2.4"/>',
    "rev": '<circle cx="5" cy="12" r="1.8" fill="white" stroke="none"/><path d="M8.5 8.5a5 5 0 0 1 0 7"/>'
           '<path d="M11.4 5.6a9 9 0 0 1 0 12.8"/><path d="M14.2 2.8a13 13 0 0 1 0 18.4"/>',
    "wah": '<path d="M2 19h20"/><path d="M4 16L20 9.5" stroke-width="2.6"/><circle cx="12" cy="15" r="1.8" fill="white" stroke="none"/>',
    "split": '<path d="M2 12h5l5-5h10M7 12l5 5h10"/>',
}
HOME = {   # the Tiny Stomp's Performance Home: its Settings (SYS) and Save (SAVE) shortcuts, top left
    "wrench": '<circle cx="15.5" cy="8.5" r="5.5" fill="white" stroke="none"/><path d="M14 10L4.5 19.5" stroke-width="3.6"/>'
              '<path d="M15.5 8.5L21 3" stroke="black" stroke-width="3.6" stroke-linecap="butt"/>',
    "save": '<path d="M5 3h11l5 5v11a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z"/><path d="M7 3v5h8V3"/>'
            '<rect x="7" y="13" width="10" height="8" rx="1"/>',
}
OUT = Path(__file__).resolve().parent.parent / "firmware/apps/v7-ui/icons.h"
BOUT = Path(__file__).resolve().parent.parent / "firmware/ui/blkicons.h"


def render(body):
    k = 4
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{S * k}" height="{S * k}" viewBox="0 0 24 24">'
           f'<rect width="24" height="24" fill="black"/><g fill="none" stroke="white" stroke-width="2" '
           f'stroke-linecap="round" stroke-linejoin="round">{body}</g></svg>')
    png = subprocess.run(["rsvg-convert", "-f", "png"], input=svg.encode(), capture_output=True, check=True).stdout
    im = Image.open(io.BytesIO(png)).convert("L").resize((S, S), Image.BOX)
    return [min(3, round(v / 255 * 3 + 0.15)) for v in im.tobytes()]


def write(out, icons, head, prefix, table=None, extra=None):
    lines = [head]
    for name, body in {**icons, **(extra or {})}.items():
        px = render(body)
        by = bytearray((S * S + 3) // 4)
        for i, v in enumerate(px):
            by[i >> 2] |= v << (2 * (i & 3))
        lines.append(f"static const uint8_t {prefix}{name}[{len(by)}] = {{{', '.join(str(b) for b in by)}}};")
        print(name)
        for r in range(S):
            print("".join(" .+#"[px[r * S + c]] for c in range(S)))
    if table:
        lines.append(f"static const uint8_t *const {table}[{len(icons)}] = {{{', '.join(prefix + n for n in icons)}}};")
    out.write_text("\n".join(lines) + "\n")
    print("wrote", out)


write(OUT, ICONS, "/* Generated by tools/mkicons.py: the Settings home's card icons, 18 x 18, 2 bits a pixel. Do not edit. */\n"
      "#define ICON_S 18", "ic_")
write(BOUT, BLOCKS, "/* Generated by tools/mkicons.py: the blocks' icons (Home's chain view, #79), 18 x 18, 2 bits a pixel, "
      "in UI_IC_* order (from 1); then the Tiny Stomp's Home shortcuts. Do not edit. */", "bi_", "blk_icon", HOME)
