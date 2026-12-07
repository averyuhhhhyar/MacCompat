#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
clang=$3
linker=$4
unavailable=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
export LOGIC_COMPAT_LOG_LEVEL=info
cat >"$scratch/system.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libSystem.B.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ dyld_stub_binder, _write, _pthread_self, _pthread_mach_thread_np, _pthread_from_mach_thread_np, _pthread_key_create, _pthread_setspecific, _pthread_getspecific, _pthread_key_delete ]
...
STUB

launch() {
    status=0
    "$1" "$scratch/App" >"$scratch/log" 2>&1 || status=$?
    cat "$scratch/log"
}
check_started() {
    [ "$status" = 0 ]
    grep -Fxq 'fixture init' "$scratch/log"
    grep -Fxq 'fixture entry' "$scratch/log"
}
check_refused() {
    [ "$status" = 1 ]
    grep -Fq 'PR_GET_TID_ADDRESS required' "$scratch/log"
    grep -F "$symbol" "$scratch/log" | grep -Fq 'libSystem.B.dylib'
    if grep -Eq '^fixture (init|entry)$' "$scratch/log"; then exit 1; fi
}

index=0
for symbol in keys _pthread_self _pthread_mach_thread_np _pthread_from_mach_thread_np; do
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror -DIDENTITY_CASE=$index \
        -c "$(dirname "$0")/main.c" -o "$scratch/main.o"
    for fixups in -no_fixup_chains -fixup_chains; do
        "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
            -o "$scratch/App" "$scratch/main.o" "$scratch/system.tbd"
        launch "$launcher"
        if [ "$symbol" = keys ]; then
            check_started
            native_identity=yes
            if grep -Fq 'pthread identity exports unavailable' "$scratch/log"; then
                native_identity=no
            fi
        elif [ "$native_identity" = yes ]; then
            check_started
        else
            check_refused
        fi
        launch "$unavailable"
        if [ "$symbol" = keys ]; then check_started; else check_refused; fi
    done
    index=$((index + 1))
done
