#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1 stub_writer=$2 clang=$3 linker=$4 inspector=$5 frontend=$6 stdlib=$7
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
work=
child=
starting=true
cancelled=
cleanup() {
    if [ -n "$child" ]; then
        kill -KILL "$child" 2>/dev/null || :
        wait "$child" 2>/dev/null || :
    fi
    if [ -n "$work" ]; then rm -rf -- "$work"; fi
}
cancel() {
    if [ "$starting" = true ]; then cancelled=$1; else exit "$1"; fi
}
trap cleanup EXIT
trap 'cancel 129' HUP
trap 'cancel 130' INT
trap 'cancel 131' QUIT
trap 'cancel 143' TERM
work=$(trap '' HUP INT QUIT TERM; exec mktemp -d)
starting=false
if [ -n "$cancelled" ]; then exit "$cancelled"; fi

run() {
    starting=true
    "$@" &
    child=$!
    starting=false
    if [ -n "$cancelled" ]; then exit "$cancelled"; fi
    child_status=0
    wait "$child" || child_status=$?
    child=
    return "$child_status"
}
export LOGIC_COMPAT_HOME="$work/home"

mkdir "$work/stubs"
run "$stub_writer" --stubs "$work/stubs"
run sh "$here/../swiftui_toolchain/compile-guest.sh" "$frontend" "$stdlib" "$work/guest.o" "$work/cache"

run_guest() {
    expected=$1
    status=0
    run env -u DISPLAY "$launcher" "$work/CenterGuest" >"$work/launch.log" 2>&1 || status=$?
    if [ "$status" -ne "$expected" ] || ! grep -Fq "guest main returned $expected" "$work/launch.log"; then
        cat "$work/launch.log" >&2
        echo "$fixups: expected guest result $expected, got exit $status" >&2
        exit 1
    fi
    echo "$fixups: guest main returned $status"
}

link_guest() {
    run "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _centerGuest \
        -o "$work/CenterGuest" "$work/guest.o" "$1" "$work/stubs/libSystem.B.dylib.tbd"
}

for fixups in -fixup_chains -no_fixup_chains; do
    link_guest "$work/stubs/SwiftUI.tbd"
    run "$inspector" --fixups "$work/CenterGuest" >"$work/fixups"
    case $fixups in
        -fixup_chains) format='Chained fixups:' ;;
        -no_fixup_chains) format='Dyld info:' ;;
    esac
    if ! awk -v format="$format" '
        index($0, format) == 1 { correct_format = 1 }
        $1 == "load:" {
            ++ordinal
            if ($2 == "/System/Library/Frameworks/SwiftUI.framework/Versions/A/SwiftUI")
                swiftui = ordinal
        }
        # macho-inspect inserts a "weak" field before the symbol for weak imports.
        $1 == "bind" && NF == 7 && swiftui && $4 == swiftui && $5 == "_$s7SwiftUI9UnitPointV6centerACvgZ" &&
            $6 == "addend" && $7 == 0 { bound = 1 }
        END { exit !(correct_format && bound) }
    ' "$work/fixups"; then
        cat "$work/fixups" >&2
        echo "$fixups: expected a strong SwiftUI.UnitPoint.center bind with zero addend" >&2
        exit 1
    fi
    run_guest 73

    # Relink the same consumer against a private dylib with one incorrect lane.
    for axis in FIRST SECOND; do
        run "$clang" -target x86_64-apple-macos13 -O2 -Wall -Wextra -Wpedantic -Werror \
            "-DWRONG_${axis}_COORDINATE" -c "$here/guest-center.c" -o "$work/getter.o"
        run "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -dylib \
            -install_name @loader_path/CenterProbe.dylib -o "$work/CenterProbe.dylib" "$work/getter.o"
        link_guest "$work/CenterProbe.dylib"
        case $axis in
            FIRST) run_guest 21 ;;
            SECOND) run_guest 22 ;;
        esac
    done
done
