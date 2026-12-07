#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
runner=$1
writer=$2
clang=$3
linker=$4
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home

mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
cat > "$scratch/workers.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libKeyFixture.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _run_workers, _run_final_pass_worker, _exiting_worker, _start_shutdown_worker, _await_exit_handler, _signal_exit_handler, _previous_identity_names ]
...
STUB

for scenario in main shutdown identity final-pass; do
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -nostdlibinc -fno-builtin \
        -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/$scenario.c" -o "$scratch/$scenario.o"
done
for kind in classic chained; do
    mkdir "$scratch/$kind"
    fixups=-no_fixup_chains
    if [ "$kind" = chained ]; then fixups=-fixup_chains; fi
    for scenario in main shutdown identity final-pass; do
        "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
            -o "$scratch/$kind/$scenario" "$scratch/$scenario.o" \
            "$scratch/stubs/libSystem.B.dylib.tbd" "$scratch/workers.tbd"
    done
done
MACCOMPAT_PTHREAD_KEY_FIXTURES=$scratch "$runner"
