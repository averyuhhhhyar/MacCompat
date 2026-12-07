#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare `macho-inspect --fixups` with LLVM's reading of an Intel image's
LC_DYLD_INFO rebase, bind, lazy-bind and weak-bind tables.

Usage: compare-dyld-info.py MACHO_INSPECT LLVM_OBJDUMP IMAGE

obj2yaml is taken from the same LLVM installation as llvm-objdump.
llvm-objdump prints no rebase targets, so only rebase locations are compared.
Its lazy-bind table prints no flags; the weak-import bit for each row comes
from the corresponding write in LLVM's decoded lazy stream.
For classic weak binds LLVM reports the slot, symbol and addend, but not the
weak-import bit. Strong-definition markers have names only and do not write slots.
LLVM lists every write of a slot. Following dyld's order (bind, lazy bind, then
weak bind), a repeated identical entry and a weak bind over a bind of the same
symbol and addend leave the later entry; any other repeat is reported. Entries
are identical only if they also name the same library and agree on being a lazy
bind of a lazy symbol pointer. LLVM prints a short library name that several
dependencies can share, so a repeat is also reported unless exactly one has it.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile


def run(*command):
    return subprocess.run(command, capture_output=True, text=True, check=True).stdout


def record_bind(binds, location, binding, path):
    if location in binds:
        sys.exit(f"{path}: duplicate bind at 0x{location:x}: {binds[location]} and {binding}")
    binds[location] = binding


SPECIAL_PROVIDERS = {"this-image", "main-executable", "flat-namespace", "weak"}
IMAGE_SUFFIXES = (b"_debug", b"_profile")


def llvm_library_name(text):
    """The name llvm-objdump prints for a dependency: LLVM 21.1.8's
    MachOObjectFile::guessLibraryShortName, or the whole name if that finds none.
    Like LLVM this works on bytes: a one-byte version follows the last-but-one dot."""
    name = text.encode(errors="surrogateescape")

    def before(character, end):
        return name.rfind(character, 0, end)

    def without_version(library):
        return library[:-2] if len(library) >= 3 and library[-2:-1] == b"." else library

    def printed(library):
        return library.decode(errors="surrogateescape") if library else text

    a = name.rfind(b"/")
    if a > 0:
        leaf = name[a + 1 :]
        underscore = leaf.rfind(b"_")
        if underscore != -1 and len(leaf) >= 2 and leaf[underscore:] in IMAGE_SUFFIXES:
            leaf = leaf[:underscore]

        def framework(slash):
            start = slash + 1
            return name[start : start + len(leaf) + 11] == leaf + b".framework/"

        b = before(b"/", a)
        if framework(b):
            return printed(leaf)
        c = before(b"/", b) if b != -1 else -1
        if c > 0 and name[c + 1 :].startswith(b"Versions/") and framework(before(b"/", c)):
            return printed(leaf)
    a = name.rfind(b".")
    if a <= 0 or name[a:] not in (b".dylib", b".qtx"):
        return text
    if name[a:] == b".qtx":
        return printed(without_version(name[before(b"/", a) + 1 : a]))
    if a >= 3 and name[a - 2 : a - 1] == b".":
        a -= 2
    b = before(b"/", a) + 1
    library = name[b:a]
    underscore = name.rfind(b"_")
    if underscore not in (-1, b) and name[underscore:a] in IMAGE_SUFFIXES:
        library = name[b:underscore]
    return printed(without_version(library))


def names_one_provider(provider, dependencies):
    matches = sum(llvm_library_name(dependency) == provider for dependency in dependencies)
    return matches == (0 if provider in SPECIAL_PROVIDERS else 1)


def lazy_pointer_ranges(headers):
    extents = []
    for command in re.split(r"^Load command \d+$", headers, flags=re.M):
        segment, *sections = command.split("\nSection\n")
        if not sections:
            continue
        owner = re.search(r"^ +segname (.+)$", segment, re.M)[1]
        for section in sections:
            fields = dict(re.findall(r"^ +(sectname|segname|addr|size|type) (.+)$", section, re.M))
            start, size = int(fields["addr"], 16), int(fields["size"], 16)
            end = start + size
            eligible = (
                fields["sectname"] == "__la_symbol_ptr"
                and fields["type"] == "S_LAZY_SYMBOL_POINTERS"
                and end < 1 << 64
            )
            if size:
                extents.append((start, end, owner, fields["segname"], eligible))

    extents.sort()
    ranges = []
    previous_end = 0
    for index, (start, end, owner, declared, eligible) in enumerate(extents):
        if eligible and previous_end <= start and (
            index + 1 == len(extents) or end <= extents[index + 1][0]
        ):
            ranges.append((start, end, owner, declared))
        previous_end = max(previous_end, end)
    return ranges


