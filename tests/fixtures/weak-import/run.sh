#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# libCaller imports a weak function and a weak object that libProvider defines.
# Each of its slots is then written twice: by an ordinary bind naming libProvider
# and by a weak bind. dyld-1042.1 applies the weak binds last, so every image
# must reach the definition that weak lookup selects, whichever library the
# ordinary bind names.
set -eu
launcher=$1
clang=$3
linker=$4
objdump=$5
fixture=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
status=0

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
system=$scratch/libSystem.tbd
provider=$scratch/libProvider.dylib
alternate=$scratch/libAlternate.dylib
caller=$scratch/libCaller.dylib
function=__Z15shared_identityv

fail() {
    echo "weak-import: $1 (launcher status $status)" >&2
    exit 1
}
# compile OBJECT SOURCE [DEFINE ...]
compile() {
    object=$scratch/$1.o
    source=$2
    shift 2
    "$clang" -target x86_64-apple-macos13 -std=c++20 -O1 -fno-builtin -nostdlibinc -nostdinc++ \
        -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic -Werror "$@" -c "$source" -o "$object"
}
link() {
    "$linker" -arch x86_64 -platform_version macos 13 13 -no_fixup_chains "$@"
}
# link_dylib NAME INPUT ...
link_dylib() {
    name=$1
    shift
    link -dylib -install_name "@executable_path/$name.dylib" -o "$scratch/$name.dylib" "$@" "$system"
}
link_app() {
    link -e _main -export_dynamic -o "$scratch/App" "$@" "$system"
}
# expect RESULT CASE
expect() {
    status=0
    "$launcher" "$scratch/App" >"$scratch/log" 2>&1 || status=$?
    cat "$scratch/log"
    [ "$status" -eq "$1" ] || fail "$2: expected guest result $1"
    grep -Fq "guest main returned $1" "$scratch/log" || fail "$2: guest main did not return $1"
}
# repeated IMAGE SECTION ADDEND SYMBOL: an ordinary bind naming libProvider and a
# weak bind write the same slot.
repeated() {
    "$objdump" --macho --bind --weak-bind "$1" >"$scratch/tables"
    awk -v section="$2" -v addend="$3" -v symbol="$4" '
        /^Bind table:/ { table = "ordinary" }
        /^Weak bind table:/ { table = "weak" }
        $2 == section && $4 == "pointer" && $5 == addend && $NF == symbol &&
            (table == "weak" || $6 == "libProvider") { slot[table] = $3 }
        END { exit !(slot["ordinary"] != "" && slot["ordinary"] == slot["weak"]) }
    ' "$scratch/tables" || fail "$1 has no repeated $4 slot in $2"
}
# weak_defines IMAGE
weak_defines() {
    "$objdump" --macho --private-header "$1" | grep -Eq ' WEAK_DEFINES( |$)'
}

compile provider "$fixture/definer.cpp" -DSHARED_IDENTITY=41 -DDEFINER_ENTRY=provider_identity
compile alternate "$fixture/definer.cpp" -DSHARED_IDENTITY=59 -DDEFINER_ENTRY=alternate_identity
compile alternate_strong "$fixture/definer.cpp" -DSHARED_IDENTITY=59 -DSHARED_STRONG \
    -DDEFINER_ENTRY=alternate_identity
compile caller "$fixture/caller.cpp"
compile main "$fixture/main.cpp"
compile main_alternate "$fixture/main.cpp" -DWITH_ALTERNATE
compile main_weak "$fixture/main.cpp" -DSHARED_IDENTITY=73
compile main_strong "$fixture/main.cpp" -DSHARED_IDENTITY=73 -DSHARED_STRONG

link_dylib libProvider "$scratch/provider.o"
link_dylib libCaller "$scratch/caller.o" "$provider"
repeated "$caller" __la_symbol_ptr 0 "$function"
repeated "$caller" __data 0 "$function"
repeated "$caller" __data 3 _shared_bytes
weak_defines "$provider" || fail "libProvider is not marked MH_WEAK_DEFINES"
! weak_defines "$caller" || fail "libCaller defines a weak symbol"

link_app "$scratch/main.o" "$caller" "$provider"
repeated "$scratch/App" __la_symbol_ptr 0 "$function"
expect 41 'only libProvider defines the symbols'

# Weak lookup starts at the executable, so its weak definition is found first.
link_app "$scratch/main_weak.o" "$caller" "$provider"
weak_defines "$scratch/App" || fail "the weak executable is not marked MH_WEAK_DEFINES"
expect 73 'weak definition in the executable'

link_app "$scratch/main_strong.o" "$caller" "$provider"
"$objdump" --macho --weak-bind "$scratch/App" | grep -Eq "^ +strong +$function\$" ||
    fail "the strong executable has no override marker"
expect 73 'strong definition in the executable'

# Of two weak definitions the first in load order is chosen. The executable's own
# dependencies load in link order, before libCaller's.
link_dylib libAlternate "$scratch/alternate.o"
link_app "$scratch/main_alternate.o" "$caller" "$alternate" "$provider"
expect 59 'libAlternate loaded before libProvider'
link_app "$scratch/main_alternate.o" "$caller" "$provider" "$alternate"
expect 41 'libProvider loaded before libAlternate'

# A later definition that is not weak replaces an earlier weak one.
link_dylib libAlternate "$scratch/alternate_strong.o" "$provider"
weak_defines "$alternate" || fail "the strong libAlternate is not marked MH_WEAK_DEFINES"
link_app "$scratch/main_alternate.o" "$caller" "$provider" "$alternate"
expect 59 'strong libAlternate loaded after libProvider'

# The ordinary bind is still resolved, although a weak bind would replace it.
compile hollow - -x c++ <<'CPP'
int provider_identity()
{
    return 73;
}
CPP
link_dylib libProvider "$scratch/hollow.o"
link_app "$scratch/main_weak.o" "$caller" "$provider"
status=0
"$launcher" "$scratch/App" >"$scratch/log" 2>&1 || status=$?
cat "$scratch/log"
[ "$status" -eq 1 ] || fail "a missing ordinary import should fail the load"
grep -Fq "missing strong import $function" "$scratch/log" || fail "the load error names no import"
! grep -Fq "starting " "$scratch/log" || fail "the guest ran without its ordinary import"
