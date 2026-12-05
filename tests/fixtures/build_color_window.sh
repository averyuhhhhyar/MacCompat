#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

if [ "$#" -lt 3 ] || [ "$#" -gt 4 ]; then
    echo "Usage: $0 NEW_DIRECTORY CLANG LD64 [initializers|invalid-plan|bundle|libsystem|legacy-fixups|pools]" >&2
    exit 1
fi
destination=$1
clang=$2
linker=$3
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
mkdir -- "$destination"
root=$destination/root
appkit=/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit
coregraphics=/System/Library/Frameworks/CoreGraphics.framework/Versions/A/CoreGraphics
objc=/usr/lib/libobjc.A.dylib
mkdir -p "$root$(dirname "$appkit")" "$root$(dirname "$coregraphics")" "$root/usr/lib"

compile() {
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        -I "$fixtures/../../include" -c "$@"
}
link_provider() {
    name=$1
    shift
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib "$fixups" \
        -install_name "$name" -o "$root$name" "$@"
}
executable=$destination/ColorWindow
libsystem=
fixups=-fixup_chains
# LC_DYLD_INFO opcodes and lazy stubs; the stubs import dyld_stub_binder from libSystem.
if [ "${4:-}" = legacy-fixups ]; then
    fixups=-no_fixup_chains
fi
case ${4:-} in
    '') set -- ;;
    initializers) set -- -DMACCOMPAT_COLOR_INITIALIZERS ;;
    pools) set -- -DMACCOMPAT_COLOR_POOLS ;;
    invalid-plan) set -- -DMACCOMPAT_COLOR_INITIALIZERS -DMACCOMPAT_COLOR_INVALID_PLAN ;;
    libsystem|legacy-fixups)
        libsystem=/usr/lib/libSystem.B.dylib
        compile "$fixtures/macho_darwin_getpid.c" -o "$scratch/getpid.o"
        link_provider "$libsystem" "$scratch/getpid.o"
        set -- -DMACCOMPAT_COLOR_LIBSYSTEM
        ;;
    bundle)
        contents=$destination/ColorWindow.app/Contents
        mkdir -p "$contents/MacOS"
        executable=$contents/MacOS/ColorWindow
        cat > "$contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>ColorWindow</string>
    <key>CFBundleSupportedPlatforms</key>
    <array>
        <string>MacOSX</string>
        <dict><key>Nested</key><array/><key>Count</key><integer>3</integer></dict>
    </array>
    <key>NSHumanReadableCopyright</key><string>&#169; café &amp; co</string>
    <key>LSBackgroundOnly</key><false/>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSPrincipalClass</key><string>ColorApplication</string>
</dict>
</plist>
PLIST
        set -- -DMACCOMPAT_COLOR_BUNDLE
        ;;
    *) echo "Unknown ColorWindow fixture variant: $4" >&2; exit 1 ;;
esac
compile "$@" "$fixtures/macho_appkit_provider.c" -o "$scratch/appkit.o"
compile "$fixtures/macho_coregraphics_bridge.c" -o "$scratch/coregraphics.o"
compile -DMACCOMPAT_FIXTURE_LOOKUP_MESSENGER "$fixtures/macho_objc_bridge.c" -o "$scratch/objc.o"
compile "$fixtures/macho_fixture_msgsend.S" -o "$scratch/msgsend.o"
link_provider "$appkit" "$scratch/appkit.o"
link_provider "$coregraphics" "$scratch/coregraphics.o"
link_provider "$objc" "$scratch/objc.o" "$scratch/msgsend.o"
# Inline nil-receiver CGRect zeroing so the SDK-free app needs no libc provider.
compile -O1 "$@" "$fixtures/macho_gui_app.m" -o "$scratch/gui.o"
set -- "$root$appkit" "$root$coregraphics" "$root$objc"
if [ -n "$libsystem" ]; then
    set -- "$@" "$root$libsystem"
fi
"$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" \
    -e _main -objc_relative_method_lists -o "$executable" "$scratch/gui.o" "$@"
