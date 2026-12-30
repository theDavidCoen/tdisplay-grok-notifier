#!/usr/bin/env python3
"""Rasterize Space Grotesk into LovyanGFX/TFT_eSPI VLW smooth-font arrays."""
from __future__ import annotations

import argparse
from pathlib import Path

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
from PIL import Image, ImageDraw, ImageFont

# Printable ASCII plus a few UI glyphs.
CHARS = [chr(c) for c in range(32, 127)] + ["·", "•"]

SIZES = {
    12: (500, 600),
    13: (500,),
    14: (500, 600),
    18: (600,),
    20: (600,),
    28: (500,),
}


def be32(n: int) -> bytes:
    n = int(n) & 0xFFFFFFFF
    return n.to_bytes(4, "big")


def instantiate(src: Path, weight: int, dest: Path) -> None:
    font = TTFont(src)
    instantiateVariableFont(font, {"wght": weight}, inplace=True)
    dest.parent.mkdir(parents=True, exist_ok=True)
    font.save(dest)


def render_vlw(ttf: Path, size: int) -> bytes:
    font = ImageFont.truetype(str(ttf), size)
    ascent, descent = font.getmetrics()
    glyphs = []
    bitmaps = bytearray()

    for ch in CHARS:
        bbox = font.getbbox(ch, anchor="ls")
        # bbox: left, top, right, bottom relative to baseline (ls)
        left, top, right, bottom = bbox
        width = max(0, right - left)
        height = max(0, bottom - top)
        advance = int(round(font.getlength(ch)))
        if width == 0 or height == 0:
            glyphs.append(
                {
                    "unicode": ord(ch),
                    "height": 0,
                    "width": 0,
                    "advance": max(advance, size // 3 if ch == " " else 0),
                    "dy": 0,
                    "dx": 0,
                    "bitmap": b"",
                }
            )
            continue

        img = Image.new("L", (width, height), 0)
        draw = ImageDraw.Draw(img)
        # Draw so the glyph's ink sits at (0,0) of the bitmap.
        draw.text((-left, -top), ch, font=font, fill=255, anchor="lt")
        # Pillow's "lt" is top-left of the em, not ink. Re-render with baseline.
        img = Image.new("L", (width + 4, height + 4), 0)
        draw = ImageDraw.Draw(img)
        draw.text((2 - left, 2 - top), ch, font=font, fill=255, anchor="ls")
        # Crop to ink
        ink = img.getbbox()
        if not ink:
            glyphs.append(
                {
                    "unicode": ord(ch),
                    "height": 0,
                    "width": 0,
                    "advance": advance,
                    "dy": 0,
                    "dx": 0,
                    "bitmap": b"",
                }
            )
            continue
        cropped = img.crop(ink)
        width, height = cropped.size
        # After drawing at (2-left, 2-top) with anchor ls, ink origin:
        ink_left = ink[0]
        ink_top = ink[1]
        # baseline is at y = 2 - top + top wait: anchor ls means y is baseline.
        # We drew at y = 2 - top, and top is typically negative, so baseline y = 2 - top.
        baseline_y = 2 - top
        dy = baseline_y - ink_top  # pixels from baseline up to top of bitmap
        dx = ink_left - (2 - left) + left  # left side bearing
        # Simpler reconstruction:
        # draw origin x = 2 - left, ink starts at ink_left, so bearing = ink_left - (2 - left)
        dx = ink_left - (2 - left)
        bitmap = cropped.tobytes()
        glyphs.append(
            {
                "unicode": ord(ch),
                "height": height,
                "width": width,
                "advance": max(advance, width + max(dx, 0)),
                "dy": int(dy),
                "dx": int(dx),
                "bitmap": bitmap,
            }
        )
        bitmaps.extend(bitmap)

    out = bytearray()
    out += be32(len(glyphs))
    out += be32(11)  # version
    out += be32(size)
    out += be32(0)  # mboxY deprecated
    out += be32(ascent)
    out += be32(descent)
    for g in glyphs:
        out += be32(g["unicode"])
        out += be32(g["height"])
        out += be32(g["width"])
        out += be32(g["advance"])
        out += be32(g["dy"])
        out += be32(g["dx"])
        out += be32(0)
    out += bitmaps
    return bytes(out)


def c_array(name: str, data: bytes) -> str:
    lines = [
        "#pragma once",
        "#include <stdint.h>",
        f"// VLW smooth font, {len(data)} bytes",
        f"static const uint8_t {name}[] = {{",
    ]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i : i + 16])
        lines.append(f"  {chunk},")
    lines.append("};")
    lines.append(f"static const unsigned {name}_len = {len(data)};")
    lines.append("")
    return "\n".join(lines)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ttf", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()

    tmp = args.out / "_ttf"
    tmp.mkdir(parents=True, exist_ok=True)
    args.out.mkdir(parents=True, exist_ok=True)

    for size, weights in SIZES.items():
        for weight in weights:
            inst = tmp / f"SpaceGrotesk-{weight}.ttf"
            if not inst.exists():
                instantiate(args.ttf, weight, inst)
            data = render_vlw(inst, size)
            name = f"SpaceGrotesk{size}w{weight}"
            header = args.out / f"{name}.h"
            header.write_text(c_array(name, data))
            print(f"{header.name}: {len(data)} bytes")


if __name__ == "__main__":
    main()
