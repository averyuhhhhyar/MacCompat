#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
python=$5
src=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home LOGIC_COMPAT_LOG_LEVEL=error
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -fno-stack-protector -nostdlibinc \
    -Wall -Wextra -Wpedantic -Werror -c "$src/main.c" -o "$scratch/main.o"
"$python" "$src/cases.py" "$scratch"
printf 'raw:P\t"\\" %% \000\nV[  A%%] -7 8 -9000000000:0x1f\nline %%n\n\n\376\000' >"$scratch/stdout.expected"
printf 'err:1+2:end\n' >"$scratch/stderr.expected"
printf 'exit:73' >"$scratch/exit.expected"
for fixups in -no_fixup_chains -fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/App" "$scratch/main.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$launcher" "$scratch/App" </dev/null >"$scratch/out" 2>"$scratch/err" || {
        echo "stdout ($fixups): status $? (guest failures report main.c line)" >&2
        cat "$scratch/err" >&2
        exit 1
    }
    cmp "$scratch/stdout.expected" "$scratch/out"
    cmp "$scratch/stderr.expected" "$scratch/err"
    "$launcher" "$scratch/App" exit >"$scratch/out" 2>"$scratch/err"
    cmp "$scratch/exit.expected" "$scratch/out"
    cmp /dev/null "$scratch/err"
    "$launcher" "$scratch/App" unsupported >"$scratch/out" 2>"$scratch/err"
    cmp /dev/null "$scratch/out"
    cmp /dev/null "$scratch/err"
    "$launcher" "$scratch/App" generated <"$scratch/rows" >"$scratch/out" 2>"$scratch/err"
    cmp "$scratch/bytes.expected" "$scratch/out"
    cmp "$scratch/returns.expected" "$scratch/err"
done
