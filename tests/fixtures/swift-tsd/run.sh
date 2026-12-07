#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
runner=$1 writer=$2 clang=$3 linker=$4
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
cat > "$scratch/worker.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libSwiftTSDTest.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _run_worker ]
...
STUB
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -nostdlibinc -fno-builtin \
    -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/main.c" -o "$scratch/main.o"
for kind in no_fixup_chains fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "-$kind" -e _main \
        -o "$scratch/$kind" "$scratch/main.o" "$scratch/stubs/libSystem.B.dylib.tbd" \
        "$scratch/worker.tbd"
done
MACCOMPAT_SWIFT_TSD_FIXTURES=$scratch "$runner"
