#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
python=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home LOGIC_COMPAT_LOG_LEVEL=info
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
for source in guest dependency; do
    "$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
        -c "$fixtures/$source.c" -o "$scratch/$source.o"
done

system=$scratch/stubs/libSystem.B.dylib.tbd
"$clang" -target x86_64-apple-macos13 -c "$fixtures/unused_template.s" -o "$scratch/unused.o"
for fixups in -no_fixup_chains -fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/UnusedTemplate" "$scratch/unused.o" "$system"
    status=0
    "$launcher" "$scratch/UnusedTemplate" || status=$?
    test "$status" -eq 73
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -dylib \
        -install_name @executable_path/dependency.dylib -o "$scratch/dependency.dylib" \
        "$scratch/dependency.o" "$system"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/Guest" "$scratch/guest.o" -needed_library "$scratch/dependency.dylib" "$system"
    "$python" "$fixtures/check.py" "$launcher" "$scratch/Guest" "$fixups"
    for layout in WITH_DESCRIPTOR WITHOUT_DESCRIPTOR; do
        "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror -D"$layout" \
            -c "$fixtures/unmatched.c" -o "$scratch/unmatched.o"
        "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
            -o "$scratch/Unmatched" "$scratch/unmatched.o" "$system"
        status=0
        "$launcher" "$scratch/Unmatched" >"$scratch/unmatched.log" 2>&1 || status=$?
        if [ "$status" -ne 1 ] || ! grep -Fq '__tlv_bootstrap bind outside a TLV descriptor' "$scratch/unmatched.log"; then
            cat "$scratch/unmatched.log" >&2
            exit 1
        fi
    done
done
