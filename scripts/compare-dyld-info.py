#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare `macho-inspect --fixups` with LLVM's reading of an Intel image's
LC_DYLD_INFO rebase, bind and lazy-bind tables.

Usage: compare-dyld-info.py MACHO_INSPECT LLVM_OBJDUMP IMAGE

llvm-nm is taken from the same directory and version suffix as llvm-objdump.
llvm-objdump prints no rebase targets, so only rebase locations are compared.
Its lazy-bind table prints no flags; llvm-nm supplies the weak-import state.
"""
import os
import re
import subprocess
import sys


def run(*command):
    return subprocess.run(command, capture_output=True, text=True, check=True).stdout


def decoded(inspect, path):
    result = subprocess.run([inspect, "--fixups", path], capture_output=True, text=True)
    if result.returncode:
        sys.exit(f"{path}: macho-inspect failed: {result.stderr.strip()}")
    rebases, binds = set(), {}
    for line in result.stdout.splitlines():
        if match := re.match(r"\s+rebase 0x([0-9a-f]+) -> ", line):
            rebases.add(int(match[1], 16))
        elif match := re.match(
            r"\s+bind 0x([0-9a-f]+) ordinal -?\d+ (weak )?(\S+) addend (-?\d+)", line
        ):
            binds[int(match[1], 16)] = (match[3], int(match[4]), bool(match[2]))
    return rebases, binds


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
    tables = run(objdump, "--macho", "--arch=x86_64", "--rebase", "--bind", "--lazy-bind", path)
    table = None
    rebases, binds = set(), {}
    for line in tables.splitlines():
        if line.endswith("table:"):
            table = line.split()[0].lower()
            continue
        fields = line.split()
        if len(fields) < 4 or not fields[2].startswith("0x"):
            continue
        location = int(fields[2], 16) - base
        if table == "rebase":
            rebases.add(location)
        elif table == "bind":
            # segment section address type addend dylib symbol [(weak_import)]
            weak = fields[-1] == "(weak_import)"
            binds[location] = (fields[-2] if weak else fields[-1], int(fields[4]), weak)
        elif table == "lazy":
            # segment section address dylib symbol
            binds[location] = (fields[-1], 0, fields[-1] in weak_undefined)
    return rebases, binds


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    inspect, objdump, path = sys.argv[1:]
    rebases, binds = decoded(inspect, path)
    expected_rebases, expected_binds = reference(objdump, path)
    # MacCompat reports a lazy pointer as a bind, not as the rebase to its stub helper.
    lazy = expected_rebases & expected_binds.keys()
    matches = rebases == expected_rebases - lazy and binds == expected_binds
    print(
        f"{path}: {len(rebases)} rebases (+{len(lazy)} lazy pointers) vs "
        f"{len(expected_rebases)}, {len(binds)} binds vs {len(expected_binds)}: "
        f"{'MATCH' if matches else 'MISMATCH'}"
    )
    if not matches:
        for location in sorted(rebases ^ (expected_rebases - lazy))[:8]:
            print(f"  rebase 0x{location:x} is in only one reading")
        for location in sorted(binds.keys() | expected_binds.keys()):
            if binds.get(location) != expected_binds.get(location):
                print(f"  bind 0x{location:x}: {binds.get(location)} vs {expected_binds.get(location)}")
    sys.exit(0 if matches else 1)


if __name__ == "__main__":
    main()
