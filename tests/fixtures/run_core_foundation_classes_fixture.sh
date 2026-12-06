#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
stub_writer=$2
clang=$3
linker=$4
inspector=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home

mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
printf 'a\000b' >"$scratch/input"
"$clang" -target x86_64-apple-macos13 -O1 -fobjc-arc -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_core_foundation_classes.m" \
    -o "$scratch/collections.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/Collections" "$scratch/collections.o" "$scratch/stubs/CoreFoundation.tbd" \
        "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$inspector" --fixups "$scratch/Collections" >"$scratch/fixups"
    if ! awk '
        $1 == "load:" {
            ++ordinal
            if ($2 == "/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation")
                core_foundation = ordinal
        }
        $1 == "bind" && $4 == core_foundation && $5 == "_OBJC_CLASS_$_NSInputStream" { found = 1 }
        END { exit !found }
    ' "$scratch/fixups"; then
        echo "Expected NSInputStream to bind through CoreFoundation ($fixups)" >&2
        exit 1
    fi
    env -u DISPLAY "$launcher" "$scratch/Collections" "$scratch/input" "$scratch/missing-input"
    echo "CoreFoundation ($fixups): class identity, file stream, collection slots, bundle keys and booleans verified"
done
