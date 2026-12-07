#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
runner=$1 writer=$2 clang=$3 linker=$4 driver=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
swift=$fixtures/../../../third_party/swift-image-inspection
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
cd "$scratch"
mkdir -p stubs include/swift/Runtime include/mach-o include/objc
"$writer" --stubs "$scratch/stubs"
# Supply only the SDK/stdlib declarations used by the unmodified Swift source.
for h in ImageInspection.h swift/Runtime/Config.h mach-o/dyld.h mach-o/getsect.h \
         objc/runtime.h assert.h dlfcn.h; do
    ln -s "$fixtures/guest_abi.hpp" "include/$h"
done
compile() {
    "$clang" -target x86_64-apple-macos13 -O1 -fno-stack-protector -nostdinc \
        -Wall -Wextra -Wpedantic -Werror "$@"
}
# Upstream's dyld fallback overloads intentionally ignore the slide argument.
compile -std=c++17 -fno-rtti -fno-exceptions -Wno-unused-parameter -Iinclude \
    -c "$swift/ImageInspectionMachO.cpp" -o swift.o
compile -std=c++17 -fno-rtti -fno-exceptions -c "$fixtures/observer.cpp" -o observer.o
compile -c "$fixtures/main.m" -o main.o
compile -c "$fixtures/relaunch.c" -o relaunch.o
"$clang" -target x86_64-apple-macos13 -c "$fixtures/Pure.s" -o pure.o
printf '.section __DATA,__objc_classlist\n.quad 0\n' |
    "$clang" -target x86_64-apple-macos13 -x assembler -c - -o invalid.o
for n in 100 200 300; do
    compile -DMARKER=$n -c "$fixtures/markers.S" -o "$n.o"
done
compile -DSEGMENT=__DATA -c "$fixtures/image_info.S" -o blank.o
compile -DSEGMENT=__DATA_OTHER -c "$fixtures/image_info.S" -o custom.o
for mode in fixup_chains no_fixup_chains; do
    link() { "$linker" -arch x86_64 -platform_version macos 13 13 "-$mode" "$@"; }
    mkdir "$mode"
    link -dylib -install_name @loader_path/early.dylib -o "$mode/early.dylib" 100.o pure.o
    for pair in 'unmarked 300' 'blank blank' 'custom custom'; do
        set -- $pair
        link -dylib -install_name "@loader_path/$1.dylib" -o "$mode/$1.dylib" "$2.o"
    done
    link -dylib -install_name @loader_path/observer.dylib -o "$mode/observer.dylib" \
        swift.o observer.o "$mode/early.dylib" "$mode/unmarked.dylib" "$mode/blank.dylib" "$mode/custom.dylib" \
        stubs/libSystem.B.dylib.tbd stubs/libobjc.A.dylib.tbd
    link -e _main -o "$mode/Notify" main.o 200.o "$mode/observer.dylib" \
        stubs/libobjc.A.dylib.tbd stubs/libSystem.B.dylib.tbd
    link -e _main -export_dynamic -o "$mode/Repeat" relaunch.o "$mode/early.dylib" \
        stubs/libobjc.A.dylib.tbd stubs/libSystem.B.dylib.tbd
    link -e _main -o "$mode/Invalid" relaunch.o invalid.o "$mode/observer.dylib" "$mode/early.dylib" \
        stubs/libobjc.A.dylib.tbd stubs/libSystem.B.dylib.tbd
    status=0
    "$runner" "$scratch/$mode/Notify" || status=$?
    test "$status" -eq 73 || { echo "$mode: expected 73, got $status" >&2; exit 1; }
    MACCOMPAT_NOTIFICATION_GUEST="$scratch/$mode/Notify" "$driver"
done
