#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compares the decoded LC_DYLD_INFO fixups of freshly linked -no_fixup_chains
# images with LLVM's independent reading of the same tables: a three-dylib
# graph with data pointers across images, classic weak definitions, a C executable
# with lazy stubs, and the Objective-C and AppKit programs with their metadata.
set -eu
inspector=$1
stub_writer=$2
clang=$3
linker=$4
python=$5
objdump=$6
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
images=$scratch/images
stubs=$scratch/stubs
mkdir "$images" "$stubs"
"$stub_writer" --stubs "$stubs"

compile() {
    "$clang" -target x86_64-apple-macos13 -O1 -fno-stack-protector \
        -Wall -Wextra -Wpedantic -Werror "$@"
}
link() {
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -no_fixup_chains "$@"
}

for image in tail middle root; do
    compile -DMACCOMPAT_GRAPH_INITIALIZERS -c "$fixtures/macho_graph_$image.c" -o "$scratch/$image.o"
done
link -dylib -install_name @rpath/graph_tail.dylib -o "$images/graph_tail.dylib" "$scratch/tail.o"
link -dylib -install_name @rpath/graph_middle.dylib -o "$images/graph_middle.dylib" \
    "$scratch/middle.o" "$images/graph_tail.dylib"
link -dylib -install_name @rpath/graph_root.dylib -o "$images/graph_root.dylib" \
    "$scratch/root.o" "$images/graph_tail.dylib" "$images/graph_middle.dylib"

compile -x c -c - -o "$scratch/weak.o" <<'C'
__attribute__((weak)) char replaceable[8] = {1};
char *local_pointer = replaceable + 3;
char **ordinary_rebase = &local_pointer;
C
weak=$images/weak.dylib
link -dylib -install_name @rpath/weak.dylib -o "$weak" "$scratch/weak.o"
compile -x c -c - -o "$scratch/override.o" <<'C'
char replaceable[8] = {2};
C
link -dylib -install_name @rpath/override.dylib -o "$images/override.dylib" \
    "$scratch/override.o" "$weak"
"$objdump" --macho --weak-bind "$weak" | grep -E 'pointer +3 +_replaceable$'
"$objdump" --macho --weak-bind "$images/override.dylib" | grep -E '^ +strong +_replaceable$'

# A direct import gets both an ordinary and a weak pointer bind in the same slot;
# the weak bind is the one reported.
compile -x c -c - -o "$scratch/direct.o" <<'C'
extern char replaceable[];
char *external_pointer = replaceable + 3;
C
direct=$images/direct.dylib
link -dylib -install_name @rpath/direct.dylib -o "$direct" "$scratch/direct.o" "$weak"
"$objdump" --macho --bind --weak-bind "$direct" >"$scratch/direct-tables"
awk '
    /^Bind table:/ { table = "ordinary" }
    /^Weak bind table:/ { table = "weak" }
    $4 == "pointer" && $5 == 3 && $NF == "_replaceable" { slot[table] = $3 }
    END { exit !(slot["ordinary"] != "" && slot["ordinary"] == slot["weak"]) }
' "$scratch/direct-tables"
"$inspector" --fixups "$direct" >"$scratch/direct-log"
grep -E '^ +weak-bind 0x[0-9a-f]+ ordinal -3 _replaceable addend 3$' "$scratch/direct-log"
if grep -E '^ +bind .*_replaceable' "$scratch/direct-log"; then
    echo 'reported the ordinary bind that the weak bind replaces' >&2
    exit 1
fi

for source in dep app; do
    compile -c "$fixtures/macho_launch_$source.c" -o "$scratch/launch_$source.o"
done
link -dylib -install_name @executable_path/libdep.dylib -o "$images/libdep.dylib" \
    "$scratch/launch_dep.o"
link -e _main -o "$images/LaunchApp" "$scratch/launch_app.o" "$images/libdep.dylib" \
    "$stubs/libSystem.B.dylib.tbd"

