#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Links the SDK-free Objective-C program against text stubs generated from the
# launcher's own symbol tables, once per fixup and method-list encoding.
set -eu
test_binary=$1
clang=$2
linker=$3
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
mkdir "$scratch/stubs" "$scratch/chained" "$scratch/legacy"
"$test_binary" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_objc_darwin_app.m" -o "$scratch/app.o"
"$clang" -target x86_64-apple-macos13 -fno-objc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_objc_return_mrc.m" -o "$scratch/return.o"
link() {
    directory=$1
    shift
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$@" \
        -o "$scratch/$directory/app" "$scratch/app.o" "$scratch/return.o" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd" \
        "$scratch/stubs/Foundation.tbd" "$scratch/stubs/CoreFoundation.tbd"
}
link chained -fixup_chains -objc_relative_method_lists
link legacy -no_fixup_chains -no_objc_relative_method_lists
LOGIC_OBJC_DARWIN_FIXTURES=$scratch "$test_binary"
