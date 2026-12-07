#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
src=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
printf 'overlay\numbrella\nmain\n' > "$scratch/expected"
for fixups in -fixup_chains -no_fixup_chains; do
    dir=$scratch/$fixups
    sh "$src/build.sh" "$dir" "$3" "$4" "$fixups"
    status=0
    "$launcher" "$dir/Client" > "$scratch/output" 2> "$scratch/log" || status=$?
    cat "$scratch/log" "$scratch/output"
    test "$status" = 73
    cmp "$scratch/expected" "$scratch/output"

    # Leave the edge in place but remove the definition needed by the overlay's reverse bind.
    "$3" -target x86_64-apple-macos13 -O1 -Dumbrella_state=replaced_state \
        -c "$src/umbrella.c" -o "$dir/negative.o"
    "$4" -arch x86_64 -platform_version macos 13 13 "$fixups" -dylib \
        -install_name @loader_path/libUmbrella.dylib -o "$dir/libUmbrella.dylib" \
        "$dir/negative.o" -reexport_library "$dir/libOverlay.dylib" "$dir/system.tbd"
    status=0
    "$launcher" "$dir/Client" > "$scratch/output" 2> "$scratch/log" || status=$?
    cat "$scratch/log"
    test "$status" = 1
    grep -Fq 'libOverlay.dylib: missing strong import _umbrella_state' "$scratch/log"
    test ! -s "$scratch/output"
done