compile -fobjc-arc -c "$fixtures/macho_objc_darwin_app.m" -o "$scratch/objc.o"
compile -fno-objc-arc -c "$fixtures/macho_objc_return_mrc.m" -o "$scratch/return.o"
link -e _main -no_objc_relative_method_lists -o "$images/ObjcApp" "$scratch/objc.o" \
    "$scratch/return.o" "$stubs/libobjc.A.dylib.tbd" "$stubs/libSystem.B.dylib.tbd" \
    "$stubs/Foundation.tbd" "$stubs/CoreFoundation.tbd"
# A build without AppKit has no stubs for it.
if [ -e "$stubs/AppKit.tbd" ]; then
    compile -fobjc-arc -c "$fixtures/macho_appkit_window_app.m" -o "$scratch/window.o"
    link -e _main -o "$images/WindowApp" "$scratch/window.o" "$stubs/libobjc.A.dylib.tbd" \
        "$stubs/libSystem.B.dylib.tbd" "$stubs/Foundation.tbd" "$stubs/AppKit.tbd" \
        "$stubs/CoreGraphics.tbd" "$stubs/QuartzCore.tbd"
fi

"$inspector" "$images/ObjcApp" | grep 'Dyld info: rebase'
for image in "$images"/*; do
    "$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" "$objdump" "$image"
done

# The comparison itself must not hide a repeated slot that the decoder has to reject.
# Canned tables stand in for LLVM, and a canned listing for a decoder that accepted them.
fake=$scratch/fake
mkdir "$fake"
cat >"$fake/llvm-objdump" <<'SH'
#!/bin/sh
case " $* " in
*" --private-headers "*) cat "$(dirname "$0")/headers" ;;
*) cat "$(dirname "$0")/tables" ;;
esac
SH
printf '#!/bin/sh\n' >"$fake/llvm-nm"
printf '#!/bin/sh\ncat "$(dirname "$0")/decoded"\n' >"$fake/inspect"
chmod +x "$fake/llvm-objdump" "$fake/llvm-nm" "$fake/inspect"
cat >"$fake/headers" <<'TEXT'
  segname __TEXT
   vmaddr 0x0000000000000000
          cmd LC_LOAD_DYLIB
      cmdsize 48
         name @rpath/libA.dylib (offset 24)
          cmd LC_LOAD_DYLIB
      cmdsize 48
         name @rpath/libB.1.dylib (offset 24)
          cmd LC_LOAD_DYLIB
      cmdsize 56
         name @rpath/first/libTwin.dylib (offset 24)
          cmd LC_LOAD_WEAK_DYLIB
      cmdsize 56
         name @rpath/second/libTwin_debug.dylib (offset 24)
          cmd LC_LOAD_DYLIB
      cmdsize 64
         name /Library/Frameworks/Foo.framework/Foo (offset 24)
          cmd LC_LOAD_DYLIB
      cmdsize 80
         name /Library/Frameworks/Foo.Bar.framework/Versions/A/Foo.Bar (offset 24)
          cmd LC_LOAD_DYLIB
      cmdsize 48
         name @rpath/libFoo.é.dylib (offset 24)
          cmd LC_LOAD_DYLIB
      cmdsize 56
         name @loader_path/libFoo  Bar.dylib (offset 24)
Load command 9
      cmd LC_SEGMENT_64
  segname __DATA
Section
  sectname __la_symbol_ptr
   segname __DATA
      addr 0x0000000000002000
      size 0x0000000000000008
      type S_LAZY_SYMBOL_POINTERS
TEXT
# repeated EXPECTED DECODED-LINE: compares the B, L and W table rows in $fake/rows.
repeated() {
    {
        echo 'Bind table:'
        sed -n 's/^B //p' "$fake/rows"
        echo 'Lazy bind table:'
        sed -n 's/^L //p' "$fake/rows"
        echo 'Weak bind table:'
        sed -n 's/^W //p' "$fake/rows"
    } >"$fake/tables"
    echo "  $2" >"$fake/decoded"
    outcome=MATCH
    "$python" "$fixtures/../../scripts/compare-dyld-info.py" "$fake/inspect" "$fake/llvm-objdump" \
        "$fake/image" >"$fake/log" 2>&1 ||
        outcome=$(sed -n -E 's/.*: (conflicting binds|repeated bind) at .*/\1/p' "$fake/log")
    cat "$fake/log"
    if [ "$outcome" != "$1" ]; then
        echo "comparison of a repeated slot: expected $1" >&2
        exit 1
    fi
}
cat >"$fake/rows" <<'ROWS'
B __DATA __data 0x00001000 pointer 0 libA _f
B __DATA __data 0x00001000 pointer 0 libA _f
W __DATA __data 0x00001000 pointer 0 _f
W __DATA __data 0x00001000 pointer 0 _f
ROWS
repeated MATCH 'weak-bind 0x1000 ordinal -3 _f addend 0'
cat >"$fake/rows" <<'ROWS'
B __DATA __data 0x00001000 pointer 0 libA _f
B __DATA __data 0x00001000 pointer 0 libB _f
ROWS
repeated 'conflicting binds' 'bind 0x1000 ordinal 2 _f addend 0'
cat >"$fake/rows" <<'ROWS'
B __DATA __la_symbol_ptr 0x00002000 pointer 0 libA _f
L __DATA __la_symbol_ptr 0x00002000 libA _f
ROWS
repeated 'conflicting binds' 'bind 0x2000 ordinal 1 _f addend 0'
# LLVM prints the same name for both libTwin dependencies.
cat >"$fake/rows" <<'ROWS'
B __DATA __data 0x00001000 pointer 0 libTwin _f
B __DATA __data 0x00001000 pointer 0 libTwin _f
ROWS
repeated 'repeated bind' 'bind 0x1000 ordinal 3 _f addend 0'
# libB.1.dylib, Foo and Foo.Bar each have a name of their own. LLVM strips a version
# of one byte, which the two-byte letter after libFoo is not.
for provider in libB:2 Foo:5 Foo.Bar:6 libFoo.é:7; do
    sed "s/ [^ ]* _f\$/ ${provider%:*} _f/" "$fake/rows" >"$fake/moved"
    mv "$fake/moved" "$fake/rows"
    repeated MATCH "bind 0x1000 ordinal ${provider#*:} _f addend 0"
