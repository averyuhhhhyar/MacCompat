#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1 writer=$2 clang=$3 linker=$4 include=$5
fixtures=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$scratch"
export LOGIC_COMPAT_HOME=$scratch/home
mkdir stubs
"$writer" --stubs stubs
system=stubs/libSystem.B.dylib.tbd
path=/usr/lib/libsqlite3.dylib

compile() {
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -fno-stack-protector \
        -Wall -Wextra -Wpedantic -Werror -nostdlibinc -idirafter "$include" -c "$@"
}
compile "$fixtures/main.c" -o main.o
compile "$fixtures/threadsafe.c" -o threadsafe.o
compile -DFILE_PROVIDER "$fixtures/threadsafe.c" -o provider.o
link() {
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" "$@"
}
run() {
    expected=$1 executable=$2
    shift 2
    status=0
    "$launcher" "$scratch/$executable" "$@" >result 2>&1 || status=$?
    cat result
    test "$status" = "$expected"
}
for fixups in -no_fixup_chains -fixup_chains; do
    root=$scratch/$fixups
    mkdir -p "$root/usr/lib"
    link -e _main -o "$root/statements" main.o stubs/libsqlite3.dylib.tbd "$system"
    run 73 "$fixups/statements" "$root/tags.db"
    link -dylib -install_name "$path" -o provider provider.o
    link -e _main -o "$root/threadsafe" threadsafe.o provider "$system"
    run 1 "$fixups/threadsafe"
    grep -F "missing strong import _sqlite3_threadsafe from host image $path" result
    mv provider "$root$path"
    run 47 "$fixups/threadsafe"
    run 1 "$fixups/statements" "$root/tags.db"
    grep -E 'missing strong import _sqlite3_[a-z0-9_]+$' result
done
