#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
driver=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -nostdlibinc -fno-builtin \
    -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/guest.c" -o "$scratch/guest.o"
for fixups in fixup_chains no_fixup_chains; do
    guest=$scratch/StringOperations-$fixups
    "$linker" -arch x86_64 -platform_version macos 13 13 "-$fixups" -e _main -export_dynamic \
        -o "$guest" "$scratch/guest.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$launcher" "$guest"
    MACCOMPAT_STRING_GUEST="$guest" "$driver"
done
