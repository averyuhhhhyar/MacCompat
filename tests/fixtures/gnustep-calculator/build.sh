#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
if [ "$#" -ne 3 ]; then
    echo "usage: sh $0 SOURCE_ARCHIVE BUILD_DIR OUTPUT_DIR" >&2
    exit 2
fi
archive=$1 build=$2 output=$3
revision=33ee754736e5df3c019b0b5d70970c646e8d92ba
digest=608f6275f0c1664d4e62deda6de2777a109784a8e2de47336b643df1701ed2fc
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

cp -- "$archive" "$work/source.tar.gz"
printf '%s  %s\n' "$digest" "$work/source.tar.gz" | sha256sum -c -
mkdir "$work/src" "$work/stubs"
tar -xzf "$work/source.tar.gz" --strip-components=3 -C "$work/src" "tests-examples-$revision/gui/Calculator"
"$build/bin/objc-fixture-test" --stubs "$work/stubs"
for unit in main CalcBrain CalcFace; do
    "${CLANG:-clang-21}" -target x86_64-apple-macos13 -O2 -I"$here/include" \
        -c "$work/src/$unit.m" -o "$work/$unit.o"
done
for fixups in fixup_chains no_fixup_chains; do
    "${LD64:-ld64.lld-21}" -arch x86_64 -platform_version macos 13 13 "-$fixups" -e _main \
        -o "$work/Calculator-$fixups" "$work/main.o" "$work/CalcBrain.o" "$work/CalcFace.o" \
        "$work/stubs/AppKit.tbd" "$work/stubs/Foundation.tbd" "$work/stubs/CoreFoundation.tbd" \
        "$work/stubs/libobjc.A.dylib.tbd" "$work/stubs/libSystem.B.dylib.tbd"
done
mkdir -p "$output"
mv -- "$work/Calculator-fixup_chains" "$work/Calculator-no_fixup_chains" "$output/"
