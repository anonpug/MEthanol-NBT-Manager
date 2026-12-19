#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Draw release/icon.png, MEthanol's NBT Manager menu icon.

A rounded tile in BMW orange (#FF5500) with a white dotted gauge, as on the
dashboard's ethanol ring, around an "E". Drawn from shapes only (no fonts or
other images) at 4x and reduced, so the file can be remade exactly.
Manager wants a non-interlaced 256 x 256 8-bit RGBA PNG of at most 128 KiB.
"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SIZE, SCALE = 256, 4
TOP, BOTTOM = (0xFF, 0x7A, 0x26), (0xC2, 0x3A, 0x00)  # light top-left, dark bottom-right
WHITE = (255, 255, 255, 255)
DIM = (255, 255, 255, 90)


def draw():
    n = SIZE * SCALE
    tile = Image.new("RGBA", (n, n))
    px = tile.load()
    for y in range(n):
        for x in range(n):
            t = (x + y) / (2 * (n - 1))
            px[x, y] = tuple(round(a + (b - a) * t) for a, b in zip(TOP, BOTTOM)) + (255,)
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, n - 1, n - 1), radius=int(n * 0.2), fill=255)
    icon = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    icon.paste(tile, (0, 0), mask)

    glyph = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    g = ImageDraw.Draw(glyph)
    cx, cy, ring, dot = n / 2, n * 0.52, n * 0.33, n * 0.028
    dots, lit = 25, 15  # a 270-degree gauge open at the bottom, filled from its start
    for i in range(dots):
        angle = math.radians(135 + 270 * i / (dots - 1))  # screen angles: 135 is bottom left
        x, y = cx + ring * math.cos(angle), cy + ring * math.sin(angle)
        g.ellipse((x - dot, y - dot, x + dot, y + dot), fill=WHITE if i < lit else DIM)
    # "E" from rectangles, centred in the ring.
    w, h, bar = n * 0.24, n * 0.30, n * 0.062
    left, top = cx - w / 2, cy - h / 2
    g.rounded_rectangle((left, top, left + bar, top + h), radius=bar * 0.2, fill=WHITE)
    for y, width in ((top, w), (cy - bar / 2, w * 0.82), (top + h - bar, w)):
        g.rounded_rectangle((left, y, left + width, y + bar), radius=bar * 0.2, fill=WHITE)
    icon.alpha_composite(glyph)
    return icon.resize((SIZE, SIZE), Image.LANCZOS)


def main():
    out = Path(sys.argv[1] if len(sys.argv) > 1 else "release/icon.png")
    draw().save(out, "PNG", optimize=True)
    print(f"{out}: {out.stat().st_size} bytes")


if __name__ == "__main__":
    main()
