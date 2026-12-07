#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1 writer=$2 clang=$3 linker=$4 python=$5
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
export LOGIC_COMPAT_LOG_LEVEL=info
ulimit -c 0
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$python" "$here/verify.py" "$scratch/stubs/libSystem.B.dylib.tbd" "$6"
"$clang" -target x86_64-apple-macos13 -std=c++17 -O1 -fblocks -fno-builtin -fno-exceptions \
    -fno-rtti -nostdlibinc -Wall -Wextra -Wpedantic -Werror -c "$here/blocks.cpp" -o "$scratch/blocks.o"
for guest in strings resources termination; do
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fblocks -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror -c "$here/$guest.c" -o "$scratch/$guest.o"
done
for encoding in no_fixup_chains fixup_chains; do
    for guest in strings resources blocks termination; do
        "$linker" -arch x86_64 -platform_version macos 13 13 "-$encoding" -e _main \
            -o "$scratch/$guest" "$scratch/$guest.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    done
    "$python" - "$launcher" "$scratch" <<'PY'
from pathlib import Path
import resource
import signal
import subprocess
import sys

launcher, scratch = sys.argv[1], Path(sys.argv[2])
def limit_descriptors():
    soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
    resource.setrlimit(resource.RLIMIT_NOFILE, (min(soft, 64), hard))

for guest, args, expected, message in [
    ('strings', [], 73, b'guest main returned 73'),
    ('blocks', [], 73, b'guest main returned 73'),
    ('resources', [scratch / 'round-trip.bin'], 73, b'guest main returned 73'),
    ('termination', ['abort'], -signal.SIGABRT, None),
    ('termination', ['binder'], -signal.SIGABRT, b'dyld_stub_binder reached:'),
]:
    result = subprocess.run([launcher, scratch / guest, *args], capture_output=True, timeout=15,
                            preexec_fn=limit_descriptors if guest == 'resources' else None)
    if result.returncode != expected or (message and message not in result.stderr):
        sys.exit(f'{guest} {args}: status {result.returncode}, stderr {result.stderr!r}')
PY
    echo "$encoding: 8192 generated string cases, seed 0x73154ab9; abort and binder termination verified"
    echo "$encoding: 1024 allocation/resizes and 128 stream cycles, seed 0x4b89d11, at most 64 FDs"
    echo "$encoding: 2048 escaping block lifetimes, class identity and shared byref state verified"
done
