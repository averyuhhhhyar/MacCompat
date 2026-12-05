#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

command -v xvfb-run >/dev/null && command -v setxkbmap >/dev/null || exit 77
launcher=$1
stub_writer=$2
clang=$3
linker=$4
python=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME="$scratch/home"

mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_keyboard_observer.m" \
    -o "$scratch/observer.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" \
        -o "$scratch/Observer" "$scratch/observer.o" "$scratch/stubs/Carbon.tbd" \
        "$scratch/stubs/CoreServices.tbd" "$scratch/stubs/CoreFoundation.tbd" \
        "$scratch/stubs/Foundation.tbd" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    xvfb-run -a -s '-screen 0 1024x768x24 -noreset' "$python" - "$launcher" "$scratch/Observer" <<'PY'
import select
import subprocess
import sys

def layout(name):
    subprocess.run(["setxkbmap", "-layout", name], check=True, timeout=5)

def expect_marker(guest, marker):
    if not select.select([guest.stdout], [], [], 6)[0]:
        raise RuntimeError(f"timed out waiting for {marker!r}")
    actual = guest.stdout.readline()
    if actual != marker:
        raise RuntimeError(f"expected {marker!r}, got {actual!r}, status {guest.poll()}")

layout("us")
with subprocess.Popen(sys.argv[1:], stdout=subprocess.PIPE, stdin=subprocess.DEVNULL) as guest:
    try:
        expect_marker(guest, b"ready\n")
        layout("de")
        expect_marker(guest, b"removed\n")
        layout("us")
        status = guest.wait(timeout=6)
        if status != 0:
            raise RuntimeError(f"guest exited {status}")
    finally:
        if guest.poll() is None:
            guest.kill()
PY
    echo "Keyboard observer ($fixups): US → German → US callbacks verified; removed observer stayed silent"
done
