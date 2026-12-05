#!/usr/bin/env python3
"""List an application's imports that the host images do not provide.

Reads `macho-inspect --fixups` for each Mach-O image and compares every bind
against the text stubs written by `objc-fixture-test --stubs DIRECTORY`.
Nothing is executed from the inspected images.
"""

import argparse
import collections
from pathlib import Path
import re
import subprocess
import sys


def stub_exports(directory):
    exports = {}
    for stub in Path(directory).glob("*.tbd"):
        text = stub.read_text()
        install_name = re.search(r"install-name:\s*'?([^'\n]+)", text).group(1).strip()
        names = set()
        for kind, body in re.findall(r"(symbols|objc-classes):\s*\[(.*?)\]", text, re.S):
            for quoted, bare in re.findall(r"'([^']*)'|([^\s,']+)", body):
                name = quoted or bare
                if kind == "objc-classes":
                    names.update({"_OBJC_CLASS_$_" + name, "_OBJC_METACLASS_$_" + name})
                else:
                    names.add(name)
        exports[install_name] = names
    return exports


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inspector", help="path to macho-inspect")
    parser.add_argument("stubs", help="directory of .tbd files for the host images")
    parser.add_argument("images", nargs="+", help="Mach-O executables and libraries")
    args = parser.parse_args()

    exports = stub_exports(args.stubs)
    if not exports:
        sys.exit(f"no .tbd files in {args.stubs}")
    missing = collections.defaultdict(set)
    for image in args.images:
        report = subprocess.run([args.inspector, "--fixups", image], check=True,
                                capture_output=True, text=True).stdout
        loads = re.findall(r"^\s*(?:weak )?load: (\S+)", report, re.M)
        for ordinal, weak, symbol in re.findall(
                r"^\s*bind \S+ ordinal (-?\d+) (weak )?(\S+) addend", report, re.M):
            index = int(ordinal)
            if not 1 <= index <= len(loads) or loads[index - 1].startswith("@"):
                continue
            provider = loads[index - 1]
            if provider in exports and symbol in exports[provider]:
                continue
            kind = "weak" if weak else "strong"
            state = "" if provider in exports else " (no host image)"
            missing[(Path(provider).name + state, Path(image).name, kind)].add(symbol)

    strong = 0
    for (provider, image, kind), symbols in sorted(missing.items()):
        strong += len(symbols) if kind == "strong" else 0
        print(f"{provider} <- {image} [{kind}] {len(symbols)}: {' '.join(sorted(symbols))}")
    print(f"missing strong imports: {strong}")


if __name__ == "__main__":
    main()
