#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds an SDK-free application bundle with a generated NIBArchive main nib
# and runs it through the launcher. AppKit needs an X11 display
# even for an application without windows.
set -eu
if [ -z "${DISPLAY:-}" ]; then
    echo "The nib application fixture needs an X11 display"
    exit 77
fi
launcher=$1
test_binary=$2
clang=$3
linker=$4
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
contents=$scratch/Fixture.app/Contents
mkdir -p "$scratch/stubs" "$contents/MacOS" "$contents/Resources"
"$test_binary" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_nib_app.m" -o "$scratch/app.o"
"$linker" -arch x86_64 -platform_version macos 13.0 13.0 -no_fixup_chains -e _main \
    -o "$contents/MacOS/Fixture" "$scratch/app.o" "$scratch/stubs/libobjc.A.dylib.tbd" \
    "$scratch/stubs/libSystem.B.dylib.tbd" "$scratch/stubs/Foundation.tbd" \
    "$scratch/stubs/AppKit.tbd"
cat > "$contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>Fixture</string>
    <key>CFBundleSupportedPlatforms</key><array/>
    <key>NSMainNibFile</key><string>MainMenu</string>
    <key>NSPrincipalClass</key><string>NSApplication</string>
</dict>
</plist>
PLIST
nib=$contents/Resources/MainMenu.nib

run() {
    status=0
    timeout -s KILL 5 "$launcher" "$contents/MacOS/Fixture" > "$scratch/log" 2>&1 || status=$?
    if [ "$status" -ne "$1" ] || ! grep -F -- "$2" "$scratch/log"; then
        echo "Expected status $1 and '$2', got status $status:" >&2
        cat "$scratch/log" >&2
        exit 1
    fi
}

"$test_binary" --write-nib "$nib" complete
run 0 'nib MainMenu: instantiated 3 objects, connected 2 outlets'
grep -F 'skipped 1 connections; not created: 1 NSMenuItem' "$scratch/log"
grep -F 'launchApplication:]: starting' "$scratch/log"
grep -F 'class MCMissingProxy is not available' "$scratch/log"

# Without the delegate outlet nothing terminates the application: it keeps
# running its event loop until the time limit kills it.
"$test_binary" --write-nib "$nib" unconnected
run 124 'nib MainMenu: instantiated 3 objects, connected 1 outlets'

"$test_binary" --write-nib "$nib" unknown-outlet
run 1 'FixtureDelegate has no setMissing: for outlet missing'

"$test_binary" --write-nib "$nib" wrong-substitution
run 1 'cannot substitute FixtureHelper for NSString'

"$test_binary" --write-nib "$scratch/complete.nib" complete
head -c 70 "$scratch/complete.nib" > "$nib"
run 1 'MainMenu.nib: '

# NSPrincipalClass selects the application class, which must be an
# NSApplication class that exists.
"$test_binary" --write-nib "$nib" complete
plist=$contents/Info.plist
cp "$plist" "$scratch/original.plist"
principal() {
    sed "s/<string>NSApplication</<string>$1</" "$scratch/original.plist" > "$plist"
}
principal FixtureApplication
run 7 'nib MainMenu: instantiated 3 objects, connected 2 outlets'
principal MissingApplication
run 1 'MissingApplication is not an NSApplication class'
principal FixtureHelper
run 1 'FixtureHelper is not an NSApplication class'
edit_plist() {
    sed "$1" "$scratch/original.plist" > "$plist"
}
edit_plist 's/>Fixture</>OtherExecutable</'
run 1 'CFBundleExecutable does not match'
edit_plist 's@</dict>@<key>NSPrincipalClass</key><string>NSApplication</string></dict>@'
run 1 'duplicate Info.plist key'
edit_plist 's@<array/>@<array><unknown/></array>@'
run 1 'malformed or unsupported Info.plist value for CFBundleSupportedPlatforms'
# Without the key the application class is NSApplication.
edit_plist '/<key>NSPrincipalClass<\/key>/d'
run 0 'nib MainMenu: instantiated 3 objects, connected 2 outlets'
cp "$scratch/original.plist" "$plist"

rm "$nib"
run 1 'nib MainMenu.nib: not found'
test -d "$LOGIC_COMPAT_HOME/GNUstep"
