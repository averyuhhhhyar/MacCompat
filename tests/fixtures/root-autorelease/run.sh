#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
runner=$1
writer=$2
clang=$3
linker=$4
objc=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home

libdir=$(dirname -- "$objc")
"$clang" -fobjc-runtime=gnustep-2.0 -fno-objc-arc -fblocks -Wall -Wextra -Wpedantic -Werror \
    -isystem "$libdir/../include" "$fixtures/legacy.m" "$objc" -Wl,-rpath,"$libdir" \
    -o "$scratch/legacy"
"$scratch/legacy"

mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
compile() {
    "$clang" -target x86_64-apple-macos13 -O1 -fblocks -fno-stack-protector \
        -Wall -Wextra -Wpedantic -Werror "$@"
}
compile -fno-objc-arc -c "$fixtures/main.m" -o "$scratch/main.o"
compile -fobjc-arc -c "$fixtures/arc.m" -o "$scratch/arc.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/RootPool" "$scratch/main.o" "$scratch/arc.o" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$runner" "$scratch/RootPool" || status=$?
    test "$status" -eq 73 || { echo "$fixups: expected guest return 73, got $status" >&2; exit 1; }
done
