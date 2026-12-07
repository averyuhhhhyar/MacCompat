#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Chained imports with the weak-lookup ordinal (-3) search every image marked
# MH_WEAK_DEFINES in load order, as dyld-1042.1's Loader::resolveSymbol does:
# the first definition wins unless a later one is not weak. A miss binds null
# for a weak import and otherwise fails the load.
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

compile() {
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -Wall -Wextra -Wpedantic \
        -Werror -c -x c - -o "$scratch/$1.o"
}
link() {
    "$linker" -arch x86_64 -platform_version macos 13 13 -fixup_chains "$@"
}
# link_dylib NAME OBJECT: every library is replaceable under the same install name.
link_dylib() {
    link -dylib -install_name "@executable_path/lib$1.dylib" -o "$scratch/lib$1.dylib" \
        "$scratch/$2.o" "$system"
}
link_client() {
    link -e _main -o "$scratch/Client" "$@" "$system"
}
fail() {
    echo "chained-weak-lookup: $1" >&2
    exit 1
}
# weak_lookup FILE SYMBOL WEAK_IMPORT: the image imports SYMBOL through ordinal -3.
weak_lookup() {
    "$objdump" --macho --chained-fixups "$scratch/$1" >"$scratch/imports"
    awk -v symbol="($2)" -v weak="$3" '
        $1 == "lib_ordinal" { ordinal = $3 }
        $1 == "weak_import" { flag = $3 }
        $1 == "name_offset" && $4 == symbol && ordinal == -3 && flag == weak { found = 1 }
        END { exit !found }
    ' "$scratch/imports" || fail "$1 has no weak-lookup import of $2 with weak_import $3"
}
weak_defines() {
    "$objdump" --macho --private-header "$scratch/$1" | grep -Eq ' WEAK_DEFINES( |$)'
}
run_client() {
    status=0
    "$launcher" "$scratch/Client" >"$scratch/log" 2>&1 || status=$?
    cat "$scratch/log"
    if [ "$status" -ne "$1" ] || ! grep -Fq "guest main returned $1" "$scratch/log"; then
        fail "$2: expected guest result $1, got launcher status $status"
    fi
}
refuses_load() {
    status=0
    "$launcher" "$scratch/Client" >"$scratch/log" 2>&1 || status=$?
    cat "$scratch/log"
    [ "$status" -eq 1 ] || fail "$2: expected a load failure, got launcher status $status"
    grep -Fq "missing coalesced definition $1" "$scratch/log" || fail "$2: no error names $1"
    ! grep -Fq "starting " "$scratch/log" || fail "$2: reached guest code"
}

# The executable and the library each define the function weakly and call it
# through their own weak-lookup import.
compile weak_library <<'C'
__attribute__((weak)) int shared_choice(void) { return 59; }
int through_library(void) { return shared_choice(); }
int (*library_address(void))(void) { return shared_choice; }
C
compile weak_client <<'C'
extern int through_library(void);
extern int (*library_address(void))(void);
__attribute__((weak)) int shared_choice(void) { return 41; }
int main(void)
{
    int chosen = shared_choice();
    return through_library() == chosen && library_address() == shared_choice ? chosen : 99;
}
C
link_dylib Library weak_library
link_client "$scratch/weak_client.o" "$scratch/libLibrary.dylib"
weak_lookup libLibrary.dylib _shared_choice 0
weak_lookup Client _shared_choice 0
weak_defines libLibrary.dylib || fail "the weak library is not marked MH_WEAK_DEFINES"
weak_defines Client || fail "the weak executable is not marked MH_WEAK_DEFINES"
run_client 41 'two weak definitions use the executable, which loads first'

# A later definition that is not weak replaces the executable's weak one. The
# unrelated weak function is what makes the linker mark this library.
compile strong_library <<'C'
int shared_choice(void) { return 73; }
__attribute__((weak)) int unrelated_choice(void) { return 0; }
int through_library(void) { return shared_choice(); }
int (*library_address(void))(void) { return shared_choice; }
C
link_dylib Library strong_library
weak_defines libLibrary.dylib || fail "the strong library is not marked MH_WEAK_DEFINES"
run_client 73 'a later strong definition overrides the weak executable'

