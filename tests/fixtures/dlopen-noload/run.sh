#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
fixtures=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home

mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
system=$scratch/stubs/libSystem.B.dylib.tbd
# Record both guest spellings as load commands; at runtime they resolve to the same file.
cat > "$scratch/alias.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libstdc++.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _legacy_empty_text ]
...
STUB

for source in main legacy leaf; do
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror -c "$fixtures/$source.c" -o "$scratch/$source.o"
done

link() {
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" "$@"
}
for fixups in -no_fixup_chains -fixup_chains; do
    root=$scratch/$fixups
    lib=$root/usr/lib
    mkdir -p "$lib"
    link -dylib -install_name /usr/lib/libLeaf.dylib -o "$lib/libLeaf.dylib" "$scratch/leaf.o"
    # Two ordinary dependency edges, without any re-export of the leaf's code or data.
    link -dylib -install_name /usr/lib/libMiddle.dylib -o "$lib/libMiddle.dylib" \
        -needed_library "$lib/libLeaf.dylib"
    link -dylib -install_name /usr/lib/libstdc++.6.dylib -o "$lib/libstdc++.6.dylib" \
        "$scratch/legacy.o" -needed_library "$lib/libMiddle.dylib"
    ln -s libstdc++.6.dylib "$lib/libstdc++.dylib"
    link -e _main -export_dynamic -o "$root/Present" "$scratch/main.o" \
        -needed_library "$lib/libstdc++.6.dylib" -needed_library "$scratch/alias.tbd" "$system"
    link -e _main -export_dynamic -o "$root/Absent" "$scratch/main.o" "$system"
done

for fixups in -no_fixup_chains -fixup_chains; do
    for graph in Present Absent; do
        "$launcher" "$scratch/$fixups/$graph" "$graph" || {
            status=$?
            echo "dlopen NOLOAD ($fixups, $graph): status $status" >&2
            exit 1
        }
    done
done
