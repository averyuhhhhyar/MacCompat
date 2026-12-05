#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the SDK-free AppKit window program on the GNUstep-backed runtime and
# checks its window from a separate X11 client.
set -eu
launcher=$1
stub_writer=$2
observer=$3
clang=$4
linker=$5
if [ -z "${DISPLAY:-}" ]; then
    echo "The AppKit window fixture needs an X11 display"
    exit 77
fi
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
pid=
cleanup() {
    if [ -n "$pid" ]; then
        kill -9 "$pid" 2>/dev/null || :
        wait "$pid" 2>/dev/null || :
    fi
    rm -rf -- "$scratch"
}
trap cleanup EXIT
export LOGIC_COMPAT_HOME=$scratch/home
real_home=$(getent passwd "$(id -u)" | cut -d: -f6)
had_gnustep_directory=no
if [ -e "$real_home/GNUstep" ]; then
    had_gnustep_directory=yes
fi
mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_appkit_window_app.m" -o "$scratch/app.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        -o "$scratch/WindowApp" "$scratch/app.o" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/AppKit.tbd" "$scratch/stubs/CoreGraphics.tbd"
    "$launcher" "$scratch/WindowApp" > "$scratch/log" 2>&1 &
    pid=$!
    status=0
    # GNUstep publishes _NET_WM_PID only under an EWMH window manager, and the
    # test display has none, so the window is matched by its class.
    "$observer" "$pid" --window-class WindowApp || status=$?
    if [ "$status" -ne 0 ]; then
        kill -9 "$pid" 2>/dev/null || :
    fi
    guest=0
    wait "$pid" || guest=$?
    pid=
    if [ "$status" -ne 0 ] || [ "$guest" -ne 0 ]; then
        echo "observer status $status, guest status $guest ($fixups):" >&2
        cat "$scratch/log" >&2
        exit 1
    fi
    echo "AppKit window ($fixups): observer and guest both exited with status 0"
done
# GNUstep's per-user state must land in the guest home, never the real one.
if [ "$had_gnustep_directory" = no ] && [ -e "$real_home/GNUstep" ]; then
    echo "The test created $real_home/GNUstep" >&2
    exit 1
fi
test -d "$LOGIC_COMPAT_HOME/GNUstep"