# The same strong definition in a library without the mark is not searched.
compile unmarked_library <<'C'
int shared_choice(void) { return 73; }
int through_library(void) { return shared_choice(); }
int (*library_address(void))(void) { return 0; }
C
link_dylib Library unmarked_library
! weak_defines libLibrary.dylib || fail "the unmarked library is marked MH_WEAK_DEFINES"
compile unmarked_client <<'C'
extern int through_library(void);
__attribute__((weak)) int shared_choice(void) { return 41; }
int main(void) { return through_library() == 73 ? shared_choice() : 99; }
C
link_client "$scratch/unmarked_client.o" "$scratch/libLibrary.dylib"
weak_lookup Client _shared_choice 0
run_client 41 'an unmarked strong definition is not a candidate'

# Without its own definition the executable follows the load order of its libraries.
compile first <<'C'
__attribute__((weak)) int shared_choice(void) { return 59; }
int through_first(void) { return shared_choice(); }
C
compile second <<'C'
__attribute__((weak)) int shared_choice(void) { return 67; }
int through_second(void) { return shared_choice(); }
C
compile order <<'C'
extern int shared_choice(void);
extern int through_first(void);
extern int through_second(void);
int main(void)
{
    int chosen = shared_choice();
    return through_first() == chosen && through_second() == chosen ? chosen : 99;
}
C
link_dylib First first
link_dylib Second second
weak_lookup libFirst.dylib _shared_choice 0
weak_lookup libSecond.dylib _shared_choice 0
link_client "$scratch/order.o" "$scratch/libFirst.dylib" "$scratch/libSecond.dylib"
weak_lookup Client _shared_choice 0
! weak_defines Client || fail "the executable without a definition is marked MH_WEAK_DEFINES"
run_client 59 'libFirst loaded first'
link_client "$scratch/order.o" "$scratch/libSecond.dylib" "$scratch/libFirst.dylib"
run_client 67 'libSecond loaded first'

# A lookup that finds nothing binds null for a weak import and fails the load otherwise.
compile both <<'C'
__attribute__((weak)) int shared_choice(void) { return 59; }
__attribute__((weak)) int optional_choice(void) { return 60; }
C
compile required <<'C'
extern int shared_choice(void);
int main(void) { return shared_choice(); }
C
compile optional <<'C'
extern int optional_choice(void) __attribute__((weak_import));
int main(void) { return optional_choice ? optional_choice() : 7; }
C
compile neither <<'C'
int unrelated_choice(void) { return 0; }
C
compile unmarked <<'C'
int shared_choice(void) { return 73; }
int optional_choice(void) { return 74; }
C
for provider in both neither unmarked; do
    link_dylib Library "$provider"
    if [ "$provider" = both ]; then
        link -e _main -o "$scratch/Required" "$scratch/required.o" \
            "$scratch/libLibrary.dylib" "$system"
        link -e _main -o "$scratch/Optional" "$scratch/optional.o" \
            "$scratch/libLibrary.dylib" "$system"
        weak_lookup Required _shared_choice 0
        weak_lookup Optional _optional_choice 1
    else
        ! weak_defines libLibrary.dylib || fail "the $provider library is marked MH_WEAK_DEFINES"
    fi
    cp "$scratch/Required" "$scratch/Client"
    if [ "$provider" = both ]; then
        run_client 59 'required lookup with a weak provider'
    else
        refuses_load _shared_choice "required lookup with the $provider library"
    fi
    cp "$scratch/Optional" "$scratch/Client"
    if [ "$provider" = both ]; then
        run_client 60 'weak-import lookup with a weak provider'
    else
        run_client 7 "weak-import lookup with the $provider library"
    fi
done
