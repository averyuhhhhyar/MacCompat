#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

runner=$1
clang=$2
linker=$3
python=$4
build_window=${5:-OFF}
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
    lookup_messenger=
    if [ "$1" = super_objc ]; then
        lookup_messenger=-DMACCOMPAT_FIXTURE_LOOKUP_MESSENGER
    fi
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        ${lookup_messenger:+"$lookup_messenger"} -I "$fixtures/../../include" \
        -c "$fixtures/$2" -o "$scratch/$1-shim.o"
    extra_shim=
    messenger=
    if [ "$1" = super_objc ]; then
        messenger=$scratch/$1-msgsend.o
        "$clang" -target x86_64-apple-macos13 -c "$fixtures/macho_fixture_msgsend.S" -o "$messenger"
    fi
    graphics=
    if [ "$2" = macho_nswindow_bridge.c ]; then
        graphics=$scratch/coregraphics.o
    fi
    if [ "$1" = window ] || [ "$2" = macho_nswindow_bridge.c ]; then
        extra_shim=$scratch/$1-objc.o
        lookup_messenger=
        if [ "$1" != window ]; then
            messenger=$scratch/$1-msgsend.o
            lookup_messenger=-DMACCOMPAT_FIXTURE_LOOKUP_MESSENGER
            "$clang" -target x86_64-apple-macos13 \
                -c "$fixtures/macho_fixture_msgsend.S" -o "$messenger"
        fi
        "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
            ${lookup_messenger:+"$lookup_messenger"} -I "$fixtures/../../include" \
            -c "$fixtures/macho_objc_bridge.c" -o "$extra_shim"
    fi
    shim_name=libmaccompat_$1.dylib
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib -fixup_chains \
        -install_name "@rpath/$shim_name" -o "$bridge_bundle/lib/$shim_name" \
        "$scratch/$1-shim.o" ${extra_shim:+"$extra_shim"} ${messenger:+"$messenger"} \
        ${graphics:+"$graphics"}
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        -DMACCOMPAT_GRAPH_INITIALIZERS -DMACCOMPAT_GRAPH_EXECUTABLE "-D$3" \
        -c "$fixtures/macho_graph_root.c" -o "$scratch/$1-main.o"
    if [ "$#" -eq 4 ]; then
        strong_assignment=
        if [ "$1" = objc ]; then
            strong_assignment=$scratch/objc-assign-strong.o
            "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
                -O0 -fobjc-arc -c "$fixtures/macho_assign_strong.m" -o "$strong_assignment"
        fi
        guest_initializer=
        app_loop=
        optimization=
        case $1 in
            super_objc)
                guest_initializer=-DMACCOMPAT_FIXTURE_SUPER_SEND
                # Inline Clang's nil-receiver aggregate zeroing in this SDK-free image.
                optimization=-O1
                ;;
            guest_nswindow) guest_initializer=-DMACCOMPAT_FIXTURE_GUEST_NSWINDOW ;;
            app_loop)
                guest_initializer=-DMACCOMPAT_FIXTURE_GUEST_NSWINDOW
                app_loop=-DMACCOMPAT_FIXTURE_APP_LOOP
                ;;
        esac
        "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
            ${guest_initializer:+"$guest_initializer"} ${app_loop:+"$app_loop"} ${optimization:+"$optimization"} \
            -I "$fixtures/../../include" \
            -c "$fixtures/$4" -o "$scratch/$1-extra.o"
        case $1 in
            relative_objc|super_objc|window|nswindow|guest_nswindow|app_loop) method_format=-objc_relative_method_lists ;;
            *_objc|objc) method_format=-no_objc_relative_method_lists ;;
            *) method_format= ;;
        esac
        set -- ${method_format:+"$method_format"} "$scratch/$1-main.o" "$scratch/$1-extra.o" \
            ${strong_assignment:+"$strong_assignment"}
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
build_bridge_fixture super_objc macho_objc_bridge.c MACCOMPAT_GRAPH_OBJC macho_objc_static_fixture.m
build_bridge_fixture cfstring macho_cfstring_bridge.c MACCOMPAT_GRAPH_CFSTRING macho_cfstring_fixture.c
build_bridge_fixture runloop macho_run_loop_bridge.c MACCOMPAT_GRAPH_RUN_LOOP macho_run_loop_fixture.c
if [ "$build_window" = ON ]; then
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        -I "$fixtures/../../include" -c "$fixtures/macho_coregraphics_bridge.c" -o "$scratch/coregraphics.o"
    build_bridge_fixture window macho_window_bridge.c MACCOMPAT_GRAPH_WINDOW macho_window_fixture.m
    build_bridge_fixture nswindow macho_nswindow_bridge.c MACCOMPAT_GRAPH_WINDOW macho_nswindow_fixture.m
    build_bridge_fixture guest_nswindow macho_nswindow_bridge.c MACCOMPAT_GRAPH_WINDOW macho_nswindow_fixture.m
    build_bridge_fixture app_loop macho_nswindow_bridge.c MACCOMPAT_GRAPH_WINDOW macho_nswindow_fixture.m
    sh "$fixtures/build_color_window.sh" "$scratch/standalone_gui" "$clang" "$linker"
