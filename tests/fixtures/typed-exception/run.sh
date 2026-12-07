#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
ld=$4
inspector=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"

compile() {
    source=$1
    shift
    "$clang" -target x86_64-apple-macos13 -O1 -fno-omit-frame-pointer -fno-inline \
        -fexceptions -fobjc-exceptions -Wall -Wextra -Wpedantic -Werror \
        "$@" -c "$source" -o "$scratch/$(basename "$source").o"
}
for source in "$fixtures/main.m" "$fixtures/class.m"; do
    compile "$source"
done
# Older Intel LLVM used udata4 call-site offsets; exercise it beside modern ULEB128.
compile "$fixtures/catch.m" -mllvm -use-leb128-directives=false
compile "$fixtures/../macho_unwind_cleanup.m" -mllvm -use-leb128-directives=false
compile "$fixtures/foreign.m" -ffreestanding
for fixups in fixup_chains no_fixup_chains; do
    "$ld" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "-$fixups" \
        -o "$scratch/ExceptionApp" "$scratch/"*.m.o "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd" \
        "$scratch/stubs/CoreServices.tbd" "$scratch/stubs/CoreFoundation.tbd"
    "$inspector" --fixups "$scratch/ExceptionApp" > "$scratch/fixups"
    awk '$1 == "load:" { ++ordinal; if (ordinal == 5 &&
            $2 == "/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation") cf = 1 }
         $1 == "bind" && $4 == 5 && $5 == "_OBJC_EHTYPE_$_NSException" { bound = 1 }
         END { exit !(cf && bound) }' "$scratch/fixups"
    status=0
    "$launcher" "$scratch/ExceptionApp" || status=$?
    test "$status" -eq 73 || { echo "$fixups: expected 73, got $status" >&2; exit 1; }
    echo "$fixups: typed match, subclass, nonmatch, cleanup and rethrow passed"
done