def lazy_pointer(ranges, segment, section, address, path):
    if section == "__la_symbol_ptr":
        for start, end, owner, declared in ranges:
            if start <= address and address + 8 <= end:
                if owner != declared:
                    sys.exit(f"{path}: inconsistent owning segment for __la_symbol_ptr at 0x{start:x}")
                return owner == segment
    return False


def llvm_launcher(objdump):
    executable = shutil.which(objdump)
    if executable is None:
        sys.exit(f"cannot find {objdump}")
    if os.path.isabs(executable):
        return executable
    return os.path.join(os.getcwd(), executable)


def llvm_companion(objdump, companion):
    executable = llvm_launcher(objdump)
    launcher_dir, launcher = os.path.split(executable)
    launcher_dir = launcher_dir or "."
    target_dir, target = os.path.split(os.path.realpath(executable))
    if target_dir == os.path.realpath(launcher_dir):
        target_dir = launcher_dir  # SDK wrappers can use their invocation path to find resources.
    if "llvm-objdump" not in target:
        target = launcher  # A multicall executable gets the tool name from its launcher.
    missing = []
    for directory, name in ((target_dir, target), (launcher_dir, launcher)):
        if "llvm-objdump" not in name:
            continue
        tool = os.path.join(directory, name.replace("llvm-objdump", companion, 1))
        if shutil.which(tool):
            if (directory != target_dir and
                    os.path.dirname(os.path.realpath(tool)) != os.path.realpath(target_dir)):
                sys.exit(f"{tool} is not a physical sibling of {executable}")
            return tool
        if tool not in missing:
            missing.append(tool)
    if missing:
        sys.exit(f"missing {' or '.join(missing)} for {objdump}")
    sys.exit(f"cannot infer {companion} from {objdump}")


def read_lazy_flags(tool, path):
    flags = []
    with subprocess.Popen([tool, path], stdout=subprocess.PIPE, text=True) as dump:
        intel = False
        lazy_indent = None
        weak = None
        for line in dump.stdout:
            field = line.lstrip(" ")
            indent = len(line) - len(field)
            if lazy_indent is not None and indent <= lazy_indent:
                lazy_indent = None
            if field.startswith("cputype:"):
                intel = int(field.split()[1], 0) == 0x1000007
            elif field.startswith("cpusubtype:"):
                intel = intel and (int(field.split()[1], 0) & 0xffffff) == 3
            elif field == "LazyBindOpcodes:\n" and intel:
                lazy_indent = indent
                weak = None
            if lazy_indent is None or not field.startswith("- Opcode:"):
                continue
            opcode = field.split()[-1]
            if opcode == "BIND_OPCODE_SET_SYMBOL_TRAILING_FLAGS_IMM":
                immediate = next(dump.stdout, "").split()
                if len(immediate) != 2 or immediate[0] != "Imm:":
                    sys.exit(f"{path}: missing LLVM lazy symbol flags")
                weak = bool(int(immediate[1], 0) & 1)
            elif opcode == "BIND_OPCODE_DO_BIND":
                # LLVM 21 accepts only DO_BIND for lazy writes. Its lazy table
                # emits one row per such record, in stream order.
                if weak is None:
                    sys.exit(f"{path}: LLVM lazy write without a symbol flag setting")
                flags.append(weak)
        if dump.wait():
            sys.exit(f"{path}: {tool} failed reading lazy symbol flags")
    return flags


