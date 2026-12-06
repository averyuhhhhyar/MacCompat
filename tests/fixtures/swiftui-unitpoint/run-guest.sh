#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
if [ "$#" -ne 4 ]; then
    echo "usage: sh $0 MACHO-RUN CLANG LD64.LLD LIBSYSTEM-TBD" >&2
    exit 2
fi
runner=$1 cc=$2 ld=$3 system=$4
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
library="$work/CenterProbe.dylib"
image="$work/CenterCaller"
"$cc" -target x86_64-apple-macos13 -c "$here/guest-caller.s" -o "$work/caller.o"
for fixups in -fixup_chains -no_fixup_chains; do
    for variant in correct wrong_y; do
        set --
        expected=0
        if [ "$variant" = wrong_y ]; then
            set -- -DWRONG_SECOND_COORDINATE
            expected=22
        fi
        "$cc" -target x86_64-apple-macos13 -O2 -Wall -Wextra -Wpedantic -Werror "$@" \
            -c "$here/guest-center.c" -o "$work/getter.o"
        "$ld" -arch x86_64 -platform_version macos 13 13 "$fixups" -dylib \
            -install_name @loader_path/CenterProbe.dylib -o "$library" "$work/getter.o"
        "$ld" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
            -o "$image" "$work/caller.o" "$library" "$system"
        status=0
        "$runner" "$image" >"$work/launch.log" 2>&1 || status=$?
        if [ "$status" -ne "$expected" ] || ! grep -q 'at LC_MAIN' "$work/launch.log"; then
            cat "$work/launch.log" >&2
            echo "$variant $fixups: expected $expected, got $status" >&2
            exit 1
        fi
        echo "$variant $fixups: guest returned $status"
    done
done
