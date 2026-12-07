#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
out=$1 clang=$2 linker=$3 nm=$4
here=$(dirname "$0")
: "${MACOS_SDK:?set MACOS_SDK to the Darwin SDK directory}"
: "${DARWIN_LIBCXX_INCLUDE:?set DARWIN_LIBCXX_INCLUDE to the matching libc++ include directory}"
: "${DARWIN_LIBCXX_LIB:?set DARWIN_LIBCXX_LIB to the directory containing the guest dylibs}"

mkdir -p "$out/usr/lib"
cp -L "$DARWIN_LIBCXX_LIB/libc++.1.dylib" "$DARWIN_LIBCXX_LIB/libc++abi.dylib" "$out/usr/lib/"
"$clang" -target x86_64-apple-macos13 -std=c++17 -O0 -isysroot "$MACOS_SDK" \
    -nostdinc++ -isystem "$DARWIN_LIBCXX_INCLUDE" -fno-exceptions -fno-rtti -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$here/main.cpp" -o "$out/main.o"

wstring='St3__112basic_stringIwNS_11char_traitsIwEENS_9allocatorIwEEE'
for encoding in no_fixup_chains fixup_chains; do
    guest="$out/wstring-$encoding"
    "$linker" -arch x86_64 -platform_version macos 13 14.5 "-$encoding" -syslibroot "$MACOS_SDK" \
        -e _main -o "$guest" "$out/main.o" "$out/usr/lib/libc++.1.dylib" -lSystem
    "$nm" --arch=x86_64 -um "$guest" >"$guest.imports"
    for member in "__ZN${wstring}6appendEPKwm" "__ZNK${wstring}4findEPKwmm" "__ZNK${wstring}7compareEmmPKwm"; do
        if ! grep -Fq "(undefined) external $member (from libc++)" "$guest.imports"; then
            cat "$guest.imports" >&2
            echo "$encoding: expected an out-of-line libc++ import for $member" >&2
            exit 1
        fi
    done
done
