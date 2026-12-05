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
unset DISPLAY GNUSTEP_HOME

mkdir "$scratch/stubs"
LOGIC_COMPAT_HOME="$scratch/stub-home" "$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -O1 -fobjc-arc -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_cf_preferences.m" -o "$scratch/preferences.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/Preferences" "$scratch/preferences.o" "$scratch/stubs/CoreFoundation.tbd" \
        "$scratch/stubs/Foundation.tbd" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    export LOGIC_COMPAT_HOME="$scratch/home$fixups"
    "$launcher" "$scratch/Preferences" seed
    "$launcher" "$scratch/Preferences" delete
    "$launcher" "$scratch/Preferences" verify
    test ! -e "$LOGIC_COMPAT_HOME/outside.plist"
    test ! -e "$scratch/outside.plist"

    ready="$scratch/ready$fixups"
    mkfifo "$ready"
    "$launcher" "$scratch/Preferences" stage >"$ready" &
    staged=$!
    read -r status <"$ready"
    test "$status" = ready
    "$launcher" "$scratch/Preferences" peer
    wait "$staged"
    "$launcher" "$scratch/Preferences" verify-merge

    export LOGIC_COMPAT_HOME="$scratch/failed$fixups"
    store="$LOGIC_COMPAT_HOME/CFPreferences"
    domain="$store/org.maccompat.preferences.first.plist"
    outside="$scratch/outside$fixups"
    mkdir -p "$LOGIC_COMPAT_HOME" "$outside"
    ln -s "$outside" "$store"
    "$launcher" "$scratch/Preferences" retry
    test ! -e "$outside/org.maccompat.preferences.first.plist"
    unlink "$store"

    mkdir "$store"
    printf 'bplist00truncated' >"$outside/marker"
    ln -s "$outside/marker" "$domain"
    "$launcher" "$scratch/Preferences" retry "$domain"
    test "$(cat "$outside/marker")" = bplist00truncated
    "$launcher" "$scratch/Preferences" verify-retry

    printf 'bplist00truncated' >"$domain"
    "$launcher" "$scratch/Preferences" retry "$domain"
    "$launcher" "$scratch/Preferences" verify-retry

    export LOGIC_COMPAT_HOME="$scratch/write-failure$fixups"
    temporary="$LOGIC_COMPAT_HOME/CFPreferences/.pending"
    mkdir -p "$temporary"
    "$launcher" "$scratch/Preferences" retry "$temporary"
    "$launcher" "$scratch/Preferences" verify-retry
    echo "CFPreferences ($fixups): persistence, deletion, writer merge, confinement and retry verified"
done
