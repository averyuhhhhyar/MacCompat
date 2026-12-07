#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
clang=$3
linker=$4
fixtures=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
cd "$scratch"
mkdir stubs
"$2" --stubs stubs
for source in main unsupported; do
    "$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror -fno-stack-protector \
        -c "$fixtures/$source.c" -o "$source.o"
done
cat > unsupported.tbd <<'TBD'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: /usr/lib/libAppleArchive.dylib
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _AADecompressionInputStreamOpen ]
...
TBD
# AA01 header (31 bytes): regular file note.txt followed by its five binary data bytes.
printf 'AA01\037\000TYP1FPATP\010\000note.txtDATA\005\000\000a\377z\n' > sample.aar
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" -o Client main.o \
        stubs/libAppleArchive.dylib.tbd stubs/libSystem.B.dylib.tbd
    status=0
    (ulimit -n 64; "$launcher" "$scratch/Client" "$scratch/sample.aar" "$scratch/missing" "$scratch") \
        > output || status=$?
    test "$status" = 73
    cmp sample.aar output
    test ! -e missing
    echo "AppleArchive $fixups: 36 bytes matched; EOF, missing path, read failure and close verified"
    "$linker" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" -o Unsupported \
        unsupported.o unsupported.tbd stubs/libSystem.B.dylib.tbd
    status=0
    "$launcher" "$scratch/Unsupported" > unsupported.log 2>&1 || status=$?
    test "$status" = 1
    grep -F 'missing strong import _AADecompressionInputStreamOpen from host image /usr/lib/libAppleArchive.dylib' unsupported.log
done
