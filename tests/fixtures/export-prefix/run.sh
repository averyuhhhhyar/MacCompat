#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# A client calls _ab and _abc from a dylib, first with the trie ld64.lld writes
# (_ab is a terminal node with a child) and then with the dylib's trie
# re-encoded the way address-ordered ld64 writes it (_ab sits behind an
# empty-label edge).
set -eu
launcher=$1
clang=$3
linker=$4
objdump=$5
python=$6
inspect=$7
here=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
ulimit -c 0

cat > "$scratch/libSystem.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libSystem.B.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ dyld_stub_binder ]
...
STUB

fail() {
    echo "export-prefix $fixups: $1" >&2
    exit 1
}
# expect SHAPE: the provider exports both names, spells _ab as SHAPE,
# macho-inspect lists what llvm-objdump does, and the client reaches the right
# function through each name.
expect() {
    "$objdump" --macho --exports-trie "$provider" >"$scratch/exports"
    cat "$scratch/exports"
    for name in _ab _abc; do
        grep -Eq "^0x[[:xdigit:]]+ +$name\$" "$scratch/exports" || fail "$1: $name is not exported"
    done
    awk '/^0x/ { print $2, tolower($1) }' "$scratch/exports" | sed 's/ 0x0*/ 0x/' | sort \
        >"$scratch/expected"
    "$inspect" --exports "$provider" | sed -n '/^Exports: /,$p' >"$scratch/listing"
    awk 'NR > 1 { print $1, $2 }' "$scratch/listing" | sort >"$scratch/listed"
    cmp "$scratch/expected" "$scratch/listed" || fail "$1: macho-inspect lists other exports"
    shape=$("$python" "$here/ld64_trie.py" shape "$provider" _ab)
    [ "$shape" = "$1" ] || fail "_ab is spelled as $shape, not $1"
    status=0
    "$launcher" "$scratch/Client" >"$scratch/log" 2>&1 || status=$?
    cat "$scratch/log"
    [ "$status" -eq 34 ] || fail "$1: launcher status $status"
    grep -Fq "guest main returned 34" "$scratch/log" || fail "$1: guest main did not return 34"
}

for source in provider main; do
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror -Wno-missing-prototypes -c "$here/$source.c" \
        -o "$scratch/$source.o"
done
provider=$scratch/libProvider.dylib
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -dylib \
        -install_name @executable_path/libProvider.dylib -o "$provider" "$scratch/provider.o" \
        "$scratch/libSystem.tbd"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/Client" "$scratch/main.o" "$provider" "$scratch/libSystem.tbd"
    "$inspect" --symbols --fixups --exports "$scratch/Client" >"$scratch/client-report"
    grep -Fq ' ordinal 1 _ab addend 0' "$scratch/client-report" || fail 'missing _ab bind'
    grep -Eq '^  _main 0x[[:xdigit:]]+$' "$scratch/client-report" || fail 'missing _main export'
    expect 'interior terminal'
    "$python" "$here/ld64_trie.py" rewrite "$provider" _export_prefix_spare
    expect 'empty edge'
done
