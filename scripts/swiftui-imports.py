#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Classify strong SwiftUI binds from the Intel MASwiftUtilities inspection."""

import re
import subprocess
import sys


def main():
    if len(sys.argv) != 2:
        sys.exit(f"usage: {sys.argv[0]} SWIFT-DEMANGLE < macho-inspect-fixups.txt")
    report = sys.stdin.read()
    loads = re.findall(r"^  (?:(?:(?:weak|upward|lazy) )?load|re-export): (.+?) \(current ",
                       report, re.M)
    provider = "/System/Library/Frameworks/SwiftUI.framework/Versions/A/SwiftUI"
    if loads.count(provider) != 1:
        sys.exit("expected one SwiftUI load command")
    ordinal = loads.index(provider) + 1
    sites = re.findall(rf"^  bind (0x[0-9a-f]+) ordinal {ordinal} (\S+) addend -?\d+$",
                       report, re.M)
    if not sites:
        sys.exit("no strong SwiftUI bind sites")
    symbols = sorted({symbol for _, symbol in sites})
    tree = subprocess.run([sys.argv[1], "--expand"], input="\n".join(symbols) + "\n",
                          check=True, text=True, capture_output=True).stdout
    roles = {}
    for node in tree.split("Demangling for ")[1:]:
        lines = node.splitlines()
        if len(lines) < 4 or lines[1] != "kind=Global" or not lines[2].startswith("  kind="):
            sys.exit(f"unexpected demangle tree for {lines[0]}")
        role = lines[2].removeprefix("  kind=")
        if role == "Static":
            if not lines[3].startswith("    kind="):
                sys.exit(f"missing static member kind for {lines[0]}")
            role += lines[3].removeprefix("    kind=")
        roles[lines[0]] = role
    if set(roles) != set(symbols):
        sys.exit("demangler did not classify every imported name")
    print("slot\tABI role\tMach-O symbol")
    for slot, symbol in sites:
        print(f"{slot}\t{roles[symbol]}\t{symbol}")


if __name__ == "__main__":
    main()
