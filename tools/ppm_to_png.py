#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Convert 1280x480 PPM captures to lossless RGB PNGs (standard library only).

Usage: python3 tools/ppm_to_png.py OUTPUT_DIR CAPTURE.ppm [CAPTURE.ppm ...]
Each NAME.ppm becomes OUTPUT_DIR/NAME.png."""
import struct
import sys
import zlib
from pathlib import Path


def chunk(tag, body):
    return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))


def convert(src, dest):
    magic, size, limit, rgb = src.read_bytes().split(b"\n", 3)
    width, height = map(int, size.split())
    if magic != b"P6" or limit != b"255" or len(rgb) != width * height * 3:
        raise SystemExit(f"not a binary RGB PPM: {src}")
    stride = width * 3
    raw = b"".join(b"\0" + rgb[y * stride:(y + 1) * stride] for y in range(height))
    dest.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    out = Path(argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for name in argv[2:]:
        src = Path(name)
        convert(src, out / (src.stem + ".png"))


if __name__ == "__main__":
    main(sys.argv)
