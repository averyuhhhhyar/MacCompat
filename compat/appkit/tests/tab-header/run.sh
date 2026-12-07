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
mkdir -p "$board" "$contents/MacOS" "$scratch/stubs"
cat > "$contents/Info.plist" <<'PLIST'
<plist version="1.0"><dict><key>CFBundleExecutable</key><string>Scene</string>
<key>NSMainStoryboardFile</key><string>Main</string></dict></plist>
PLIST
"$writer" --stubs "$scratch/stubs"
"$python" "$here/../storyboard/archive.py" "$board" tabs
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$here/guest.m" -o "$scratch/app.o"
for encoding in -fixup_chains -no_fixup_chains; do
    "$ld64" -arch x86_64 -platform_version macos 13.0 13.0 "$encoding" -e _main \
        -o "$contents/MacOS/Scene" "$scratch/app.o" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/AppKit.tbd"
    timeout -k 1 7 "$launcher" "$contents/MacOS/Scene"
done
