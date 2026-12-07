#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1 writer=$2 clang=$3 linker=$4 driver=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
mkdir "$scratch/stubs"
export LOGIC_COMPAT_HOME=$scratch/home
MACCOMPAT_DEFAULT_ABBR=$(env -u TZ -u TZDIR date -d @1182478260 +%Z)
MACCOMPAT_DEFAULT_HMS=$(env -u TZ -u TZDIR date -d @1182478260 +%H%M%S)
export MACCOMPAT_DEFAULT_ABBR MACCOMPAT_DEFAULT_HMS
export TZ=Pacific/Honolulu TZDIR=/no/host/tzdir
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -nostdlibinc -fno-builtin \
    -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/guest.c" -o "$scratch/guest.o"
for encoding in no_fixup_chains fixup_chains; do
    guest=$scratch/timezone-$encoding
    "$linker" -arch x86_64 -platform_version macos 13 13 "-$encoding" -e _main \
        -o "$guest" "$scratch/guest.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$launcher" "$guest" "$MACCOMPAT_DEFAULT_ABBR" "$MACCOMPAT_DEFAULT_HMS" > "$scratch/out"
    grep -Fx 'timezone exit callback' "$scratch/out"
    MACCOMPAT_TIMEZONE_GUEST="$guest" "$driver" > "$scratch/repeated" || {
        cat "$scratch/repeated" >&2
        exit 1
    }
    test "$(grep -cxF 'timezone exit callback' "$scratch/repeated")" -eq 3
done
