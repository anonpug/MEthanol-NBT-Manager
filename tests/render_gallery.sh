#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Usage: NBT_SDK_DIR=/path/to/sdk tests/render_gallery.sh OUTPUT_DIR
# Build an isolated offscreen test; never writes into the SDK or runs a vehicle module.
set -euo pipefail

if [[ $# != 1 || -z "${1:-}" ]]; then
  echo "usage: NBT_SDK_DIR=/path/to/sdk tests/render_gallery.sh OUTPUT_DIR" >&2
  exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
sdk=$(cd "${NBT_SDK_DIR:-$root/../sdk}" && pwd)
# Share make's SDK revision / clean submodule checks rather than maintaining a second pin.
python3 "$root/tools/check_build.py" sdk-key "$sdk" >/dev/null
mkdir -p "$1"
out=$(cd "$1" && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/methanol-gallery.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/images"

make --no-print-directory -s -C "$sdk" -j"${JOBS:-4}" BUILD_DIR="$tmp/sdk" \
  CXXFLAGS='-Ithird_party/OpenGL-Registry/api -Ithird_party/EGL-Registry/api' \
  "$tmp/sdk/ui-gallery"
incs=(-I"$root/src" -I"$sdk/include" -I"$sdk/ui/lvgl" -isystem "$sdk/third_party/lvgl"
      -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE)
libs=(-L"$tmp/sdk/lib" -Wl,--start-group -lnbt-ui-host -lnbt-ui-text-host
      -lnbt-ui-fonts-host -lnbt-lvgl-host -Wl,--end-group -lm)
for unit in mix state; do
  "${CC:-cc}" -std=c99 -O2 -c "$root/src/core/methanol_$unit.c" -o "$tmp/$unit.o"
done
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -DME_HOST_PREVIEW=1 "${incs[@]}" \
  "$root/tests/render_gallery.cpp" "$tmp/mix.o" "$tmp/state.o" "$sdk/src/back_gesture.cpp" \
  "$sdk/src/readers/gamepad_input.cpp" "$sdk/src/readers/gamepad_wire.cpp" \
  "${libs[@]}" -o "$tmp/gallery"
"$tmp/gallery" "$tmp/images"

# Separate compilation with no synthetic-input macro: still a CPU render, not a car screenshot.
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -DME_QA_LOCKED_CANVAS=1 "${incs[@]}" \
  "$root/tests/render_gallery.cpp" "${libs[@]}" -o "$tmp/locked-canvas"
"$tmp/locked-canvas" "$tmp/images"

# Lossless RGB PNGs; Python standard library only. No windowing, browser or image package.
python3 - "$tmp/images" "$out" <<'PY'
import struct
import sys
import zlib
from pathlib import Path

def chunk(tag, body):
    return (struct.pack(">I", len(body)) + tag + body
            + struct.pack(">I", zlib.crc32(tag + body)))

source, dest = map(Path, sys.argv[1:])
frames = sorted(source.glob("*.ppm"))
if len(frames) != 18:
    raise SystemExit("incomplete gallery")
for frame in frames:
    magic, size, limit, rgb = frame.read_bytes().split(b"\n", 3)
    if (magic, size, limit, len(rgb)) != (b"P6", b"1280 480", b"255", 1280*480*3):
        raise SystemExit(f"incomplete or unexpected frame: {frame.name}")
    stride = 1280 * 3
    scan = b"".join(b"\0" + rgb[row:row + stride] for row in range(0, len(rgb), stride))
    image = (b"\x89PNG\r\n\x1a\n"
             + chunk(b"IHDR", struct.pack(">IIBBBBB", 1280, 480, 8, 2, 0, 0, 0))
             + chunk(b"IDAT", zlib.compress(scan, 9)) + chunk(b"IEND", b""))
    (dest / (frame.stem + ".png")).write_bytes(image)
print(f"Validated and wrote {len(frames)} synthetic/locked off-car renders to {dest}")
PY