fi

cp -R -- "$bundle" "$scratch/invalid"
cp -R -- "$startup" "$scratch/invalid-entry"
cp -R -- "$scratch/static_objc" "$scratch/invalid-objc"
cp -R -- "$scratch/static_objc" "$scratch/invalid-metaclass"
cp -R -- "$scratch/static_objc" "$scratch/invalid-superclass"
cp -R -- "$scratch/super_objc" "$scratch/invalid-super-ref"
cp -R -- "$scratch/static_objc" "$scratch/invalid-meta-superclass"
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

gui = pathlib.Path(sys.argv[4]) / "standalone_gui"
if gui.exists():
    image = (gui / "ColorWindow").read_bytes()
    meta_symbol = b"_OBJC_METACLASS_$_NSView\0"
    class_symbol = b"_OBJC_CLASS_$_NSView\0"
    assert meta_symbol in image
    (gui / "wrong-kind").write_bytes(image.replace(meta_symbol, class_symbol.ljust(len(meta_symbol), b"\0")))

    mutated = bytearray(image)
    [(size, offset)] = sections_named(mutated, b"__objc_methlist")
    end = offset + size
    while offset < end:
        layout, count = struct.unpack_from("<II", mutated, offset)
        assert layout == 0x8000000c and count in (1, 3)
        if count == 3:
            # Give the second selector the first method's otherwise valid encoding.
            types = offset + 8 + 4
            displacement, = struct.unpack_from("<i", mutated, types)
            struct.pack_into("<i", mutated, types + 12, displacement - 12)
            break
        offset += 8 + count * 12
    assert offset < end
    (gui / "wrong-second-method").write_bytes(mutated)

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
assert len(method_lists) == 3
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

file = pathlib.Path(sys.argv[4]) / "invalid-superclass" / "graph_main"
image = bytearray(file.read_bytes())
[(size, class_list)] = sections_named(image, b"__objc_classlist")
assert size == 16
[(class_data_size, class_data_offset)] = sections_named(image, b"__objc_data")
[(class_data_address, class_data_file_offset)] = [
    (address, file_offset)
    for kind, command in commands(image) if kind == 0x19
    for address, file_offset in [(
        struct.unpack_from("<Q", image, command + 24)[0],
        struct.unpack_from("<Q", image, command + 40)[0],
    )]
    if file_offset <= class_data_offset <
       file_offset + struct.unpack_from("<Q", image, command + 48)[0]
]
# Keep the chained-pointer stride intact, but make the child's superclass point
# back to the child. Clang emits the root before the child in the class list.
target_mask = (1 << 36) - 1
child_target = struct.unpack_from("<Q", image, class_list + 8)[0] & target_mask
child_offset = class_data_file_offset + child_target - class_data_address
assert class_data_offset <= child_offset <= class_data_offset + class_data_size - 40
superclass = struct.unpack_from("<Q", image, child_offset + 8)[0]
assert superclass & target_mask and superclass >> 63 == 0
meta_image = bytearray(image)
child_meta = struct.unpack_from("<Q", meta_image, child_offset)[0] & target_mask
meta_offset = class_data_file_offset + child_meta - class_data_address
assert class_data_offset <= meta_offset <= class_data_offset + class_data_size - 40
meta_superclass = struct.unpack_from("<Q", meta_image, meta_offset + 8)[0]
assert meta_superclass & target_mask and meta_superclass >> 63 == 0
struct.pack_into("<Q", meta_image, meta_offset + 8,
                 (meta_superclass & ~target_mask) | child_meta)
(file.parent.parent / "invalid-meta-superclass" / "graph_main").write_bytes(meta_image)
struct.pack_into("<Q", image, child_offset + 8, (superclass & ~target_mask) | child_target)
file.write_bytes(image)

for field, displacement in (("selector", 1), ("type", -(1 << 31)), ("implementation", 0)):
    file = pathlib.Path(sys.argv[4]) / ("invalid-relative-" + field) / "graph_main"
    image = bytearray(file.read_bytes())
    [(size, offset)] = sections_named(image, b"__objc_methlist")
    assert size == 60
    for method_list in range(offset, offset + size, 20):
        assert struct.unpack_from("<II", image, method_list) == (0x8000000c, 1)
        field_offset = method_list + 8 + {"selector": 0, "type": 4, "implementation": 8}[field]
        struct.pack_into("<i", image, field_offset, displacement)
    file.write_bytes(image)

file = pathlib.Path(sys.argv[4]) / "invalid-super-ref" / "graph_main"
image = bytearray(file.read_bytes())
[(size, offset)] = sections_named(image, b"__objc_superrefs")
assert size == 16
raw, = struct.unpack_from("<Q", image, offset)
# Keep the rebase in mapped data, but point one byte inside the class record.
struct.pack_into("<Q", image, offset, (raw & ~target_mask) | ((raw & target_mask) + 1))
file.write_bytes(image)
PY

SDL_VIDEO_DRIVER=${SDL_VIDEO_DRIVER:-dummy} MACCOMPAT_TEST_FIXTURE_DIR=$scratch "$runner"
