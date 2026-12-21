#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Check that NBT Manager accepts a package made from release/package.args and a
# built program: package it with Manager's own tools/package.py, signed with a
# throwaway key made here and deleted again, and read it back with Manager's
# nbt-verify. Never uses or asks for the owner's key; keeps no package.
#
#   tools/verify_package.sh <manager checkout> <nbt-verify> <program> [platform]
#
# With PACKAGE and PUBLIC_KEY set, checks that finished package instead (the
# program is then not used): a release, before it is published.
set -eu
[ $# -ge 3 ] && [ $# -le 4 ] || { sed -n '3,13p' "$0" >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
manager=$1 verify=$2 program=$3 platform=${4:-qnx6.5-armv7le}
if [ -n "${PACKAGE:-}" ]; then
  exec "$verify" --platform "$platform" "$PACKAGE" "${PUBLIC_KEY:?the public key it is signed for}" methanol nbt_6.5_armv7
fi
program=$(CDPATH= cd -- "$(dirname -- "$program")" && pwd)/$(basename -- "$program")
scratch=$(mktemp -d "${TMPDIR:-/tmp}/MEthanol-verify.XXXXXX")
trap 'rm -rf "$scratch"' EXIT
openssl genpkey -quiet -algorithm RSA -pkeyopt rsa_keygen_bits:3072 -out "$scratch/key.pem"
openssl pkey -in "$scratch/key.pem" -pubout -out "$scratch/public.pem"
manager=$(CDPATH= cd -- "$manager" && pwd)
verify=$(CDPATH= cd -- "$(dirname -- "$verify")" && pwd)/$(basename -- "$verify")
cd "$root"  # release/package.args names its icon from here
python3 -B "$manager/tools/package.py" @release/package.args --version 0.0.0-check --sequence 1 \
  --platform "$platform" --key "$scratch/key.pem" --output "$scratch/check.nbt" "$program"
"$verify" --platform "$platform" "$scratch/check.nbt" "$scratch/public.pem" methanol nbt_6.5_armv7 | tee "$scratch/out"
grep -qxF version=0.0.0-check "$scratch/out" && grep -qxF sequence=1 "$scratch/out"
# One changed byte must be refused, or this check proves nothing.
python3 - "$scratch/check.nbt" <<'PY'
import sys
with open(sys.argv[1], "r+b") as f:
    f.seek(-1, 2); b = f.read(1); f.seek(-1, 2); f.write(bytes([b[0] ^ 1]))
PY
if "$verify" --platform "$platform" "$scratch/check.nbt" "$scratch/public.pem" methanol nbt_6.5_armv7 >/dev/null 2>&1; then
  echo "nbt-verify accepted a damaged package" >&2; exit 1
fi
echo "NBT Manager's checker accepts the package ($platform) and refuses a damaged copy."
