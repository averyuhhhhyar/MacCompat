#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
runner=$1
writer=$2
clang=$3
linker=$4
test=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
compile() {
    "$clang" -target x86_64-apple-macos13 -O0 -fno-stack-protector \
        -Wall -Wextra -Wpedantic -Werror "$@"
}
compile -fno-objc-arc -c "$fixtures/main.m" -o "$scratch/main.o"
for kind in ORDINARY AGGREGATE_OUTLET WEAK_AGGREGATE; do
    compile -fobjc-arc "-D$kind" -c "$fixtures/owner.m" -o "$scratch/owner.o"
    for fixups in -fixup_chains -no_fixup_chains; do
        export MACCOMPAT_OUTLET_GUEST="$scratch/$kind$fixups"
        "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main -export_dynamic "$fixups" \
            -o "$MACCOMPAT_OUTLET_GUEST" "$scratch/main.o" "$scratch/owner.o" \
            "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/Foundation.tbd" \
            "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
        case "$kind" in
            ORDINARY)
                "$test"
                MACCOMPAT_OUTLET_INVALID_LAYOUT=unterminated "$test"
                MACCOMPAT_OUTLET_INVALID_LAYOUT=outside "$test"
                MACCOMPAT_OUTLET_INVALID_LAYOUT=shadow "$test"
                MACCOMPAT_OUTLET_INVALID_LAYOUT=overlap "$test"
                if [ "$6" = 1 ]; then
                    "$runner" "$MACCOMPAT_OUTLET_GUEST" --nib
                fi
                ;;
            AGGREGATE_OUTLET|WEAK_AGGREGATE) MACCOMPAT_OUTLET_REJECTION='whole object ivar' "$test" ;;
        esac
    done
done
