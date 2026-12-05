#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
stub_writer=$2
clang=$3
linker=$4
has_xss=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
unset GNUSTEP_HOME
export LOGIC_COMPAT_HOME="$scratch/home"
mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_input_idle.m" -o "$scratch/idle.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" \
        -o "$scratch/Idle" "$scratch/idle.o" "$scratch/stubs/CoreGraphics.tbd" \
        "$scratch/stubs/Foundation.tbd" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    env -u DISPLAY "$launcher" "$scratch/Idle"
    echo "CoreGraphics ($fixups): unavailable and unsupported queries returned zero"
    if [ "$has_xss" = 1 ] && command -v xvfb-run >/dev/null && command -v Xvfb >/dev/null; then
        xvfb-run -a -s '-screen 0 800x600x24 -noreset' "$launcher" "$scratch/Idle" x11
        echo "CoreGraphics ($fixups): elapsed X11 input idle time increased in seconds"
        xvfb-run -a -s '-screen 0 800x600x24 -extension MIT-SCREEN-SAVER -noreset' \
            "$launcher" "$scratch/Idle"
        echo "CoreGraphics ($fixups): zero returned when the extension is disabled"
    else
        echo "CoreGraphics ($fixups): live query requires libXss and Xvfb"
    fi
done
