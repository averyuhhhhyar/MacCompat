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
objdump=$(command -v "$6")
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
scratch_path=$(CDPATH='' cd -- "$scratch" && pwd -P)
scratch=$scratch_path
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
link -dylib -install_name '@rpath/libA Plugin.dylib' -o "$scratch/plugin.dylib" "$scratch/launch_dep.o"
link -e _main -o "$images/PluginApp" "$scratch/launch_app.o" "$scratch/plugin.dylib" \
    "$stubs/libSystem.B.dylib.tbd"
"$objdump" --macho --bind --lazy-bind "$images/PluginApp" >"$scratch/plugin-tables"
grep -E 'libA Plugin +_launch_dep_order$' "$scratch/plugin-tables"
grep -E 'libA Plugin +_launch_next_sequence$' "$scratch/plugin-tables"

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
printf '#!/bin/sh\ncat "$(dirname "$0")/flags"\n' >"$fake/obj2yaml"
printf '#!/bin/sh\ncat "$(dirname "$0")/decoded"\n' >"$fake/inspect"
chmod +x "$fake/llvm-objdump" "$fake/obj2yaml" "$fake/inspect"

# Inspection-only copies of ld64's first lazy program. nm is identical for both,
# as are LLVM's two lazy rows. Only the symbol flag in the second write differs.
"$objdump" --macho --private-headers "$images/PluginApp" >"$scratch/plugin-headers"
"$python" - "$scratch" <<'PY'
import re
import sys
from pathlib import Path

root = Path(sys.argv[1])
image = (root / "images/PluginApp").read_bytes()
headers = (root / "plugin-headers").read_text()
offset, size = map(int, re.search(r"lazy_bind_off (\d+)\n +lazy_bind_size (\d+)", headers).groups())
table = image[offset : offset + size]
rows = (root / "plugin-tables").read_text().split("Lazy bind table:\n")[1].splitlines()
symbol = rows[1].split()[-1].encode()
end = b"\x40" + symbol + b"\0\x90\0"  # SET_SYMBOL(flags=0), DO_BIND, DONE
pos = table.index(end)
strong = table[:pos] + end
weak = table[:pos] + b"\x41" + end[1:]
# After DO_BIND the next pointer is eight bytes later. A change of symbol flags
# there doesn't change either strong write in the first slot.
other_slot = strong + strong[:-1] + b"\x41" + end[1:]
for name, writes in (("equal", weak + weak), ("mixed", weak + strong), ("other-slot", other_slot)):
    assert len(writes) <= size
    lazy = writes.ljust(size, b"\0")
    (root / name).write_bytes(image[:offset] + lazy + image[offset + size:])
PY
"$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" "$objdump" "$scratch/equal"
"$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" "$objdump" "$scratch/other-slot"
"$objdump" --macho --lazy-bind "$scratch/other-slot" | awk '
    $3 ~ /^0x/ {
        ++n
        if (n == 1) { slot = $3; symbol = $NF }
        if ($NF != symbol || (n == 2 && $3 != slot) || (n == 3 && $3 == slot)) bad = 1
    }
    END { exit !(n == 3 && !bad) }
'
"$inspector" --fixups "$scratch/equal" >"$fake/decoded"
llvm_companion() {
    "$python" - "$fixtures/../../scripts/compare-dyld-info.py" "$objdump" "$1" <<'PY'
import runpy
import sys

print(runpy.run_path(sys.argv[1])["llvm_companion"](sys.argv[2], sys.argv[3]))
PY
}
nm=$(llvm_companion llvm-nm)
mkdir "$scratch/thin-tools"
cat > "$scratch/thin-tools/obj2yaml" <<'SH'
#!/bin/sh
set -eu
test "$(od -An -tx1 -N4 "$1" | tr -d ' \n')" = cffaedfe
exec "$REAL_YAML" "$@"
SH
printf '#!/bin/sh\nexec "$REAL_OBJDUMP" "$@"\n' > "$scratch/thin-tools/llvm-objdump"
chmod +x "$scratch/thin-tools/obj2yaml" "$scratch/thin-tools/llvm-objdump"
"$python" - "$scratch" <<'PY'
from pathlib import Path
from struct import pack, unpack_from
import sys

