#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
out=$1
clang=$2
ld=$3
fixups=$4
src=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
mkdir -p "$out"
cd "$out"
for unit in main umbrella overlay; do
    "$clang" -target x86_64-apple-macos13 -O1 -fno-stack-protector -Wall -Wextra -Wpedantic -Werror \
        -c "$src/$unit.c" -o "$unit.o"
done
cat > system.tbd <<'TBD'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libSystem.B.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ dyld_stub_binder, _write, _dladdr, _getsectiondata ]
...
TBD
cat > umbrella.tbd <<'TBD'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '@loader_path/libUmbrella.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _umbrella_state ]
...
TBD
link() { "$ld" -arch x86_64 -platform_version macos 13 13 "$fixups" "$@"; }
link -dylib -install_name @loader_path/libOverlay.dylib -o libOverlay.dylib overlay.o umbrella.tbd system.tbd
link -dylib -install_name @loader_path/libUmbrella.dylib -o libUmbrella.dylib umbrella.o -reexport_library libOverlay.dylib system.tbd
link -e _main -L. -o Client main.o libUmbrella.dylib system.tbd
