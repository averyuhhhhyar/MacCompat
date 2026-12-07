#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
driver=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
physical_scratch=$(CDPATH='' cd -P -- "$scratch" && pwd -P)
scratch=$physical_scratch
export LOGIC_COMPAT_HOME=$scratch/home MACCOMPAT_HOST_ONLY=hidden
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -nostdlibinc -fno-builtin \
    -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/guest.c" -o "$scratch/guest.o"
echo 'int main(void) { return 73; }' | "$clang" -target x86_64-apple-macos13 -std=c11 \
    -Wall -Wextra -Wpedantic -Werror -x c -c -o "$scratch/negative.o" -
for fixups in no_fixup_chains fixup_chains; do
    mkdir "$scratch/$fixups"
    guest=$scratch/$fixups/ProcessVars
    "$linker" -arch x86_64 -platform_version macos 13 13 "-$fixups" -e _main \
        -o "$guest" "$scratch/guest.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$launcher" "$guest" payload "$guest" > "$scratch/main.out"
    grep -Fx 'CRT exit callback' "$scratch/main.out"
    MACCOMPAT_PROCESS_VARS_GUEST="$guest" "$driver" > "$scratch/repeated.out" || {
        cat "$scratch/repeated.out" >&2
        exit 1
    }
    test "$(grep -cFx 'CRT exit callback' "$scratch/repeated.out")" -eq 3

    "$linker" -arch x86_64 -platform_version macos 13 13 "-$fixups" -e _main \
        -segprot __TEXT x x -o "$scratch/unreadable-header" "$scratch/negative.o" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$launcher" "$scratch/unreadable-header" payload "$guest" > "$scratch/negative.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -F 'missing mapped executable header or load commands' "$scratch/negative.log"; then
        cat "$scratch/negative.log" >&2
        exit 1
    fi
done
