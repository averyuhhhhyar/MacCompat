#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
[ -n "${DISPLAY:-}" ] || exit 77
launcher=$1 writer=$2 clang=$3 ld64=$4 python=$5
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
contents=$scratch/Scene.app/Contents
board=$contents/Resources/Base.lproj/Main.storyboardc
app=$contents/MacOS/Scene
mkdir -p "$scratch/stubs" "$board" "$contents/MacOS"
cat > "$contents/Info.plist" <<'PLIST'
<plist version="1.0"><dict><key>CFBundleExecutable</key><string>Scene</string>
<key>NSMainStoryboardFile</key><string>Main</string></dict></plist>
PLIST
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$here/guest.m" -o "$scratch/app.o"
expect() {
    rc=0
    timeout -k 1 6 "$launcher" "$app" > "$scratch/log" 2>&1 || rc=$?
    if [ "$rc" != "$1" ] || ! grep -F "$2" "$scratch/log"; then
        cat "$scratch/log" >&2
        echo "expected status $1 and '$2', got $rc" >&2
        exit 1
    fi
}
for encoding in -fixup_chains -no_fixup_chains; do
    "$ld64" -arch x86_64 -platform_version macos 13.0 13.0 "$encoding" -e _main \
        -o "$app" "$scratch/app.o" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/AppKit.tbd"
    "$python" "$here/archive.py" "$board" complete
    expect 0 'storyboard Main: loaded'
    "$python" "$here/archive.py" "$board" tabs
    expect 0 'storyboard Main: loaded'
    "$python" "$here/archive.py" "$board" tabs-flipped
    expect 0 'storyboard Main: loaded'
done
for pair in 'duplicate|duplicate storyboard scene name' 'traversal|invalid or duplicate storyboard scene name' \
    'cycle|cyclic external view nib' 'unresolved|unresolved storyboard placeholder' \
    'outlet|unconnected storyboard outlet' 'view-cycle|invalid storyboard keyed archive' \
    'aliased-outlet|invalid storyboard keyed archive' \
    'custom-window|invalid storyboard keyed archive' \
    'double-outlet|invalid storyboard keyed archive' 'duplicate-key|invalid binary storyboard resource' \
    'binary-cycle|invalid binary storyboard resource'; do
    "$python" "$here/archive.py" "$board" "${pair%%|*}"
    expect 1 "${pair#*|}"
done
"$python" "$here/archive.py" "$board" complete
mv "$board/Content.nib" "$scratch/other.nib"
ln -s "$scratch/other.nib" "$board/Content.nib"
expect 1 'unsafe or oversized storyboard resource Content.nib'
rm "$board/Content.nib"
truncate -s 1048577 "$board/Content.nib"
expect 1 'oversized storyboard resource Content.nib'
truncate -s 20 "$board/Info.plist"
expect 1 'invalid binary storyboard resource Info.plist'
