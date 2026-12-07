#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
objdump=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
system=$scratch/stubs/libSystem.B.dylib.tbd
provider=$scratch/libProvider.dylib

compile() {
    "$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
        -c -x c - -o "$scratch/$1.o"
}
link() {
    "$linker" -arch x86_64 -platform_version macos 13 13 -no_fixup_chains "$@"
}
link_client() {
    link -e _main -export_dynamic -o "$scratch/Client" "$@" "$system"
}
run_client() {
    status=0
    "$launcher" "$scratch/Client" >"$scratch/log" 2>&1 || status=$?
    cat "$scratch/log"
    if [ "$status" -ne "$1" ] || ! grep -Fq "guest main returned $1" "$scratch/log"; then
        echo "$2: expected guest result $1, got launcher status $status" >&2
        exit 1
    fi
}

compile caller <<'C'
extern int replaceable(void);
int through_provider(void) { return replaceable(); }
C
compile fallback <<'C'
extern int through_provider(void);
int main(void) { return through_provider(); }
C
compile override <<'C'
extern int through_provider(void);
int replaceable(void) { return 73; }
int main(void) { return through_provider(); }
C

compile weak <<'C'
__attribute__((weak)) int replaceable(void) { return 41; }
C
link -dylib -install_name @executable_path/libProvider.dylib -o "$provider" \
    "$scratch/weak.o" "$scratch/caller.o" "$system"
"$objdump" --macho --weak-bind "$provider" >"$scratch/weak-table"
weak_slot='^__DATA +__la_symbol_ptr +0x[[:xdigit:]]+ +pointer +0 +_replaceable$'
grep -E "$weak_slot" "$scratch/weak-table"
slot=$(awk '$NF == "_replaceable" {print $3}' "$scratch/weak-table")
"$objdump" --macho --rebase "$provider" >"$scratch/rebase-table"
awk -v slot="$slot" '
    $1 == "__DATA" && $2 == "__la_symbol_ptr" && $3 == slot && $4 == "pointer" {
        print; found = 1
    }
    END { exit !found }
' "$scratch/rebase-table"

link_client "$scratch/fallback.o" "$provider"
run_client 41 'single weak provider'

alternate=$scratch/libAlternate.dylib
compile alternate <<'C'
__attribute__((weak)) int replaceable(void) { return 59; }
int through_alternate(void) { return replaceable(); }
C
link -dylib -install_name @executable_path/libAlternate.dylib -o "$alternate" \
    "$scratch/alternate.o" "$system"
"$objdump" --macho --weak-bind "$alternate" >"$scratch/alternate-table"
grep -E "$weak_slot" "$scratch/alternate-table"
compile order <<'C'
extern int through_provider(void);
extern int through_alternate(void);
int main(void)
{
    int chosen = through_provider();
    return through_alternate() == chosen ? chosen : 99;
}
C
link_client "$scratch/order.o" "$provider" "$alternate"
run_client 41 'libProvider loaded first'
link_client "$scratch/order.o" "$alternate" "$provider"
run_client 59 'libAlternate loaded first'

# Chained executables can advertise an override without a classic weak-bind table.
"$linker" -arch x86_64 -platform_version macos 13 13 -fixup_chains -e _main -export_dynamic \
    -o "$scratch/Client" "$scratch/override.o" "$provider" "$system"
"$objdump" --macho --private-headers "$scratch/Client" >"$scratch/client-headers"
awk '
    /^MH_MAGIC_64 .* WEAK_DEFINES( |$)/ { print; weak_defines = 1 }
    $1 == "cmd" && $2 == "LC_DYLD_CHAINED_FIXUPS" { print; chained = 1 }
    $1 == "cmd" && ($2 == "LC_DYLD_INFO" || $2 == "LC_DYLD_INFO_ONLY") { classic = 1 }
    END { exit !(weak_defines && chained && !classic) }
' "$scratch/client-headers"
run_client 73 'chained executable overrides the classic dylib'

link_client "$scratch/override.o" "$provider"
"$objdump" --macho --weak-bind "$scratch/Client" >"$scratch/client-table"
grep -E '^ +strong +_replaceable$' "$scratch/client-table"
run_client 73 'strong executable override'

compile strong <<'C'
int replaceable(void) { return 41; }
C
link -dylib -install_name @executable_path/libProvider.dylib -o "$provider" \
    "$scratch/strong.o" "$scratch/caller.o" "$system"
# The unchanged client still has its marker; the new provider has no weak slot.
run_client 41 'existing client with strong provider'
link_client "$scratch/override.o" "$provider"
run_client 41 'relinked all-strong client and provider'

# A weak write into an initialized TLS template must precede the per-thread snapshot.
compile thread_caller <<'C'
extern int replaceable(void);
static _Thread_local int (*volatile selected)(void) = replaceable;
int through_provider(void) { return selected(); }
C
link -dylib -install_name @executable_path/libProvider.dylib -o "$provider" \
    "$scratch/weak.o" "$scratch/thread_caller.o" "$system"
"$objdump" --macho --weak-bind "$provider" >"$scratch/thread-table"
grep -E '^__DATA +__thread_data +0x[[:xdigit:]]+ +pointer +0 +_replaceable$' "$scratch/thread-table"
link_client "$scratch/fallback.o" "$provider"
run_client 41 'thread-local weak fallback'
link_client "$scratch/override.o" "$provider"
run_client 73 'thread-local executable override'
