#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1 writer=$2 clang=$3 linker=$4 enabled=$5
fixtures=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
system=$scratch/stubs/libSystem.B.dylib.tbd
name=libbz2.1.0.dylib
path=/usr/lib/$name
symbols='_BZ2_bzCompress _BZ2_bzCompressEnd _BZ2_bzCompressInit _BZ2_bzDecompress _BZ2_bzDecompressEnd _BZ2_bzDecompressInit'
cat >"$scratch/client.tbd" <<EOF
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '$path'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ $(echo "$symbols" | sed 's/ /, /g') ]
...
EOF
stub=$scratch/stubs/$name.tbd
if [ "$enabled" = 0 ]; then
    [ ! -e "$stub" ]
    stub=$scratch/client.tbd
fi
other=/other/$name
sed "s|$path|$other|" "$scratch/client.tbd" >"$scratch/other.tbd"

compile() {
    "$clang" -target x86_64-apple-macos13 -std=c11 -O2 -fno-builtin \
        -nostdlibinc -I"$fixtures/../../../third_party/darling-bzip2" \
        -Wall -Wextra -Wpedantic -Werror "$@" -c
}
compile "$fixtures/stream.c" -o "$scratch/stream.o"
compile "$fixtures/version.c" -o "$scratch/version.o"
compile -DFILE_PROVIDER "$fixtures/version.c" -o "$scratch/provider.o"
link() {
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" "$@"
}
run() {
    expected=$1
    shift
    status=0
    "$launcher" "$@" >"$scratch/out" 2>"$scratch/log" || status=$?
    cat "$scratch/log"
    [ "$status" = "$expected" ]
}

for fixups in -no_fixup_chains -fixup_chains; do
    root=$scratch/$fixups
    mkdir -p "$root/usr/lib"
    link -e _main -o "$root/stream" "$scratch/stream.o" "$stub" "$system"
    link -e _main -o "$root/other" "$scratch/stream.o" "$scratch/other.tbd" "$system"
    link -dylib -install_name "$path" -o "$scratch/provider" "$scratch/provider.o"
    link -e _main -o "$root/version" "$scratch/version.o" "$scratch/provider" "$system"

    run 1 "$root/other"
    grep -Fq "missing dependency $other" "$scratch/log"
    if [ "$enabled" = 1 ]; then
        for mode in '' custom; do
            run 73 "$root/stream" ${mode:+"$mode"}
            echo "d86a4a646cdb36a58dc6c39792409d3468816662af5d716bbea65b705e77d7d8  $scratch/out" |
                sha256sum -c -
        done
        run 1 "$root/version"
        grep -Fq "missing strong import _BZ2_bzlibVersion from host image $path" "$scratch/log"
    else
        run 1 "$root/stream"
        grep -Fq "missing dependency $path" "$scratch/log"
    fi
    mv "$scratch/provider" "$root$path"
    run 47 "$root/version"
done