def lazy_write_flags(objdump, path, headers):
    tool = llvm_companion(objdump, "obj2yaml")
    if not headers.startswith("Fat headers\n"):
        return read_lazy_flags(tool, path)
    # Use LLVM's universal header, independently of the inspector's slice selection.
    records = re.findall(r"^architecture x86_64\n((?:[ \t]+[^\n]*\n)+)", headers, re.M)
    if len(records) != 1:
        sys.exit(f"{path}: expected one LLVM x86_64 slice record")
    extent = re.search(r"^\s*offset (\d+)\n\s*size (\d+)$", records[0], re.M)
    if not extent:
        sys.exit(f"{path}: missing LLVM x86_64 slice extent")
    offset, size = map(int, extent.groups())
    with open(path, "rb") as image, tempfile.TemporaryDirectory() as scratch:
        if offset + size > os.fstat(image.fileno()).st_size:
            sys.exit(f"{path}: x86_64 slice outside input")
        image.seek(offset)
        target = os.path.join(scratch, "intel.macho")
        with open(target, "wb") as thin:
            while size:
                block = image.read(min(size, 1024 * 1024))
                if not block:
                    sys.exit(f"{path}: truncated x86_64 slice")
                thin.write(block)
                size -= len(block)
        return read_lazy_flags(tool, target)


def bind_rows(tables):
    table = None
    for line in tables.splitlines():
        if line in ("Rebase table:", "Bind table:", "Lazy bind table:", "Weak bind table:"):
            table = line.split()[0].lower()
        elif table == "weak" and (marker := re.fullmatch(r"\s+strong([ \t].*)", line)):
            # LLVM 21 pads "strong" to a fixed column; subsequent spaces belong to the name.
            field = marker[1]
            if field.startswith(" " * 14):
                symbol = field[14:]
            elif field.startswith("\t"):
                symbol = field[1:]
            else:
                symbol = field.lstrip()
            if not symbol:
                sys.exit("empty strong symbol in LLVM weak bind table")
            yield "strong", symbol, None
        else:
            fields = line.split()
            if len(fields) >= 4 and fields[2].startswith("0x"):
                yield table, line, int(fields[2], 16)


def record_write(binds, writes, location, binding, provider, lazy, path, dependencies):
    write = (binding, provider, lazy)
    previous = writes.get(location)
    replaces = (
        previous and binding[0] == "weak-bind" and previous[0][:3] == ("bind", *binding[1:])
    )
    if previous is not None and previous != write and not replaces:
        sys.exit(f"{path}: conflicting binds at 0x{location:x}: {previous} and {write}")
    if previous == write and provider and not names_one_provider(provider, dependencies):
        sys.exit(f"{path}: repeated bind at 0x{location:x} from ambiguous library {provider}")
    writes[location] = write
    binds[location] = binding


def decoded(inspect, path):
    result = subprocess.run([inspect, "--fixups", path], capture_output=True, text=True)
    if result.returncode:
        sys.exit(f"{path}: macho-inspect failed: {result.stderr.strip()}")
    rebases, binds, markers = set(), {}, []
    for line in result.stdout.splitlines():
        if match := re.match(r"\s+rebase 0x([0-9a-f]+) -> ", line):
            rebases.add(int(match[1], 16))
        elif match := re.fullmatch(
            r"\s+(bind|weak-bind) 0x([0-9a-f]+) ordinal (-?\d+) (weak )?(.+) addend (-?\d+)",
            line,
        ):
            kind, address, ordinal, weak, symbol, addend = match.groups()
            if kind == "weak-bind":
                if ordinal != "-3":
                    sys.exit(f"{path}: classic weak bind at 0x{address} has ordinal {ordinal}")
                binding = (kind, symbol, int(addend))
            else:
                binding = (kind, symbol, int(addend), bool(weak))
            record_bind(binds, int(address, 16), binding, path)
        elif match := re.fullmatch(r"\s+strong definition (.+)", line):
            markers.append(match[1])
    return rebases, binds, sorted(markers)


