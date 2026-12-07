#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
fixtures=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
system=$scratch/stubs/libSystem.B.dylib.tbd
dylib=$scratch/libCallbacks.dylib

for source in main library; do
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror -c "$fixtures/$source.c" -o "$scratch/$source.o"
done
for fixups in -no_fixup_chains -fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -dylib \
        -install_name @executable_path/libCallbacks.dylib -o "$dylib" "$scratch/library.o" "$system"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/ExitApp" "$scratch/main.o" "$dylib" "$system"
    for mode in R X; do
        status=0
        LOGIC_COMPAT_LOG_LEVEL=error "$launcher" "$scratch/ExitApp" "$mode" \
            >"$scratch/output" || status=$?
        printf 'bi|ecda|%shgf' "$mode" >"$scratch/expected"
        if [ "$status" -ne 73 ] || ! cmp "$scratch/expected" "$scratch/output"; then
            echo "cxa atexit ($fixups, $mode): status $status, stdout bytes:" >&2
            od -An -tc "$scratch/output" >&2
            exit 1
        fi
    done
done
