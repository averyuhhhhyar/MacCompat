#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the SDK-free AppKit window program through the launcher and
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
compile() {
    "$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
        -Wall -Wextra -Wpedantic -Werror "$@" -c "$fixtures/macho_appkit_window_app.m"
}
link() {
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$@" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd" \
        "$scratch/stubs/CoreGraphics.tbd"
}
# Starts the program, lets the observer check and close its window, and
# expects both to exit 0.
observe() {
    label=$1
    program=$2
    shift 2
    "$launcher" "$program" > "$scratch/log" 2>&1 &
    pid=$!
    status=0
    # GNUstep publishes _NET_WM_PID only under an EWMH window manager, and the
    # test display has none, so the window is matched by its class.
    "$observer" "$pid" --window-class WindowApp "$@" || status=$?
    if [ "$status" -ne 0 ]; then
        kill -9 "$pid" 2>/dev/null || :
    fi
    guest=0
    wait "$pid" || guest=$?
    pid=
    if [ "$status" -ne 0 ] || [ "$guest" -ne 0 ]; then
        echo "observer status $status, guest status $guest ($label):" >&2
        cat "$scratch/log" >&2
        exit 1
    fi
    echo "AppKit window ($label): observer and guest both exited with status 0"
}

compile -o "$scratch/app.o"
compile -DMACCOMPAT_FROM_NIB -o "$scratch/nib-app.o"
contents=$scratch/WindowApp.app/Contents
mkdir -p "$contents/MacOS" "$contents/Resources/Base.lproj"
cat > "$contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>WindowApp</string>
    <key>NSMainNibFile</key><string>MainMenu</string>
    <key>NSPrincipalClass</key><string>NSApplication</string>
</dict>
</plist>
PLIST
nib=$contents/Resources/Base.lproj/MainMenu.nib
"$stub_writer" --write-nib "$nib" window
for fixups in -fixup_chains -no_fixup_chains; do
    link "$fixups" -o "$scratch/WindowApp" "$scratch/app.o" \
        "$scratch/stubs/Foundation.tbd" "$scratch/stubs/AppKit.tbd" "$scratch/stubs/QuartzCore.tbd"
    observe "QuartzCore opacity fade, $fixups" "$scratch/WindowApp" --opacity-overlay
    link "$fixups" -o "$contents/MacOS/WindowApp" "$scratch/nib-app.o" \
        "$scratch/stubs/Cocoa.tbd" "$scratch/stubs/Quartz.tbd"
    observe "from a nib via Cocoa and Quartz, $fixups" "$contents/MacOS/WindowApp"
    grep -F 'nib MainMenu: loaded' "$scratch/log"
    grep -F 'QCView: Quartz Composer composition loading is unavailable' "$scratch/log"
    grep -F 'QCView: Quartz Composer rendering is unavailable' "$scratch/log"
    if [ "$fixups" = -fixup_chains ]; then
        mv "$nib" "$scratch/archive"
        mkdir "$nib"
        mv "$scratch/archive" "$nib/keyedobjects-110000.nib"
        # A versioned .nib directory picks the highest numbered archive.
        head -c 10 "$nib/keyedobjects-110000.nib" > "$nib/keyedobjects-101300.nib"
    fi
done

# Link deliberately unsupported strong imports to the framework's ordinal.
cat > "$scratch/missing-import.c" <<'SOURCE'
extern const void* const imported __asm__(FRAMEWORK_IMPORT);

int main(void)
{
    return imported ? 2 : 3;
}
SOURCE
expect_missing_import() {
    framework=$1
    symbol=$2
    install_name=/System/Library/Frameworks/$framework.framework/Versions/${3:-A}/$framework
    cat > "$scratch/missing-import.tbd" <<STUB
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '$install_name'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ '$symbol' ]
...
STUB
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        "-DFRAMEWORK_IMPORT=\"$symbol\"" -c "$scratch/missing-import.c" -o "$scratch/missing-import.o"
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main -fixup_chains \
        -o "$scratch/MissingImport" "$scratch/missing-import.o" "$scratch/missing-import.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$launcher" "$scratch/MissingImport" > "$scratch/log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] ||
        ! grep -F "missing strong import $symbol from host image $install_name" "$scratch/log"; then
        echo "Expected $framework to reject $symbol during binding, launcher status $status:" >&2
        cat "$scratch/log" >&2
        exit 1
    fi
}
for framework in Foundation AppKit Cocoa; do
    if grep -Fq "'_GSPrintf'" "$scratch/stubs/$framework.tbd"; then
        echo "$framework stub advertises GNUstep's GSPrintf" >&2
        exit 1
    fi
done
expect_missing_import Foundation '_GSPrintf' C
expect_missing_import AppKit '_GSPrintf' C
expect_missing_import Cocoa '_GSPrintf'
expect_missing_import Cocoa '_getpid'
expect_missing_import Cocoa '_OBJC_CLASS_$_Protocol'
expect_missing_import Cocoa '_OBJC_CLASS_$_NSPersistentContainer'
expect_missing_import Quartz '_OBJC_CLASS_$_NSView'
expect_missing_import Quartz '_OBJC_CLASS_$_PDFView'
expect_missing_import QuartzCore '_OBJC_CLASS_$_CATextLayer'

# GNUstep's per-user state must land in the guest home, never the real one.
if [ "$had_gnustep_directory" = no ] && [ -e "$real_home/GNUstep" ]; then
    echo "The test created $real_home/GNUstep" >&2
    exit 1
fi
test -d "$LOGIC_COMPAT_HOME/GNUstep"
