#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
src=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$2" --stubs "$scratch/stubs"
"$3" -target x86_64-apple-macos13 -fobjc-arc -fblocks -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$src/main.m" -o "$scratch/main.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$4" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" -o "$scratch/Client" \
        "$scratch/main.o" "$scratch/stubs/Foundation.tbd" "$scratch/stubs/CoreFoundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$1" "$scratch/Client" || status=$?
    if [ "$status" != 73 ]; then
        echo "NSItemProvider $fixups: expected 73, got $status" >&2
        exit 1
    fi
    echo "NSItemProvider $fixups: replacement teardown, type order and asynchronous load/error passed"
done
