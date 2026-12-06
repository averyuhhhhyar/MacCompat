#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

if [ -z "${DISPLAY:-}" ]; then
    echo "The application icon fixture needs an X11 display"
    exit 77
fi
launcher=$1
stub_writer=$2
clang=$3
linker=$4
python=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME="$scratch/home"
contents="$scratch/Icon.app/Contents"

mkdir -p "$scratch/stubs" "$contents/MacOS" "$contents/Resources"
"$stub_writer" --stubs "$scratch/stubs"
"$python" -B - "$fixtures" "$contents" <<'PY'
from pathlib import Path
import plistlib
import sys

sys.path.insert(0, sys.argv[1])
from imageio_fixture_data import icns_record, png

contents = Path(sys.argv[2])
resources = contents / "Resources"
metadata = {"CFBundleExecutable": "Icon", "CFBundleIdentifier": "com.maccompat.icon-fixture",
            "CFBundlePackageType": "APPL", "CFBundleIconFile": "BundleIcon"}
(contents / "legacy.plist").write_bytes(plistlib.dumps(metadata))
metadata["CFBundleIconFile"] = "Other.icns"
(contents / "modern.plist").write_bytes(plistlib.dumps(metadata, fmt=plistlib.FMT_BINARY))

# Each channel has two 128-pixel ICNS runs, followed by a separate opaque mask.
planes = b"".join(bytes([253, channel]) * 2 for channel in (255, 0, 0))
legacy = icns_record(b"is32", planes) + icns_record(b"s8mk", b"\xff" * 256)
(resources / "BundleIcon.icns").write_bytes(icns_record(b"icns", legacy))
(resources / "Other.icns").write_bytes(icns_record(b"icns", icns_record(b"icp4", png(16, b"\0\xff\0"))))
(resources / "Replacement.png").write_bytes(png(16, b"\0\0\xff"))
PY
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_application_icon.m" -o "$scratch/icon.o"
for fixups in -fixup_chains -no_fixup_chains; do
    guest="$contents/MacOS/Icon"
    "$linker" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" \
        -o "$guest" "$scratch/icon.o" "$scratch/stubs/AppKit.tbd" \
        "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    cp "$contents/legacy.plist" "$contents/Info.plist"
    "$launcher" "$guest" red "$contents/Resources/Replacement.png"
    cp "$contents/modern.plist" "$contents/Info.plist"
    "$launcher" "$guest" green "$contents/Resources/Replacement.png"
    mv "$contents/Resources/Other.icns" "$scratch/valid.icns"
    "$launcher" "$guest" missing
    printf 'icns\000\000\000\020icp4\000\000\000\000' >"$contents/Resources/Other.icns"
    "$launcher" "$guest" missing
    mv "$scratch/valid.icns" "$contents/Resources/Other.icns"
    echo "Application icon ($fixups): verified bundle pixels, named identity, replacement, missing and malformed resources"
done