root = Path(sys.argv[1])
intel = (root / "equal").read_bytes()
arm = pack("<8I", 0xfeedfacf, 0x0100000c, 0, 1, 0, 0, 0, 0)
offset = (4096 + len(intel) + 4095) & ~4095
header = pack(">II", 0xcafebabe, 2) + pack(">5I", *unpack_from("<II", intel, 4), 4096, len(intel), 12)
header += pack(">5I", 0x0100000c, 0, offset, len(arm), 12)
(root / "two-arch").write_bytes((header.ljust(4096, b"\0") + intel).ljust(offset, b"\0") + arm)
PY
REAL_OBJDUMP="$objdump" REAL_YAML="$(llvm_companion obj2yaml)" \
    "$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" \
    "$scratch/thin-tools/llvm-objdump" "$scratch/two-arch"
for image in equal mixed; do
    "$objdump" --macho --lazy-bind "$scratch/$image" | sed -n '/Lazy bind table:/,$p' >"$scratch/$image.rows"
    "$nm" --arch=x86_64 -m -u "$scratch/$image" >"$scratch/$image.nm"
done
cmp "$scratch/equal.rows" "$scratch/mixed.rows"
cmp "$scratch/equal.nm" "$scratch/mixed.nm"
test "$(grep -c ' 0x' "$scratch/equal.rows")" = 2
if "$python" "$fixtures/../../scripts/compare-dyld-info.py" "$fake/inspect" "$objdump" \
    "$scratch/mixed" >"$fake/log" 2>&1; then
    echo 'accepted repeated lazy writes with different weak-import flags' >&2
    exit 1
fi
grep 'conflicting binds at' "$fake/log"

cat >"$fake/flag-header" <<'TEXT'
--- !mach-o
FileHeader:
  cputype:         0x1000007
  cpusubtype:      0x3
LinkEditData:
  LazyBindOpcodes:
TEXT
cat >"$fake/headers" <<'TEXT'
Load command 0
      cmd LC_SEGMENT_64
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
      cmdsize 48
         name @rpath/libA Plugin.dylib (offset 24)
Load command 9
      cmd LC_SEGMENT_64
  segname __DATA
   vmaddr 0x0000000000002000
Section
  sectname __la_symbol_ptr
   segname __DATA
      addr 0x0000000000002000
      size 0x0000000000000010
      type S_LAZY_SYMBOL_POINTERS
TEXT
# repeated EXPECTED DECODED-LINE [SECOND-LAZY-WEAK-BIT]
repeated() {
    cp "$fake/flag-header" "$fake/flags"
    awk -v second="${3:-0}" '$1 == "L" {
        print "    - Opcode:          BIND_OPCODE_SET_SYMBOL_TRAILING_FLAGS_IMM"
        print "      Imm:             " (++n == 2 ? second : 0)
        print "      Symbol:          " $NF
        print "    - Opcode:          BIND_OPCODE_DO_BIND"
        print "      Imm:             0"
        print "      Symbol:          \047\047"
    }' "$fake/rows" >>"$fake/flags"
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
B __DATA __data 0x00001000 pointer 0 libA             _f
B __DATA __data 0x00001000 pointer 0 libA             _f
W __DATA __data 0x00001000 pointer 0 _f
W __DATA __data 0x00001000 pointer 0 _f
ROWS
repeated MATCH 'weak-bind 0x1000 ordinal -3 _f addend 0'
cat >"$fake/rows" <<'ROWS'
B __DATA __data 0x00001000 pointer 0 libA             _f
B __DATA __data 0x00001000 pointer 0 libB             _f
ROWS
repeated 'conflicting binds' 'bind 0x1000 ordinal 2 _f addend 0'
cat >"$fake/rows" <<'ROWS'
B __DATA __la_symbol_ptr 0x00002000 pointer 0 libA             _f
L __DATA __la_symbol_ptr 0x00002000 libA             _f
ROWS
repeated 'conflicting binds' 'bind 0x2000 ordinal 1 _f addend 0'
# LLVM prints the same name for both libTwin dependencies.
cat >"$fake/rows" <<'ROWS'
B __DATA __data 0x00001000 pointer 0 libTwin          _f
B __DATA __data 0x00001000 pointer 0 libTwin          _f
ROWS
repeated 'repeated bind' 'bind 0x1000 ordinal 3 _f addend 0'
# libB.1.dylib, Foo and Foo.Bar each have a name of their own. LLVM strips a version
# of one byte, which the two-byte letter after libFoo is not.
for provider in libB:2 Foo:5 Foo.Bar:6 libFoo.é:7 'libA Plugin:8'; do
    for copy in 1 2; do
        LC_ALL=C printf 'B __DATA __data 0x00001000 pointer 0 %-16s _f\n' "${provider%:*}"
    done >"$fake/rows"
    repeated MATCH "bind 0x1000 ordinal ${provider#*:} _f addend 0"