def reference(objdump, path):
    objdump = llvm_launcher(objdump)
    headers = run(objdump, "--macho", "--arch=x86_64", "--universal-headers", "--private-headers", path)
    base = int(re.search(r"segname __TEXT\n\s+vmaddr (0x[0-9a-f]+)", headers)[1], 16)
    tables = run(
        objdump, "--macho", "--arch=x86_64", "--rebase", "--bind", "--lazy-bind", "--weak-bind", path
    )
    lazy_sections = lazy_pointer_ranges(headers)
    dependencies = [
        name
        for command, name in re.findall(
            r"cmd (LC_\w+_DYLIB)\n\s+cmdsize \d+\n\s+name (.+) \(offset \d+\)", headers
        )
        if command != "LC_ID_DYLIB"
    ]
    providers = SPECIAL_PROVIDERS | {llvm_library_name(name) for name in dependencies}
    # LLVM left-justifies this column to at least 16 bytes, then adds one space.
    prefixes = {p: p + " " * (max(0, 16 - len(p.encode())) + 1) for p in providers}
    rows = list(bind_rows(tables))
    lazy_count = sum(table == "lazy" for table, _, _ in rows)
    flags = lazy_write_flags(objdump, path, headers) if lazy_count else []
    if len(flags) != lazy_count:
        sys.exit(f"{path}: LLVM listed {lazy_count} lazy rows but {len(flags)} flag records")
    lazy_flags = iter(flags)
    rebases, binds, writes, markers = set(), {}, {}, []
    for table, line, address in rows:
        if table == "strong":
            markers.append(line)
            continue
        fields = line.split()
        location = address - base
        if table == "rebase":
            rebases.add(location)
        elif table in ("bind", "lazy"):
            # Consume exactly the separator after the address/addend. Spaces
            # after that belong to LLVM's formatted library field.
            head = r"\S+\s+\S+\s+0x[0-9A-Fa-f]+ "
            if table == "bind":
                head += r"\S+\s+-?\d+ "
            tail = line[re.match(head, line).end():]
            matches = [p for p, prefix in prefixes.items() if tail.startswith(prefix)]
            if len(matches) != 1:
                sys.exit(f"{path}: cannot distinguish LLVM provider at 0x{location:x}: {tail}")
            provider = matches[0]
            symbol = tail[len(prefixes[provider]):]
            if table == "bind":
                weak = symbol.endswith(" (weak_import)")
                symbol = symbol.removesuffix(" (weak_import)")
                addend, lazy = int(fields[4]), False
            else:
                weak = next(lazy_flags)
                addend = 0
                lazy = lazy_pointer(lazy_sections, fields[0], fields[1], address, path)
            binding = ("bind", symbol, addend, weak)
            record_write(binds, writes, location, binding, provider, lazy, path, dependencies)
        elif table == "weak":
            # segment section address type addend symbol
            if fields[3] != "pointer":
                sys.exit(f"{path}: unsupported LLVM weak bind type {fields[3]} at {fields[2]}")
            symbol = line.split(maxsplit=5)[5]
            binding = ("weak-bind", symbol, int(fields[4]))
            record_write(binds, writes, location, binding, None, False, path, dependencies)
    return rebases, binds, sorted(markers)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    inspect, objdump, path = sys.argv[1:]
    rebases, binds, markers = decoded(inspect, path)
    expected_rebases, expected_binds, expected_markers = reference(objdump, path)
    # A pointer bind replaces only the rebase at the exact same image-relative address.
    replaced = expected_rebases & expected_binds.keys()
    remaining_rebases = expected_rebases - replaced
    matches = rebases == remaining_rebases and binds == expected_binds and markers == expected_markers
    weak_count = sum(binding[0] == "weak-bind" for binding in binds.values())
    print(
        f"{path}: {len(rebases)} rebases (+{len(replaced)} replaced) vs {len(expected_rebases)}, "
        f"{len(binds)} binds (including {weak_count} classic weak) vs {len(expected_binds)}, "
        f"{len(markers)} strong markers vs {len(expected_markers)}: "
        f"{'MATCH' if matches else 'MISMATCH'}"
    )
    if not matches:
        for location in sorted(rebases ^ remaining_rebases)[:8]:
            print(f"  rebase 0x{location:x} is in only one reading")
        for location in sorted(binds.keys() | expected_binds.keys()):
            if binds.get(location) != expected_binds.get(location):
                print(f"  bind 0x{location:x}: {binds.get(location)} vs {expected_binds.get(location)}")
        if markers != expected_markers:
            print(f"  strong markers: {markers} vs {expected_markers}")
    sys.exit(0 if matches else 1)


if __name__ == "__main__":
    main()