done
cat >"$fake/rows" <<'ROWS'
B __DATA __la_symbol_ptr 0x00002000 pointer 0 libA _f
L __DATA __la_symbol_ptr 0x00002000 libA _f
ROWS
# Outside a lazy symbol pointer section a lazy-table entry is an ordinary bind.
sed 's/0x00002000/0x00001000/' "$fake/rows" >"$fake/moved"
mv "$fake/moved" "$fake/rows"
repeated MATCH 'bind 0x1000 ordinal 1 _f addend 0'

# Both tables retain the full short name, including its internal whitespace.
sed 's/libA/libFoo  Bar/g' "$fake/rows" >"$fake/moved"
mv "$fake/moved" "$fake/rows"
repeated MATCH 'bind 0x1000 ordinal 8 _f addend 0'
cat >>"$fake/headers" <<'TEXT'
Load command 10
          cmd LC_LOAD_DYLIB
      cmdsize 56
         name @rpath/libFoo  Bar.1.dylib (offset 24)
TEXT
repeated 'repeated bind' 'bind 0x1000 ordinal 8 _f addend 0'

cat >"$fake/rows" <<'ROWS'
B __DATA __la_symbol_ptr 0x00002000 pointer 0 libA _f
L __DATA __la_symbol_ptr 0x00002000 libA _f
ROWS
for replacement in 's/sectname __la_symbol_ptr/sectname __objc_classrefs/' 's/^  segname __DATA/  segname __TEXT/'; do
    cp "$fake/headers" "$fake/original"
    sed "$replacement" "$fake/original" >"$fake/headers"
    repeated MATCH 'bind 0x2000 ordinal 1 _f addend 0'
    mv "$fake/original" "$fake/headers"
done
cat >>"$fake/headers" <<'TEXT'
Load command 11
      cmd LC_SEGMENT_64
  segname __DATA_CONST
Section
  sectname __got
   segname __DATA_CONST
      addr 0x0000000000002007
      size 0x0000000000000008
      type S_NON_LAZY_SYMBOL_POINTERS
TEXT
repeated MATCH 'bind 0x2000 ordinal 1 _f addend 0'
