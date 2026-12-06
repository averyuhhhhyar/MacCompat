#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
stub_writer=$2
clang=$3
linker=$4
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home

mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -O1 -fobjc-arc -fblocks -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_dispatch_app.m" -o "$scratch/dispatch.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/Dispatch" "$scratch/dispatch.o" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    env -u DISPLAY "$launcher" "$scratch/Dispatch"
    echo "Dispatch ($fixups): main and private serial queue ordering, ARC lifetimes, once and timers verified"
done
