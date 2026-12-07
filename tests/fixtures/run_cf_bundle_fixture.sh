#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
stub_writer=$2
clang=$3
linker=$4
python=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
unset DISPLAY GNUSTEP_HOME
export LOGIC_COMPAT_HOME="$scratch/home"

mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_cf_bundle_info.m" -o "$scratch/bundle.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/BundleInfo" "$scratch/bundle.o" "$scratch/stubs/CoreFoundation.tbd" \
        "$scratch/stubs/Foundation.tbd" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    root="$scratch/bundle fixtures$fixups"
    "$python" - "$root" <<'PY'
import os
from pathlib import Path
import plistlib
import sys

root = Path(sys.argv[1])

def plist(path, value, fmt=plistlib.FMT_XML):
    target = root / path
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open("wb") as stream:
        plistlib.dump(value, stream, fmt=fmt)

plist("Example.app/Info.plist", {"CFBundleVersion": "wrong layout"})
plist("Example.app/Contents/Info.plist",
      {"CFBundleExecutable": "Test Binary", "CFBundleVersion": "first", "Nested": ["café & strings"]})
plist("Replacement.app/Contents/Info.plist",
      {"CFBundleVersion": "replacement", "Nested": [True, 42]}, plistlib.FMT_BINARY)
flat = root / "Flat.bundle/Info.plist"
plist(flat, {"CFBundleVersion": "flat"})
flat.write_bytes(b"\xef\xbb\xbf" + flat.read_bytes())
plist("Platform.bundle/Info.plist", {"CFBundleVersion": "generic"})
override = root / "Platform.bundle/Info-macos.plist"
override.write_bytes(b'<plist><dict><key>CFBundleVersion</key><string>macos</string></dict></plist>')
plist("Example.framework/Contents/Info.plist", {"CFBundleVersion": "wrong layout"})
plist("Example.framework/Versions/A/Resources/Info.plist", {"CFBundleVersion": "resources"})
(root / "Example.framework/Resources").symlink_to("Versions/A/Resources")
plist("Array.bundle/Info.plist", ["not a dictionary"])
for bundle in ["Empty", "Malformed", "Truncated", "NonApple", "Oversized", "Pipe"]:
    (root / f"{bundle}.bundle").mkdir()
(root / "Malformed.bundle/Info.plist").write_bytes(b"<?xml version='1.0'?><plist><dict><key>")
(root / "Truncated.bundle/Info.plist").write_bytes(b"bplist00")
(root / "NonApple.bundle/Info.plist").write_text("{ CFBundleVersion = old; }")
with (root / "Oversized.bundle/Info.plist").open("wb") as stream:
    stream.truncate(256 * 1024 + 1)
os.mkfifo(root / "Pipe.bundle/Info.plist")
PY
    "$launcher" "$scratch/BundleInfo" "$root"
    echo "CFBundle ($fixups): fresh XML/binary snapshots, owned results and failure cases verified"
done
