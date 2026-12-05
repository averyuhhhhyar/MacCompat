#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
if [ -z "${DISPLAY:-}" ]; then
    echo "The WebKit release-notes fixture needs an X11 display"
    exit 77
fi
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
"$clang" -target x86_64-apple-macos13 -fobjc-arc -fblocks -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_webkit_app.m" -o "$scratch/webkit.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/ReleaseNotes" "$scratch/webkit.o" "$scratch/stubs/WebKit.tbd" \
        "$scratch/stubs/AppKit.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    "$launcher" "$scratch/ReleaseNotes"
    echo "WebKit ($fixups): modern and legacy release notes displayed; callbacks, cancellation and close verified"
done
