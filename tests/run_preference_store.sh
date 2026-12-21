#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Standalone host tests only: no app build, filesystem migration or vehicle.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
core=${1:-"$root/src"}
scratch=$(mktemp -d "${TMPDIR:-/tmp}/MEthanol-prefs-build.XXXXXX")
trap 'rm -f "$scratch/mix.o" "$scratch/state.o" "$scratch/test-native" "$scratch/test-qnx-call-path"; rmdir "$scratch"' EXIT
cc=${CC:-cc}
cxx=${CXX:-c++}
# Extra flags for every step, split at spaces (make test-asan).
sanitize=${SANITIZE:-}
"$cc" $sanitize -std=c99 -O2 -Wall -Wextra -Werror -pedantic -c "$core/core/methanol_mix.c" -o "$scratch/mix.o"
"$cc" $sanitize -std=c99 -O2 -Wall -Wextra -Werror -pedantic -c "$core/core/methanol_state.c" -o "$scratch/state.o"

compile_and_run() {
  profile=$1
  wrap_rename=$2
  shift 2
  "$cxx" $sanitize -std=c++11 -O2 -Wall -Wextra -Werror -pedantic -fno-exceptions -fno-rtti -UNDEBUG \
    "$@" -I"$core" -I"$root/src" "$root/src/preference_store.cpp" "$root/tests/test_preference_store.cpp" \
    "$scratch/state.o" "$scratch/mix.o" -Wl,--wrap=write,--wrap=fsync,--wrap="$wrap_rename" \
    -lm -o "$scratch/test-$profile"
  "$scratch/test-$profile"
}

compile_and_run native renameat
compile_and_run qnx-call-path rename -DME_PREFS_MANAGER_QNX6=1
