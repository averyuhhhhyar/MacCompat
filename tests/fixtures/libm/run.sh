#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the libm and compiler-rt guest in both fixup encodings, after checking
# that each image really imports every function under test from libSystem.
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
objdump=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home

imports='_ceill _cos _cosf _cosl _exp _exp2 _exp2f _exp2l _expf _expl _floorl _fma _fmaf _fmal
    _fmod _fmodf _fmodl _log _log10 _log10f _log10l _log2 _log2f _log2l _logf _logl _nearbyintl
    _remainder _remainderf _remainderl _rintl _roundl _sin _sinf _sinl _truncl
    ___divti3 ___modti3 ___udivti3 ___umodti3 ___truncsfhf2'

mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -nostdlibinc -fno-builtin \
    -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/main.c" -o "$scratch/main.o"
for fixups in -no_fixup_chains -fixup_chains; do
    guest=$scratch/Math$fixups
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$guest" "$scratch/main.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    if [ "$fixups" = -fixup_chains ]; then
        "$objdump" --macho --chained-fixups "$guest" |
            sed -n '/lib_ordinal = 1 (libSystem)/{n;n;s/.*(\(.*\))$/\1/p;}' > "$scratch/bound"
    else
        "$objdump" --macho --bind --lazy-bind "$guest" |
            sed -n 's/.* libSystem  *\([^ ]*\)$/\1/p' > "$scratch/bound"
    fi
    count=0
    for symbol in $imports; do
        if ! grep -Fxq -- "$symbol" "$scratch/bound"; then
            echo "$guest does not import $symbol from libSystem" >&2
            exit 1
        fi
        count=$((count + 1))
    done
    "$launcher" "$guest"
    echo "libSystem ($fixups): $count libm and compiler-rt imports bound, called and verified"
done
