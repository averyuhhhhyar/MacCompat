#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs an SDK-free C executable with one dylib dependency through the
# launcher, in both fixup encodings.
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

build() {
    directory=$scratch/$1
    fixups=$2
    shift 2
    mkdir "$directory"
    for source in dep app; do
        "$clang" -target x86_64-apple-macos13 -O1 -fno-stack-protector \
            -Wall -Wextra -Wpedantic -Werror "$@" \
            -c "$fixtures/macho_launch_$source.c" -o "$directory/$source.o"
    done
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib "$fixups" \
        -install_name @executable_path/libdep.dylib -o "$directory/libdep.dylib" "$directory/dep.o"
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        -o "$directory/LaunchApp" "$directory/app.o" "$directory/libdep.dylib" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    rm "$directory/dep.o" "$directory/app.o"
}

expect() {
    wanted=$1
    shift
    status=0
    "$@" > "$scratch/out" 2> "$scratch/log" || status=$?
    if [ "$status" -ne "$wanted" ]; then
        echo "Expected status $wanted from $*, got $status:" >&2
        cat "$scratch/out" "$scratch/log" >&2
        exit 1
    fi
}

for fixups in -fixup_chains -no_fixup_chains; do
    name=valid$fixups
    build "$name" "$fixups"
    app=$scratch/$name/LaunchApp
    expect 0 "$launcher" "$app"
    grep -F 'guest main returned 0' "$scratch/log"
    expect 41 "$launcher" "$app" status
    expect 16 "$launcher" "$app" unexpected arguments
    # The shell's PID becomes the launcher's, which the guest must report.
    expect 0 sh -c 'exec "$0" "$1" pid "$$"' "$launcher" "$app"
    expect 0 "$launcher" "$app" write
    test "$(cat "$scratch/out")" = 'guest wrote this line'
    expect 0 "$launcher" "$app" memory ab/defgh/i

    # An initializer pointer outside code is refused before any guest code
    # runs: the dependency's initializer would trap.
    build "invalid$fixups" "$fixups" -DLAUNCH_INVALID_PLAN
    expect 1 "$launcher" "$scratch/invalid$fixups/LaunchApp"
    grep -F 'initializer' "$scratch/log"

    rm "$scratch/$name/libdep.dylib"
    expect 1 "$launcher" "$app"
    grep -F 'missing dependency @executable_path/libdep.dylib' "$scratch/log"
    echo "launch fixture ($fixups): all cases behaved as expected"
done
expect 1 "$launcher" "$scratch/does-not-exist"
