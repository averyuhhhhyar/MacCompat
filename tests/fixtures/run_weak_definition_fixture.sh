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
run_client() {
    status=0
    "$launcher" "$scratch/Client" >"$scratch/log" 2>&1 || status=$?
    cat "$scratch/log"
    test "$status" -eq "$1" && grep -Fq "$2" "$scratch/log"
}

compile caller <<'C'
extern int replaceable(void);
int through_provider(void) { return replaceable(); }
C
compile client <<'C'
extern int through_provider(void);
int replaceable(void) { return 73; }
int main(void) { return through_provider(); }
C
for kind in weak strong; do
    if [ "$kind" = weak ]; then attr='__attribute__((weak))'; else attr=''; fi
    printf '%s int replaceable(void) { return 41; }\n' "$attr" | compile definition
    link -dylib -install_name @executable_path/libProvider.dylib -o "$provider" \
        "$scratch/definition.o" "$scratch/caller.o" "$system"
    if [ "$kind" = strong ]; then
        # The existing client still advertises its override in a weak-bind table.
        "$objdump" --macho --weak-bind "$scratch/Client" >"$scratch/client-table"
        grep -E '^ +strong +_replaceable$' "$scratch/client-table"
        run_client 1 'Client: weak-definition coalescing (dyld-info weak binds) is unsupported'
    fi
    link -e _main -export_dynamic -o "$scratch/Client" "$scratch/client.o" "$provider" "$system"
    if [ "$kind" = weak ]; then
        "$objdump" --macho --weak-bind "$provider" >"$scratch/weak-table"
        grep -E '^__DATA +__la_symbol_ptr +0x[[:xdigit:]]+ +pointer +0 +_replaceable$' "$scratch/weak-table"
        slot=$(awk '$NF == "_replaceable" {print $3}' "$scratch/weak-table")
        "$objdump" --macho --rebase "$provider" >"$scratch/rebase-table"
        awk -v slot="$slot" '
            $1 == "__DATA" && $2 == "__la_symbol_ptr" && $3 == slot && $4 == "pointer" {
                print; found = 1
            }
            END { exit !found }
        ' "$scratch/rebase-table"
        run_client 1 'libProvider.dylib: weak-definition coalescing (dyld-info weak binds) is unsupported'
    else
        run_client 41 'guest main returned 41'
    fi
done
