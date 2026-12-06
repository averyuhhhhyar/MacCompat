#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Links a three-image graph (@rpath and @loader_path install names) as a
# dylib root and as an executable, plus one copy of each with a single
# corrupted field, and runs the loader checks on them.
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

cp -R -- "$bundle" "$scratch/invalid"
cp -R -- "$startup" "$scratch/invalid-entry"
"$python" - "$scratch/invalid/graph_root.dylib" "$scratch/invalid-entry/graph_main" <<'PY'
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
PY

# Link declarations only: the exception fixture is inspected, never executed.
for frame in cleanup catch; do
    "$clang" -target x86_64-apple-macos13 -O1 -fno-omit-frame-pointer -fexceptions \
        -fobjc-exceptions -Wall -Wextra -Wpedantic -Werror \
        -c "$fixtures/macho_unwind_$frame.m" -o "$scratch/$frame.o"
done
cat > "$scratch/objc.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libobjc.A.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ ___objc_personality_v0, _objc_begin_catch, _objc_end_catch,
               _objc_exception_rethrow, _objc_exception_throw, _objc_terminate ]
...
STUB
cat > "$scratch/system.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libSystem.B.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ dyld_stub_binder, __Unwind_Resume ]
...
STUB
for fixups in fixup_chains no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib "-$fixups" \
        -o "$scratch/$fixups.dylib" "$scratch/cleanup.o" "$scratch/catch.o" \
        "$scratch/objc.tbd" "$scratch/system.tbd"
done

MACCOMPAT_TEST_FIXTURE_DIR=$scratch "$runner"