done
cat >"$fake/rows" <<'ROWS'
B __DATA __la_symbol_ptr 0x00002000 pointer 0 libA             _f
L __DATA __la_symbol_ptr 0x00002000 libA             _f
ROWS
# Outside a lazy symbol pointer section a lazy-table entry is an ordinary bind.
sed 's/0x00002000/0x00001000/' "$fake/rows" >"$fake/moved"
mv "$fake/moved" "$fake/rows"
repeated MATCH 'bind 0x1000 ordinal 1 _f addend 0'

# A lazy table row is eager in a misnamed, partially shared or foreign section.
cp "$fake/headers" "$fake/original"
for layout in misnamed shared foreign; do
    section=__la_symbol_ptr
    segment=__DATA
    cp "$fake/original" "$fake/headers"
    case $layout in
    misnamed)
        section=__got
        sed "s/sectname __la_symbol_ptr/sectname $section/" "$fake/original" >"$fake/headers" ;;
    shared)
        cat >>"$fake/headers" <<'TEXT'
Load command 10
      cmd LC_SEGMENT_64
  segname __OTHER
Section
  sectname __data
   segname __OTHER
      addr 0x000000000000200f
      size 0x0000000000000008
      type S_REGULAR
TEXT
        ;;
    foreign)
        segment=__OTHER ;;
    esac
    cat >"$fake/rows" <<ROWS
B $segment $section 0x00002000 pointer 0 libA             _f
L $segment $section 0x00002000 libA             _f
ROWS
    repeated MATCH 'bind 0x2000 ordinal 1 _f addend 0'
done
mv "$fake/original" "$fake/headers"

for table in B L; do
    type=
    [ "$table" = L ] || type='pointer 0 '
    cat >"$fake/rows" <<ROWS
$table __DATA __data 0x00001000 ${type}libA             _f
$table __DATA __data 0x00001000 ${type}libA Plugin      _f
ROWS
    repeated 'conflicting binds' 'bind 0x1000 ordinal 1 _f addend 0'
done

cat >"$fake/rows" <<'ROWS'
L __DATA __la_symbol_ptr 0x00002000 libA Plugin      _f
L __DATA __la_symbol_ptr 0x00002000 libA Plugin      _f
ROWS
repeated MATCH 'bind 0x2000 ordinal 8 _f addend 0'
repeated 'conflicting binds' 'bind 0x2000 ordinal 8 _f addend 0' 1

# A separate LLVM installation on PATH cannot supply a missing sibling.
mkdir "$fake/other"
mv "$fake/obj2yaml" "$fake/other"
if PATH="$fake:$fake/other:$PATH" "$python" "$fixtures/../../scripts/compare-dyld-info.py" \
    "$fake/inspect" llvm-objdump "$fake/image" >"$fake/log" 2>&1; then
    echo 'used obj2yaml from another LLVM installation' >&2
    exit 1
fi
grep -F "missing $fake/obj2yaml" "$fake/log"

mkdir "$fake/mixed-bin"
ln -s "$fake/llvm-objdump" "$fake/mixed-bin/llvm-objdump"
ln -s "$fake/other/obj2yaml" "$fake/mixed-bin/obj2yaml"
if (objdump="$fake/mixed-bin/llvm-objdump"; llvm_companion obj2yaml) > "$fake/log" 2>&1; then
    echo 'used a mismatched physical fallback companion' >&2
    exit 1
fi
grep -F 'is not a physical sibling' "$fake/log"
"$python" - "$fixtures/../../scripts/compare-dyld-info.py" <<'PY'
import runpy
import sys
bind_rows = runpy.run_path(sys.argv[1])["bind_rows"]
for separator in (" " * 14, "\t"):
    row = "Weak bind table:\n  strong" + separator
    for name in (" ", "   ", " name", "_normal"):
        if list(bind_rows(row + name + "\n")) != [("strong", name, None)]:
            sys.exit(f"changed the strong symbol {name!r}")
    try:
        list(bind_rows(row + "\n"))
    except SystemExit as error:
        if str(error) != "empty strong symbol in LLVM weak bind table":
            raise
    else:
        sys.exit("accepted a strong marker without a symbol")
PY

