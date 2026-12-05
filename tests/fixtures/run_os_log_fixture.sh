#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
stub_writer=$2
clang=$3
linker=$4
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"

"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_os_log_app.m" -o "$scratch/log.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/Log" "$scratch/log.o" "$scratch/stubs/libSystem.B.dylib.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/CoreFoundation.tbd"
    for level in info error off; do
        LOGIC_COMPAT_LOG_LEVEL=$level "$launcher" "$scratch/Log" "$level" \
            >"$scratch/stdout" 2>"$scratch/stderr" || { cat "$scratch/stderr" >&2; exit 1; }
        test ! -s "$scratch/stdout"
        sed -n 's/^.*\] \(\[[a-z]*\] os_log .*\)$/\1/p' "$scratch/stderr" >"$scratch/actual"
        : > "$scratch/expected"
        if [ "$level" = info ]; then
            echo '[info] os_log fixture.sparkle/updates: update {available} at 100%' >>"$scratch/expected"
        fi
        if [ "$level" != off ]; then
            echo '[error] os_log fixture.sparkle/updates: request failed' >>"$scratch/expected"
            echo '[error] os_log fixture.sparkle/updates: (null)' >>"$scratch/expected"
        fi
        diff -u "$scratch/expected" "$scratch/actual"
    done
    echo "Unified logging ($fixups): ARC handles, public strings, level filtering and private/invalid records checked"
done
