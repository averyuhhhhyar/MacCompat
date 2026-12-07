#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare `macho-inspect --fixups` with LLVM's reading of an Intel image's
LC_DYLD_INFO rebase, bind, lazy-bind and weak-bind tables.

Usage: compare-dyld-info.py MACHO_INSPECT LLVM_OBJDUMP IMAGE

llvm-nm is taken from the same directory and version suffix as llvm-objdump.
llvm-objdump prints no rebase targets, so only rebase locations are compared.
Its lazy-bind table prints no flags; llvm-nm supplies the weak-import state.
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
import subprocess
import sys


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


def lazy_pointer_sections(headers):
    extents = []
    for command in re.split(r"^Load command \d+\n", headers, flags=re.MULTILINE):
        segment, *sections = command.split("\nSection\n")
        if not sections:
            continue
        owner = re.search(r"^\s*segname (.+)$", segment, re.MULTILINE)[1]
        for section in sections:
            fields = dict(re.findall(r"^\s*(sectname|addr|size|type) (.*)$", section, re.MULTILINE))
            start, size = int(fields["addr"], 16), int(fields["size"], 16)
            if size:
                end = start + size
                lazy = fields["sectname"] == "__la_symbol_ptr" and fields["type"] == "S_LAZY_SYMBOL_POINTERS"
                extents.append((start, end, owner, lazy and end < 1 << 64))

    extents.sort()
    previous_end = 0
    for index, (start, end, owner, lazy) in enumerate(extents):
        if lazy and previous_end <= start and (index + 1 == len(extents) or end <= extents[index + 1][0]):
            yield owner, start, end
        previous_end = max(previous_end, end)


def reference(objdump, path):
    directory, name = os.path.split(objdump)
    nm = os.path.join(directory, name.replace("objdump", "nm"))
    headers = run(objdump, "--macho", "--arch=x86_64", "--private-headers", path)
    base = int(re.search(r"segname __TEXT\n\s+vmaddr (0x[0-9a-f]+)", headers)[1], 16)
    weak_undefined = {
        line.split()[3]
        for line in run(nm, "--arch=x86_64", "-m", "-u", path).splitlines()
        if "(undefined) weak external" in line
    }
    tables = run(
        objdump, "--macho", "--arch=x86_64", "--rebase", "--bind", "--lazy-bind", "--weak-bind", path
    )
    lazy_sections = list(lazy_pointer_sections(headers))
    dependencies = [
        name
        for command, name in re.findall(
            r"cmd (LC_\w+_DYLIB)\n\s+cmdsize \d+\n\s+name (.+) \(offset \d+\)", headers
        )
        if command != "LC_ID_DYLIB"
    ]
    table = None
    rebases, binds, writes, markers = set(), {}, {}, []
    for line in tables.splitlines():
        if line in ("Rebase table:", "Bind table:", "Lazy bind table:", "Weak bind table:"):
            table = line.split()[0].lower()
            continue
        if table == "weak" and (marker := re.fullmatch(r"\s+strong\s+(.+)", line)):
            markers.append(marker[1])
            continue
        fields = line.split()
        if len(fields) < 4 or not fields[2].startswith("0x"):
            continue
        address = int(fields[2], 16)
        location = address - base
        if table == "rebase":
            rebases.add(location)
        elif table == "bind":
            # segment section address type addend dylib symbol [(weak_import)]
            weak = fields[-1] == "(weak_import)"
            tail = line.split(maxsplit=5)[5].removesuffix(" (weak_import)")
            provider, symbol = tail.rsplit(maxsplit=1)
            binding = ("bind", symbol, int(fields[4]), weak)
            record_write(binds, writes, location, binding, provider, False, path, dependencies)
        elif table == "lazy":
            # segment section address dylib symbol
            provider, symbol = line.split(maxsplit=3)[3].rsplit(maxsplit=1)
            lazy = any(
                owner == fields[0] and start <= address and address + 8 <= end
                for owner, start, end in lazy_sections
            )
            binding = ("bind", symbol, 0, symbol in weak_undefined)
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