ORACLE_OBJDUMP=$objdump
ORACLE_YAML=$(llvm_companion obj2yaml)
ORACLE_NM=$nm
export ORACLE_OBJDUMP ORACLE_YAML ORACLE_NM
mkdir "$fake/alias" "$fake/llvm-21" "$fake/bin" "$fake/libexec"
cat >"$fake/libexec/llvm" <<'SH'
#!/bin/sh
if [ -n "${ORACLE_SDK_BIN:-}" ] && [ "${0%/*}" != "$ORACLE_SDK_BIN" ]; then
    echo "lost SDK launcher directory: $0" >&2
    exit 1
fi
case ${0##*/} in
    *llvm-objdump*) exec "$ORACLE_OBJDUMP" "$@" ;;
    *obj2yaml*) exec "$ORACLE_YAML" "$@" ;;
    *llvm-nm*) exec "$ORACLE_NM" "$@" ;;
    *) exit 1 ;;
esac
SH
chmod +x "$fake/libexec/llvm"
cp "$fake/libexec/llvm" "$fake/llvm-21/llvm-objdump-21"
ln -s ../libexec/llvm "$fake/llvm-21/obj2yaml-21"
ln -s ../llvm-21/llvm-objdump-21 "$fake/alias/llvm-objdump"
PATH="$fake/alias:$fake/other:$PATH" "$python" "$fixtures/../../scripts/compare-dyld-info.py" \
    "$inspector" llvm-objdump "$scratch/equal"

# A multicall distribution can instead expose all tool names in bin/ and
# keep only its shared executable in libexec/.
for tool in llvm-objdump obj2yaml llvm-nm; do
    ln -s ../libexec/llvm "$fake/bin/$tool"
done
objdump=llvm-objdump
test "$(PATH="$fake/bin:$PATH" llvm_companion llvm-nm)" = "$fake/bin/llvm-nm"
PATH="$fake/bin:$fake/other:$PATH" "$python" "$fixtures/../../scripts/compare-dyld-info.py" \
    "$inspector" llvm-objdump "$scratch/equal"
mkdir "$fake/work" "$fake/release"
ln -s ../release "$fake/work/current"
objdump=$fake/work/current/../bin/llvm-objdump
test "$(llvm_companion llvm-nm)" = "$fake/work/current/../bin/llvm-nm"
"$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" "$objdump" "$scratch/equal"

mkdir "$fake/sdk" "$fake/shared-tools"
ln -s ../shared-tools "$fake/sdk/bin"
for tool in llvm-objdump obj2yaml; do
    cp "$fake/libexec/llvm" "$fake/shared-tools/$tool"
done
ORACLE_SDK_BIN="$fake/sdk/bin" "$python" "$fixtures/../../scripts/compare-dyld-info.py" \
    "$inspector" "$fake/sdk/bin/llvm-objdump" "$scratch/equal"
relative_sdk=$("$python" -c 'import os, sys; print(os.path.relpath(sys.argv[1]))' "$fake/sdk/bin")
PATH="$relative_sdk:$PATH" ORACLE_SDK_BIN="$(pwd -P)/$relative_sdk" \
    "$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" llvm-objdump "$scratch/equal"

prefix=x86_64-linux-gnu
cp "$fake/libexec/llvm" "$fake/llvm-21/$prefix-llvm-objdump-21"
for tool in llvm-nm obj2yaml; do
    ln -s ../libexec/llvm "$fake/llvm-21/$prefix-$tool-21"
done
ln -s "../llvm-21/$prefix-llvm-objdump-21" "$fake/bin/llvm-objdump-21"
objdump=$fake/bin/llvm-objdump-21
test "$(llvm_companion llvm-nm)" = "$fake/llvm-21/$prefix-llvm-nm-21"
"$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" "$objdump" "$scratch/equal"

objdump=$fake/objdump-wrapper
cat >"$objdump" <<'SH'
#!/bin/sh
exec "$ORACLE_OBJDUMP" "$@"
SH
chmod +x "$objdump"
if llvm_companion llvm-nm >"$fake/log" 2>&1; then
    echo 'selected objdump itself as llvm-nm' >&2
    exit 1
fi
grep -F "cannot infer llvm-nm from $objdump" "$fake/log"
if "$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" "$objdump" "$scratch/equal" \
    >"$fake/log" 2>&1; then
    echo 'selected objdump itself as obj2yaml' >&2
    exit 1
fi
grep -F "cannot infer obj2yaml from $objdump" "$fake/log"
