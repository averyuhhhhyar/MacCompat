#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compares the decoded LC_DYLD_INFO fixups of freshly linked -no_fixup_chains
# images with LLVM's independent reading of the same tables: a three-dylib
# graph with data pointers across images, a C executable with lazy stubs, and
# the Objective-C and AppKit programs with their metadata.
set -eu
inspector=$1
stub_writer=$2
clang=$3
linker=$4
python=$5
objdump=$6
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
images=$scratch/images
stubs=$scratch/stubs
mkdir "$images" "$stubs"
"$stub_writer" --stubs "$stubs"

compile() {
    "$clang" -target x86_64-apple-macos13 -O1 -fno-stack-protector \
        -Wall -Wextra -Wpedantic -Werror "$@"
}
link() {
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -no_fixup_chains "$@"
}

for image in tail middle root; do
    compile -DMACCOMPAT_GRAPH_INITIALIZERS -c "$fixtures/macho_graph_$image.c" -o "$scratch/$image.o"
done
link -dylib -install_name @rpath/graph_tail.dylib -o "$images/graph_tail.dylib" "$scratch/tail.o"
link -dylib -install_name @rpath/graph_middle.dylib -o "$images/graph_middle.dylib" \
    "$scratch/middle.o" "$images/graph_tail.dylib"
link -dylib -install_name @rpath/graph_root.dylib -o "$images/graph_root.dylib" \
    "$scratch/root.o" "$images/graph_tail.dylib" "$images/graph_middle.dylib"

for source in dep app; do
    compile -c "$fixtures/macho_launch_$source.c" -o "$scratch/launch_$source.o"
done
link -dylib -install_name @executable_path/libdep.dylib -o "$images/libdep.dylib" \
    "$scratch/launch_dep.o"
link -e _main -o "$images/LaunchApp" "$scratch/launch_app.o" "$images/libdep.dylib" \
    "$stubs/libSystem.B.dylib.tbd"

compile -fobjc-arc -c "$fixtures/macho_objc_darwin_app.m" -o "$scratch/objc.o"
compile -fno-objc-arc -c "$fixtures/macho_objc_return_mrc.m" -o "$scratch/return.o"
link -e _main -no_objc_relative_method_lists -o "$images/ObjcApp" "$scratch/objc.o" \
    "$scratch/return.o" "$stubs/libobjc.A.dylib.tbd" "$stubs/libSystem.B.dylib.tbd" \
    "$stubs/Foundation.tbd" "$stubs/CoreFoundation.tbd"
# A build without AppKit has no stubs for it.
if [ -e "$stubs/AppKit.tbd" ]; then
    compile -fobjc-arc -c "$fixtures/macho_appkit_window_app.m" -o "$scratch/window.o"
    link -e _main -o "$images/WindowApp" "$scratch/window.o" "$stubs/libobjc.A.dylib.tbd" \
        "$stubs/libSystem.B.dylib.tbd" "$stubs/Foundation.tbd" "$stubs/AppKit.tbd" \
        "$stubs/CoreGraphics.tbd" "$stubs/QuartzCore.tbd"
fi

"$inspector" "$images/ObjcApp" | grep 'Dyld info: rebase'
for image in "$images"/*; do
    "$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" "$objdump" "$image"
done
