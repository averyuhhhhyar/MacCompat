#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
src=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mode=${5-c}
case "$mode" in
    c) expected=73; label='construction, ownership and nil rejection' ;;
    m) expected=74; label='generated spatial model and frame changes' ;;
    *) exit 2 ;;
esac
mkdir "$scratch/stubs"
"$2" --stubs "$scratch/stubs"
for unit in main model; do
    "$3" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector -Wall -Wextra -Wpedantic \
        -Werror -c "$src/$unit.m" -o "$scratch/$unit.o"
done
for fixups in -fixup_chains -no_fixup_chains; do
    "$4" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" -o "$scratch/Client" \
        "$scratch/main.o" "$scratch/model.o" "$scratch/stubs/GameplayKit.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$1" "$scratch/Client" "$mode" || status=$?
    if [ "$status" != "$expected" ]; then
        echo "GKRTree $fixups $label: expected $expected, got $status" >&2
        exit 1
    fi
    echo "GKRTree $fixups: $label passed"
done
