#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
ld=$4
context_runner=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
cat > "$scratch/frame.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libFrameTest.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _capture_caller ]
...
STUB
for frame in cleanup catch main; do
    "$clang" -target x86_64-apple-macos13 -O1 -fno-omit-frame-pointer -fexceptions \
        -fobjc-exceptions -Wall -Wextra -Wpedantic -Werror \
        -c "$fixtures/macho_unwind_$frame.m" -o "$scratch/$frame.o"
done
for frame in context raise; do
    "$clang" -target x86_64-apple-macos13 -O1 -ffreestanding -fno-omit-frame-pointer -fexceptions \
        -fobjc-exceptions -Wall -Wextra -Wpedantic -Werror \
        -c "$fixtures/macho_unwind_$frame.m" -o "$scratch/$frame.o"
done
"$clang" -target x86_64-apple-macos13 -ffreestanding -nostdlibinc -std=c11 -O1 \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_unwind_delete.c" -o "$scratch/delete.o"
for fixups in fixup_chains no_fixup_chains; do
    "$ld" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "-$fixups" \
        -o "$scratch/ExceptionApp" "$scratch/main.o" "$scratch/cleanup.o" "$scratch/catch.o" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$launcher" "$scratch/ExceptionApp" || status=$?
    test "$status" -eq 73 || { echo "$fixups: expected 73, got $status" >&2; exit 1; }
    echo "$fixups: one cleanup, continued after catch, returned 73"
    "$ld" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "-$fixups" \
        -o "$scratch/DeleteException" "$scratch/delete.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$launcher" "$scratch/DeleteException" || status=$?
    test "$status" -eq 73 || { echo "$fixups: DeleteException returned $status" >&2; exit 1; }
    "$ld" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "-$fixups" \
        -o "$scratch/ReadContext" "$scratch/context.o" "$scratch/frame.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$context_runner" "$scratch/ReadContext" || status=$?
    test "$status" -eq 73 || { echo "$fixups: ReadContext returned $status" >&2; exit 1; }
    "$ld" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "-$fixups" \
        -o "$scratch/RaiseException" "$scratch/raise.o" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$launcher" "$scratch/RaiseException" || status=$?
    test "$status" -eq 73 || { echo "$fixups: RaiseException returned $status" >&2; exit 1; }
done
