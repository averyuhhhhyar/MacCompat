#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1 writer=$2 clang=$3 linker=$4 driver=$5
fixtures=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
scratch=$(CDPATH='' cd -P -- "$scratch" && pwd -P)
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/guest.c" -o "$scratch/guest.o"
"$clang" -target x86_64-apple-macos13 -c "$fixtures/markers.s" -o "$scratch/markers.o"
for mode in -fixup_chains -no_fixup_chains; do
    root=$scratch/$mode
    mkdir "$root"
    dylib=$root/markers.dylib
    guest=$root/Query
    "$linker" -arch x86_64 -platform_version macos 13 13 "$mode" -dylib -segprot __XONLY x x \
        -install_name @loader_path/markers.dylib -o "$dylib" "$scratch/markers.o"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$mode" -e _main -export_dynamic \
        -o "$guest" "$scratch/guest.o" "$dylib" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$launcher" "$guest" "$guest" "$dylib"
    MACCOMPAT_IMAGE_QUERY_GUEST=$guest "$driver"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$mode" -dylib -x -segprot __XONLY x x \
        -install_name @loader_path/markers.dylib -o "$dylib" "$scratch/markers.o"
    "$launcher" "$guest" "$guest" "$dylib" stripped
done
