#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1 writer=$2 clang=$3 linker=$4 python=$5
fixtures=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
cd "$scratch"
mkdir stubs
"$writer" --stubs stubs
"$python" "$fixtures/cases.py" .
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
    -Wall -Wextra -Wpedantic -Werror -I. -c "$fixtures/client.c" -o client.o
for library in libutil.dylib libutil1.0.dylib; do
    for fixups in -fixup_chains -no_fixup_chains; do
        "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main -o Client \
            client.o "stubs/$library.tbd" stubs/libSystem.B.dylib.tbd
        "$launcher" "$scratch/Client" > actual
        cmp expected actual
        echo "$library ($fixups): return, output and errno matched"
    done
done
