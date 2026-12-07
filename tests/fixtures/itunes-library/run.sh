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
utf8_declaration='<?xml version="1.0" encoding="UTF-8"?>'
plist() {
    printf '%s\n' "${2-}${3-$utf8_declaration}" \
        '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
        '<plist version="1.0"><dict><key>Tracks</key><dict><key>42</key><dict><key>Music Folder</key><string>file:///wrong</string></dict></dict>' \
        "$1" '</dict></plist>' > "$library"
}
bom=$(printf '\357\273\277')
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
    plist '<key>Music Folder</key><string>file:///Users/guest/Second%20Media/</string>' "$bom"
    check "$1" success-bom '/Users/guest/Second Media/Import'
    direct_plist='<plist><dict><key>Tracks</key><dict/></dict></plist>'
    printf '%s\n' "$direct_plist" > "$library"
    check "$1" failure-direct-plist
    printf '%s%s\n' "$bom" "$direct_plist" > "$library"
    check "$1" no-folder-bom-direct-plist
    printf '%s%s\n%s\n' "$bom" '<!DOCTYPE plist>' "$direct_plist" > "$library"
    check "$1" no-folder-bom-doctype
    cafe_folder='<key>Music Folder</key><string>file:///Volumes/Caf%C3%A9/</string>'
    cafe_export="<key>Library Name</key><string>Café</string>$cafe_folder"
    latin1_declaration="<?xml version='1.0' encoding = 'ISO-8859-1'?>"
    plist "$cafe_folder" '' "$latin1_declaration"
    check "$1" success-non-bom-latin1 '/Volumes/Café/Import'
    plist "$cafe_export" "$bom" "$latin1_declaration"
    check "$1" failure-bom-encoding-conflict
    plist "$cafe_export" "$bom" "<?xml version='1.0' encoding = 'uTf-8'?>"
    check "$1" success-bom-utf8 '/Volumes/Café/Import'
    plist "$cafe_export" "$bom" "<?xml version='1.0' standalone='yes'?>"
    check "$1" success-bom-default-encoding '/Volumes/Café/Import'
    plist "$cafe_export" "$bom" "<?xml-stylesheet type='text/xsl' encoding='UTF-16' href='style.xsl'?>"
    check "$1" success-bom-stylesheet '/Volumes/Café/Import'
    plist "<key>Library Name</key><string>$(printf 'Caf\351')</string>$cafe_folder" "$bom"
    check "$1" failure-bom-invalid-utf8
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
    printf '\357' > "$library"
    check "$1" failure-bom-one-byte
    printf '\357\273' > "$library"
    check "$1" failure-bom-two-bytes
    printf '%s' "$bom" > "$library"
    check "$1" failure-bom-only
    printf '%s' "$bom" '<?xm' > "$library"
    check "$1" failure-bom-truncated-declaration
    plist '' "$(printf '\357\273\276')"
    check "$1" failure-invalid-bom
    plist '' "$bom$bom"
    check "$1" failure-double-bom
    printf '%s' "$bom" '<?xml version="1.0"?><plist><dict>' > "$library"
    check "$1" failure-bom-malformed
    printf '%s' "$bom" '{ Tracks = {}; }' > "$library"
    check "$1" failure-bom-nonxml
    printf '%s' "$bom" '<?xml version="1.0"?><plist><dict><key>Tracks</key><array/></dict></plist>' > "$library"
    check "$1" failure-bom-tracks-type
    truncate -s 33554433 "$library"
    check "$1" failure-oversized
    rm -- "$library"
    mkfifo "$library"
    check "$1" failure-nonregular
    echo "iTunesLibrary $fixups: folder + Import with and without BOM, nullable location and factory failures passed"
done
