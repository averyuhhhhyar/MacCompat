#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
unavailable=$2
clang=$3
linker=$4
cd -P "$5"
native_identity=$6
ulimit -c 0

compile() {
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror -x c -c - -o "$1.o"
}
link() {
    "$linker" -arch x86_64 -platform_version macos 13 13 -no_fixup_chains "$@"
}
compile facade <<'C'
extern long write(int, const void*, unsigned long);
long anchor(void) { return write(2, "", 0); }
C
compile consumer <<'C'
extern void* pthread_self(void);
extern long write(int, const void*, unsigned long);
__attribute__((constructor)) static void entered(void) { write(2, "fixture init\n", 13); }
int query(int call) { return call && !pthread_self(); }
C
compile client <<'C'
extern int query(int);
extern long write(int, const void*, unsigned long);
int main(int argc, char** argv) {
    (void)argv;
    write(2, "fixture entry\n", 14);
    return query(argc > 1);
}
C
# The consumer's strong lazy _pthread_self must name the facade, even when
# the real host exports it. Give the linker the two ordinal namespaces separately.
sed 's/^    symbols:.*/    symbols: [ dyld_stub_binder, _write ]/' system.tbd > write.tbd
sed -e 's|/usr/lib/libSystem.B.dylib|@loader_path/libFacade.dylib|' \
    -e 's/^    symbols:.*/    symbols: [ _pthread_self ]/' system.tbd > facade.tbd
link -dylib -install_name @loader_path/libConsumer.dylib -o libConsumer.dylib consumer.o \
    facade.tbd write.tbd
link -dylib -install_name @loader_path/libFacade.dylib -o libFacade.dylib facade.o \
    -reexport_library system.tbd
link -e _main -o Client client.o libConsumer.dylib write.tbd
check_refused() {
    status=0
    "$1" --defer-missing-lazy "$PWD/Client" call >log 2>&1 || status=$?
    cat log
    [ "$status" = 1 ]
    grep -Fq "libConsumer.dylib: _pthread_self from $PWD/libFacade.dylib requires host libSystem" log
    if grep -Eq '^fixture (init|entry)$' log; then exit 1; fi
}
if [ "$native_identity" = yes ]; then "$launcher" --defer-missing-lazy "$PWD/Client" call; else check_refused "$launcher"; fi
check_refused "$unavailable"

# Same ordinal, same mapped facade and same dependency, but now LC_LOAD_DYLIB.
link -dylib -install_name @loader_path/libFacade.dylib -o libFacade.dylib facade.o system.tbd
"$unavailable" --defer-missing-lazy "$PWD/Client" >log 2>&1
grep -Fxq 'fixture init' log
grep -Fxq 'fixture entry' log
status=0
"$unavailable" --defer-missing-lazy "$PWD/Client" call >log 2>&1 || status=$?
cat log
[ "$status" = 134 ]
awk '/^fixture init$/ {init=NR} /^fixture entry$/ {entry=NR}
     /missing symbol called: _pthread_self/ {called=NR}
     END {exit !(init && init < entry && entry < called)}' log
