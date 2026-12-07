#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
python=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
ulimit -c 0
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"

compile() {
    "$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
        -x c -c - -o "$scratch/$1.o"
}
compile implementation <<'C'
int reexport_answer(int value)
{
    return value * 3;
}
C
compile umbrella <<'C'
int umbrella_anchor = 1;
C
compile client <<'C'
extern int reexport_answer(int);
int main(void)
{
    return reexport_answer(20) + 7;
}
C

link() {
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" "$@"
}
run_client() {
    status=0
    "$launcher" ${3:+--defer-missing-lazy} "$scratch/Client" >"$scratch/log" 2>&1 || status=$?
    if [ "$status" -ne "$1" ] || ! grep -F "$2" "$scratch/log"; then
        echo "$fixups: expected status $1 and '$2', got $status:" >&2
        cat "$scratch/log" >&2
        exit 1
    fi
}

frameworks=$scratch/Frameworks
mkdir "$frameworks"
impl=$frameworks/libImplementation.dylib
umbrella=$frameworks/libUmbrella.dylib
for fixups in -fixup_chains -no_fixup_chains; do
    link -dylib -install_name @loader_path/libImplementation.dylib \
        -o "$impl" "$scratch/implementation.o"
    link -dylib -install_name @executable_path/Frameworks/libUmbrella.dylib \
        -o "$umbrella" "$scratch/umbrella.o" -reexport_library "$impl"
    link -e _main -L"$frameworks" -o "$scratch/Client" "$scratch/client.o" "$umbrella" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    run_client 67 'guest main returned 67'

    # Preserve both the linked client and the mapped implementation for the control.
    "$python" - "$umbrella" <<'PY'
from pathlib import Path
import struct
import sys

path = Path(sys.argv[1])
image = bytearray(path.read_bytes())
ncmds, = struct.unpack_from('<I', image, 16)
offset = 32
reexports = []
for _ in range(ncmds):
    command, size = struct.unpack_from('<II', image, offset)
    if command == 0x8000001f:  # LC_REEXPORT_DYLIB
        reexports.append(offset)
    offset += size
if len(reexports) != 1:
    raise SystemExit(f'expected one umbrella re-export, got {len(reexports)}')
struct.pack_into('<I', image, reexports[0], 0xc)  # LC_LOAD_DYLIB
path.write_bytes(image)
PY
    if [ "$fixups" = -no_fixup_chains ]; then
        # The client's only use is a lazy pointer, so the load succeeds and the call aborts.
        run_client 1 'missing strong import _reexport_answer'
        run_client 134 'missing symbol called: _reexport_answer (referenced from ' defer
        grep -F "expected in $(cd "$frameworks" && pwd -P)/libUmbrella.dylib)" "$scratch/log"
    else
        run_client 1 'missing strong import _reexport_answer'
    fi
    rm "$impl"
    run_client 1 'libUmbrella.dylib: missing dependency @loader_path/libImplementation.dylib'
done
