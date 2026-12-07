#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$2" --stubs "$scratch/stubs"
cat > "$scratch/hooks.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libVmFixture.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _observe_pages, _observe_teardown, _place_next_page ]
...
STUB
for mode in plain observed; do
    define= extra=
    if [ "$mode" = observed ]; then define=-DOBSERVE; extra=$scratch/hooks.tbd; fi
    "$3" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror $define -c "$(dirname "$0")/main.c" -o "$scratch/main.o"
    for fixups in -no_fixup_chains -fixup_chains; do
        "$4" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
            -o "$scratch/App" "$scratch/main.o" "$scratch/stubs/libSystem.B.dylib.tbd" ${extra:+"$extra"}
        echo "$mode $fixups (seed 0x912f7b; 32 x 24 transitions)"
        if [ "$mode" = plain ]; then
            "$1" "$scratch/App" || { echo "guest failed at line $?" >&2; exit 1; }
        else
            MACCOMPAT_VM_GUEST=$scratch/App "$5"
        fi
    done
done
