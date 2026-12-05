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

cp -R -- "$bundle" "$scratch/invalid"
"$python" - "$scratch/invalid/graph_root.dylib" <<'PY'
import pathlib
import struct
import sys

# Mutate only the freshly linked root's single initializer offset.
file = pathlib.Path(sys.argv[1])
image = bytearray(file.read_bytes())
magic, cpu, _, _, count = struct.unpack_from("<5I", image)
assert (magic, cpu) == (0xfeedfacf, 0x01000007)
command = 32
tables = []
for _ in range(count):
    kind, size = struct.unpack_from("<II", image, command)
    if kind == 0x19:
        sections, = struct.unpack_from("<I", image, command + 64)
        for index in range(sections):
            section = command + 72 + 80 * index
            if image[section:section + 16].rstrip(b"\0") == b"__init_offsets":
                table_size, offset = struct.unpack_from("<QI", image, section + 40)
                assert table_size == 4
                tables.append(offset)
    command += size
assert len(tables) == 1
struct.pack_into("<I", image, tables[0], 0xffffffff)
file.write_bytes(image)
PY

MACCOMPAT_TEST_FIXTURE_DIR=$scratch "$runner"
