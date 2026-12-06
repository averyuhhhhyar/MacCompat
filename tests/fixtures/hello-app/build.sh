#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
if [ "$#" -ne 5 ]; then
    echo "usage: sh $0 OUTPUT STUB_DIR CLANG LD64.LLD {-fixup_chains|-no_fixup_chains}" >&2
    exit 2
fi
output=$1 stubs=$2 clang=$3 linker=$4 fixups=$5
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
"$clang" -target x86_64-apple-macos13 -DMACCOMPAT_SDK_FREE -fobjc-arc -O1 \
    -Wall -Wextra -Wpedantic -Werror -c "$here/main.m" -o "$work/app.o"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 \
    -Wall -Wextra -Wpedantic -Werror -c "$here/text_network.m" -o "$work/text_network.o"
"$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
    -o "$output" "$work/app.o" "$work/text_network.o" "$stubs/AppKit.tbd" "$stubs/Foundation.tbd" \
    "$stubs/CoreFoundation.tbd" "$stubs/libobjc.A.dylib.tbd" "$stubs/libSystem.B.dylib.tbd"
