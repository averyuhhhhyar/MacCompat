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

failed=0
check_guest() {
    expected=$1
    shift
    status=0
    LOGIC_COMPAT_LOG_LEVEL=error "$launcher" "$@" >"$scratch/output" || status=$?
    printf '%s' "$expected" >"$scratch/expected"
    if [ "$status" -ne 73 ] || ! cmp "$scratch/expected" "$scratch/output"; then
        echo "cxa atexit ($fixups, $*): status $status, expected '$expected', stdout bytes:" >&2
        od -An -tc "$scratch/output" >&2
        failed=1
    fi
}

for source in main library recursive; do
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror -c "$fixtures/$source.c" -o "$scratch/$source.o"
done
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-objc-arc -nostdlibinc \
    -I"$fixtures/../gnustep-calculator/include" -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/autorelease.m" -o "$scratch/autorelease.o"
for fixups in -no_fixup_chains -fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -dylib \
        -install_name @executable_path/libCallbacks.dylib -o "$dylib" "$scratch/library.o" "$system"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/ExitApp" "$scratch/main.o" "$dylib" "$system"
    for mode in R X; do
        check_guest "bi|ecda|${mode}hgf" "$scratch/ExitApp" "$mode"
    done
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/RecursiveApp" "$scratch/recursive.o" "$dylib" "$system"
    check_guest '<a>|/i' "$scratch/RecursiveApp"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/AutoreleaseApp" "$scratch/autorelease.o" "$dylib" "$system" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/Foundation.tbd"
    check_guest 'Rmidcef' "$scratch/AutoreleaseApp"
done
exit "$failed"
