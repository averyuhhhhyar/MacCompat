#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
system=$scratch/stubs/libSystem.B.dylib.tbd

# SHA-256 of the 0xc88-byte x86_64 _DefaultRuneLocale object described by
# darlinghq/darling-libc@47cb739db04b209e0f6d981dbaaadc3f685dc363, locale/FreeBSD/table.c.
digest=ab180433466284910df2842700a53dc6cca9f3502d8580f8777224996b80adcc
compile() {
    "$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
        -c "$fixtures/macho_rune_locale_app.c" "$@"
}
link_guest() {
    "$linker" -arch x86_64 -platform_version macos 13 13 "$1" -e _main \
        -o "$scratch/$2" "$scratch/$2.o" "$3"
}
compile -o "$scratch/locale.o"

# Only the link-time stub advertises this spelling; the runtime must reject the strong import.
sed 's/__DefaultRuneLocale/__DefaultRuneLocaleTypo/g' "$system" >"$scratch/typo.tbd"
compile -D_DefaultRuneLocale=_DefaultRuneLocaleTypo -o "$scratch/typo.o"
for fixups in -fixup_chains -no_fixup_chains; do
    link_guest "$fixups" locale "$system"
    "$launcher" "$scratch/locale" 9>"$scratch/object" || {
        echo "Rune-locale guest ($fixups) failed with status $?" >&2
        exit 1
    }
    printf '%s  %s\n' "$digest" "$scratch/object" | sha256sum --check

    link_guest "$fixups" typo "$scratch/typo.tbd"
    status=0
    "$launcher" "$scratch/typo" >"$scratch/log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] ||
        ! grep -Fq 'missing strong import __DefaultRuneLocaleTypo from host image /usr/lib/libSystem.B.dylib' "$scratch/log"; then
        cat "$scratch/log" >&2
        echo "Expected a missing strong rune-locale import ($fixups), got status $status" >&2
        exit 1
    fi
done
