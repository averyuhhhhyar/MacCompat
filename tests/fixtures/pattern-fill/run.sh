#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
writer=$2
clang=$3
linker=$4
source=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
case $source in
    *.cpp) standard=c++23 ;;
    *) standard=c11 ;;
esac
"$clang" -target x86_64-apple-macos13 -std="$standard" -O1 -nostdlibinc -fno-builtin \
    -fno-stack-protector -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/$source" -o "$scratch/guest.o"
for fixups in fixup_chains no_fixup_chains; do
    guest=$scratch/${source%.*}-$fixups
    "$linker" -arch x86_64 -platform_version macos 13 13 "-$fixups" -e _main -export_dynamic \
        -o "$guest" "$scratch/guest.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    if [ "$#" -eq 6 ]; then
        MACCOMPAT_PATTERN_GUEST="$guest" "$6"
    else
        "$1" "$guest"
    fi
done
