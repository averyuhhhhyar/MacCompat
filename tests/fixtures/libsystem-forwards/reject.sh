#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
clang=$3
linker=$4
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home

# A link-only stub lets us request a strong function pointer that the real image
# doesn't export. Keep a real libSystem dependency even for the wrong-ordinal case.
mkdir "$scratch/stubs"
"$2" --stubs "$scratch/stubs"
for symbol in _gnu_get_libc_version _wcslen; do
    case $symbol in
        _gnu_get_libc_version) image=/usr/lib/libSystem.B.dylib ;;
        _wcslen) image=/usr/lib/libobjc.A.dylib ;;
    esac
    cat >"$scratch/claim.tbd" <<STUB
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '$image'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ $symbol ]
...
STUB
    "$clang" -target x86_64-apple-macos13 -x assembler -c -o "$scratch/guest.o" - <<ASM
.text
.globl _main
_main:
    xorl %eax, %eax
    retq
.data
.p2align 3
.quad $symbol
ASM
    for fixups in -fixup_chains -no_fixup_chains; do
        set -- "$scratch/claim.tbd"
        if [ "$symbol" = _wcslen ]; then
            set -- "$@" -needed_library "$scratch/stubs/libSystem.B.dylib.tbd"
        fi
        "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
            -o "$scratch/guest" "$scratch/guest.o" "$@"
        status=0
        "$launcher" "$scratch/guest" >"$scratch/log" 2>&1 || status=$?
        cat "$scratch/log"
        test "$status" = 1
        grep -Fq "missing strong import $symbol from host image $image" "$scratch/log"
    done
done
