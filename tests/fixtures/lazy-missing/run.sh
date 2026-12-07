#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# A strong import that only a lazy pointer names fails when it is called, as
# dyld binds it to __dyld_missing_symbol_abort. Every other missing import
# still fails the load.
set -eu
launcher=$1
clang=$3
linker=$4
objdump=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
# The launcher reports images by their canonical paths.
scratch=$(cd "$scratch" && pwd -P)
status=0
export LOGIC_COMPAT_HOME=$scratch/home
ulimit -c 0

cat > "$scratch/libSystem.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libSystem.B.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ dyld_stub_binder, _maccompat_absent_function, _maccompat_absent_data ]
...
STUB

# build NAME FIXUPS [DEFINE]
build() {
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror ${3:+"$3"} -c "$(dirname "$0")/main.c" \
        -o "$scratch/$1.o"
    mkdir "$scratch/$1"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$2" -e _main \
        -o "$scratch/$1/App" "$scratch/$1.o" "$scratch/libSystem.tbd"
}
# run NAME [ARG ...]: leaves the launcher's status in $status and its output in log.
run() {
    name=$1
    shift
    status=0
    "$launcher" ${defer_missing:+--defer-missing-lazy} "$scratch/$name/App" "$@" >"$scratch/log" 2>&1 || status=$?
    cat "$scratch/log"
}
fail() {
    echo "lazy-missing: $1 (launcher status $status)" >&2
    exit 1
}
lazy_slot='^__DATA +__la_symbol_ptr +0x[[:xdigit:]]+ +libSystem +_maccompat_absent_function$'
# refuses_load NAME SYMBOL: the load fails before main, even though main would return 42.
refuses_load() {
    run "$1"
    [ "$status" -eq 1 ] || fail "$1 should not load"
    grep -Fq "cannot load $scratch/$1/App: " "$scratch/log" || fail "$1 has no load error"
    grep -Fq "missing strong import $2 from host image /usr/lib/libSystem.B.dylib" \
        "$scratch/log" || fail "$1 does not name $2"
    ! grep -Fq "starting " "$scratch/log" || fail "$1 reached guest code"
}

# tables NAME: writes the image's lazy-table and bind-table.
tables() {
    "$objdump" --macho --lazy-bind "$scratch/$1/App" >"$scratch/lazy-table"
    "$objdump" --macho --bind "$scratch/$1/App" >"$scratch/bind-table"
}

build classic -no_fixup_chains
tables classic
grep -Eq "$lazy_slot" "$scratch/lazy-table" || fail "classic import is not in the lazy table"
! grep -q _maccompat_absent "$scratch/bind-table" || fail "classic import has a non-lazy bind"

defer_missing=''
refuses_load classic _maccompat_absent_function
defer_missing=yes
run classic
[ "$status" -eq 42 ] || fail "uncalled lazy import should not stop the guest"
grep -Fq "guest main returned 42" "$scratch/log" || fail "guest main did not return 42"
grep -Fq "lazy imports without a provider: 1" "$scratch/log" || fail "no load-time warning"

run classic call
[ "$status" -eq 134 ] || fail "calling the missing import should abort"
grep -Fq "[critical] missing symbol called: _maccompat_absent_function (referenced from \
$scratch/classic/App, expected in /usr/lib/libSystem.B.dylib)" "$scratch/log" ||
    fail "the abort does not name the import"
! grep -Fq "guest main returned" "$scratch/log" || fail "the missing import returned"

# The same import also initializes a data pointer, which is bound at load.
build address -no_fixup_chains -DTAKE_ADDRESS
tables address
grep -Eq "$lazy_slot" "$scratch/lazy-table" || fail "address import is not in the lazy table"
grep -Eq '^__DATA +__data +0x[[:xdigit:]]+ +pointer +0 +libSystem +_maccompat_absent_function$' \
    "$scratch/bind-table" || fail "address import has no non-lazy bind"
refuses_load address _maccompat_absent_function

build data -no_fixup_chains -DREAD_DATA
tables data
grep -Eq '^__DATA_CONST +__got +0x[[:xdigit:]]+ +pointer +0 +libSystem +_maccompat_absent_data$' \
    "$scratch/bind-table" || fail "data import has no non-lazy bind"
refuses_load data _maccompat_absent_data

build chained -fixup_chains
tables chained
! grep -q _maccompat_absent "$scratch/lazy-table" || fail "chained image has a lazy table"
refuses_load chained _maccompat_absent_function
