#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
runner=$2
clang=$3
linker=$4
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home

cat > "$scratch/system.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libSystem.B.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ __tlv_bootstrap, dyld_stub_binder ]
...
STUB
cat > "$scratch/test.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libTlvTest.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _publish_accessors ]
...
STUB

compile() {
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-stack-protector \
        -Wall -Wextra -Wpedantic -Werror -c "$@"
}
compile "$fixtures/image.c" -o "$scratch/app.o"
compile -DTLV_DYLIB "$fixtures/image.c" -o "$scratch/library.o"
compile "$fixtures/main.c" -o "$scratch/standalone.o"
compile -DTLV_TEST_HOST "$fixtures/main.c" -o "$scratch/threaded.o"
"$clang" -target x86_64-apple-macos13 -c "$fixtures/registers.s" -o "$scratch/registers.o"
echo 'int main(void) { return 0; }' | compile -x c - -o "$scratch/no-tlv.o"
"$linker" -arch x86_64 -platform_version macos 13 13 -e _main \
    -o "$scratch/no-tlv" "$scratch/no-tlv.o"

for kind in classic chained; do
    fixups=-no_fixup_chains
    if [ "$kind" = chained ]; then fixups=-fixup_chains; fi
    directory=$scratch/$kind
    mkdir "$directory"
    library=$directory/libstorage.dylib
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -dylib \
        -install_name @executable_path/libstorage.dylib -o "$library" \
        "$scratch/library.o" "$scratch/registers.o" "$scratch/system.tbd"
    for executable in standalone threaded; do
        set --
        if [ "$executable" = threaded ]; then set -- "$scratch/test.tbd"; fi
        "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
            -o "$directory/$executable" "$scratch/$executable.o" "$scratch/app.o" \
            "$scratch/registers.o" "$library" "$scratch/system.tbd" "$@"
    done
done

export MACCOMPAT_INTEL_TLV_FIXTURES=$scratch
# The first TLV bind in this process must still need to create the Intel TLV key.
"$runner" --gtest_filter='IntelTlvKeyExhaustion.*'
"$runner" --gtest_filter='-IntelTlvKeyExhaustion.*'
for kind in classic chained; do
    status=0
    "$launcher" "$scratch/$kind/standalone" || status=$?
    if [ "$status" -ne 73 ]; then
        echo "$kind standalone: expected guest status 73, got $status" >&2
        exit 1
    fi
done
