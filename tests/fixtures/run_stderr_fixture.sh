#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -O1 -fno-builtin -Wall -Wextra -Wpedantic -Werror \
    -c "$(dirname "$0")/macho_stderr_app.c" -o "$scratch/app.o"
"$clang" -target x86_64-apple-macos13 -O1 -fno-builtin -Wall -Wextra -Wpedantic -Werror \
    -c "$(dirname "$0")/macho_clearerr_app.c" -o "$scratch/clearerr.o"

for fixups in -no_fixup_chains -fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/Stderr" "$scratch/app.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    for mode in fwrite fputc callbacks; do
        : >"$scratch/output"
        LOGIC_COMPAT_LOG_LEVEL=error "$launcher" "$scratch/Stderr" "$scratch/output" "$mode" \
            "$scratch/buffered" 2<>"$scratch/output" || {
                echo "stderr guest ($fixups, $mode) failed with status $?" >&2
                strings "$scratch/output" >&2
                exit 1
            }
    done
    printf 'A\377\nlast' >"$scratch/input"
    printf 'A:1\377B!' >"$scratch/expected"
    LOGIC_COMPAT_LOG_LEVEL=error "$launcher" "$scratch/Stderr" "$scratch/stdout" streams \
        "$scratch/buffered" <"$scratch/input" >"$scratch/stdout" || {
            echo "standard stream guest ($fixups) failed with status $?" >&2
            exit 1
        }
    cmp "$scratch/expected" "$scratch/stdout"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/Clearerr" "$scratch/clearerr.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    printf a >"$scratch/growing-file"
    "$launcher" "$scratch/Clearerr" "$scratch/growing-file"
done
