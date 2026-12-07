#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
src=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
unset GNUSTEP_HOME
export LOGIC_COMPAT_HOME=$scratch/home
library="$LOGIC_COMPAT_HOME/Music/iTunes/iTunes Music Library.xml"
mkdir -p "$(dirname "$library")" "$scratch/stubs"
"$2" --stubs "$scratch/stubs"
"$3" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector -Wall -Wextra -Wpedantic \
    -Werror -c "$src/main.m" -o "$scratch/main.o"
check() {
    runner=$1
    shift
    status=0
    "$runner" "$scratch/Client" "$@" || status=$?
    if [ "$status" != 73 ]; then echo "iTunesLibrary ($fixups, $*): exit $status" >&2; exit 1; fi
}
plist() {
    printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
        '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
        '<plist version="1.0"><dict><key>Tracks</key><dict><key>42</key><dict><key>Music Folder</key><string>file:///wrong</string></dict></dict>' \
        "$1" '</dict></plist>' > "$library"
}
for fixups in -fixup_chains -no_fixup_chains; do
    "$4" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" -o "$scratch/Client" \
        "$scratch/main.o" "$scratch/stubs/iTunesLibrary.tbd" "$scratch/stubs/CoreFoundation.tbd" \
        "$scratch/stubs/Foundation.tbd" "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    rm -f -- "$library"
    check "$1" failure-missing
    plist '<key>Music Folder</key><string>file://localhost/Volumes/Guest%20Music/A&amp;B/</string>'
    check "$1" success '/Volumes/Guest Music/A&B/Import'
    check "$1" version-unsupported
    plist '<key>Music Folder</key><string>file:///Users/guest/Second%20Media/</string>'
    check "$1" success '/Users/guest/Second Media/Import'
    plist ''
    check "$1" no-folder
    plist '<key>Music Folder</key><string>https://example.invalid/music</string>'
    check "$1" failure-nonfile
    plist '<key>Music Folder</key><string>file://example.invalid/Volumes/Music</string>'
    check "$1" failure-remote
    plist '<key>Music Folder</key><integer>73</integer>'
    check "$1" failure-field-type
    plist '<key>Music Folder</key><string>file:///Volumes/invalid%00name</string>'
    check "$1" failure-nul
    printf '%s' '<?xml version="1.0"?><plist><dict>' > "$library"
    check "$1" failure-malformed
    truncate -s 33554433 "$library"
    check "$1" failure-oversized
    rm -- "$library"
    mkfifo "$library"
    check "$1" failure-nonregular
    echo "iTunesLibrary $fixups: configured folder + Import, nullable location and factory failures passed"
done
