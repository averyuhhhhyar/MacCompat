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
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_carbon_layout.m" -o "$scratch/layout.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/Layout" "$scratch/layout.o" "$scratch/stubs/Carbon.tbd" \
        "$scratch/stubs/CoreServices.tbd" \
        "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    env -u DISPLAY "$launcher" "$scratch/Layout" -
    if [ -n "${DISPLAY:-}" ]; then
        "$launcher" "$scratch/Layout" ${LOGIC_TEST_LAYOUT_Y:+"$LOGIC_TEST_LAYOUT_Y"}
        echo "Carbon layout ($fixups): UCKeyTranslate decoded XKB snapshot"
    fi
done
