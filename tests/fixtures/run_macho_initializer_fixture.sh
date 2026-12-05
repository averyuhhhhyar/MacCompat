#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

runner=$1
clang=$2
linker=$3
python=$4
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT

bundle=$scratch/valid
mkdir -p "$bundle/lib" "$bundle/sub"
for image in tail middle root; do
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        -DMACCOMPAT_GRAPH_INITIALIZERS -c "$fixtures/macho_graph_$image.c" -o "$scratch/$image.o"
done
tail=$bundle/lib/graph_tail.dylib
middle=$bundle/sub/graph_middle.dylib
"$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib -fixup_chains \
    -install_name @rpath/graph_tail.dylib -o "$tail" "$scratch/tail.o"
"$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib -fixup_chains \
    -install_name @loader_path/sub/graph_middle.dylib -o "$middle" "$scratch/middle.o" "$tail"
"$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib -fixup_chains \
    -install_name @rpath/graph_root.dylib -rpath @loader_path/lib \
    -o "$bundle/graph_root.dylib" "$scratch/root.o" "$tail" "$middle"

startup=$scratch/startup
mkdir "$startup"
cp -R -- "$bundle/lib" "$bundle/sub" "$startup/"
"$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
    -DMACCOMPAT_GRAPH_INITIALIZERS -DMACCOMPAT_GRAPH_EXECUTABLE \
    -c "$fixtures/macho_graph_root.c" -o "$scratch/main.o"
"$linker" -arch x86_64 -platform_version macos 13.0 13.0 -fixup_chains \
    -e _maccompat_fixture_main -rpath @loader_path/lib -o "$startup/graph_main" \
    "$scratch/main.o" "$tail" "$middle"

build_bridge_fixture() {
    bridge_bundle=$scratch/$1
    mkdir "$bridge_bundle"
    cp -R -- "$bundle/lib" "$bundle/sub" "$bridge_bundle/"
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        -I "$fixtures/../../include" -c "$fixtures/$2" -o "$scratch/$1-shim.o"
    shim_name=libmaccompat_$1.dylib
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib -fixup_chains \
        -install_name "@rpath/$shim_name" -o "$bridge_bundle/lib/$shim_name" "$scratch/$1-shim.o"
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        -DMACCOMPAT_GRAPH_INITIALIZERS -DMACCOMPAT_GRAPH_EXECUTABLE "-D$3" \
        -c "$fixtures/macho_graph_root.c" -o "$scratch/$1-main.o"
    if [ "$#" -eq 4 ]; then
        "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
            -I "$fixtures/../../include" -c "$fixtures/$4" -o "$scratch/$1-extra.o"
        method_format=-no_objc_relative_method_lists
        if [ "$1" = relative_objc ]; then
            method_format=-objc_relative_method_lists
        fi
        set -- "$method_format" "$scratch/$1-main.o" "$scratch/$1-extra.o"
    else
        set -- "$scratch/$1-main.o"
    fi
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -fixup_chains \
        -e _maccompat_fixture_main -rpath @loader_path/lib -o "$bridge_bundle/graph_main" \
        "$@" "$tail" "$middle" "$bridge_bundle/lib/$shim_name"
}

build_bridge_fixture pid macho_darwin_getpid.c MACCOMPAT_GRAPH_GETPID
build_bridge_fixture write macho_darwin_write.c MACCOMPAT_GRAPH_WRITE
build_bridge_fixture objc macho_objc_bridge.c MACCOMPAT_GRAPH_OBJC macho_objc_fixture.m
build_bridge_fixture static_objc macho_objc_bridge.c MACCOMPAT_GRAPH_OBJC macho_objc_static_fixture.m
build_bridge_fixture relative_objc macho_objc_bridge.c MACCOMPAT_GRAPH_OBJC macho_objc_static_fixture.m

cp -R -- "$bundle" "$scratch/invalid"
cp -R -- "$startup" "$scratch/invalid-entry"
cp -R -- "$scratch/static_objc" "$scratch/invalid-objc"
cp -R -- "$scratch/static_objc" "$scratch/invalid-metaclass"
for field in selector type implementation; do
    cp -R -- "$scratch/relative_objc" "$scratch/invalid-relative-$field"
done
"$python" - "$scratch/invalid/graph_root.dylib" "$scratch/invalid-entry/graph_main" \
    "$scratch/invalid-objc/graph_main" "$scratch" <<'PY'
import pathlib
import struct
import sys

def commands(image):
    magic, cpu, _, _, count = struct.unpack_from("<5I", image)
    assert (magic, cpu) == (0xfeedfacf, 0x01000007)
    command = 32
    for _ in range(count):
        kind, size = struct.unpack_from("<II", image, command)
        yield kind, command
        command += size

def sections_named(image, name):
    for kind, command in commands(image):
        if kind == 0x19:
            sections, = struct.unpack_from("<I", image, command + 64)
            for index in range(sections):
                section = command + 72 + 80 * index
                if image[section:section + 16].rstrip(b"\0") == name:
                    yield struct.unpack_from("<QI", image, section + 40)

# Mutate only the freshly linked images, one field in each.
file = pathlib.Path(sys.argv[1])
image = bytearray(file.read_bytes())
[(table_size, offset)] = sections_named(image, b"__init_offsets")
assert table_size == 4
struct.pack_into("<I", image, offset, 0xffffffff)
file.write_bytes(image)

file = pathlib.Path(sys.argv[2])
image = bytearray(file.read_bytes())
entries = [offset for kind, offset in commands(image) if kind == 0x80000028]
assert len(entries) == 1
# Offset 1 is mapped by __TEXT, but lies in the Mach-O header, not in code.
struct.pack_into("<Q", image, entries[0] + 8, 1)
file.write_bytes(image)

file = pathlib.Path(sys.argv[3])
image = bytearray(file.read_bytes())
[(size, offset)] = sections_named(image, b"__objc_const")
method_lists = [
    candidate for candidate in range(offset, offset + size - 7, 8)
    if struct.unpack_from("<II", image, candidate) == (24, 1)
]
assert len(method_lists) == 2
for method_list in method_lists:
    struct.pack_into("<I", image, method_list + 4, 0xffffffff)
file.write_bytes(image)

file = pathlib.Path(sys.argv[4]) / "invalid-metaclass" / "graph_main"
image = bytearray(file.read_bytes())
[(size, offset)] = sections_named(image, b"__objc_const")
[meta_ro] = [
    candidate for candidate in range(offset, offset + size - 15, 8)
    if struct.unpack_from("<IIII", image, candidate) == (3, 40, 40, 0)
]
# Clear RO_META while retaining the root flag.
struct.pack_into("<I", image, meta_ro, 2)
file.write_bytes(image)

for field, displacement in (("selector", 1), ("type", -(1 << 31)), ("implementation", 0)):
    file = pathlib.Path(sys.argv[4]) / ("invalid-relative-" + field) / "graph_main"
    image = bytearray(file.read_bytes())
    [(size, offset)] = sections_named(image, b"__objc_methlist")
    assert size == 40
    for method_list in (offset, offset + 20):
        assert struct.unpack_from("<II", image, method_list) == (0x8000000c, 1)
        field_offset = method_list + 8 + {"selector": 0, "type": 4, "implementation": 8}[field]
        struct.pack_into("<i", image, field_offset, displacement)
    file.write_bytes(image)
PY

MACCOMPAT_TEST_FIXTURE_DIR=$scratch "$runner"
