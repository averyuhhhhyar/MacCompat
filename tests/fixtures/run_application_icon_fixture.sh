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
metadata["CFBundleIconFile"] = "Mixed.icns"
(contents / "mixed.plist").write_bytes(plistlib.dumps(metadata))

# Each channel has two 128-pixel ICNS runs, followed by a separate opaque mask.
planes = b"".join(bytes([253, channel]) * 2 for channel in (255, 0, 0))
legacy = icns_record(b"is32", planes) + icns_record(b"s8mk", b"\xff" * 256)
(resources / "BundleIcon.icns").write_bytes(icns_record(b"icns", legacy))
png_16 = icns_record(b"icp4", png(16, b"\0\xff\0"))
(resources / "Other.icns").write_bytes(icns_record(b"icns", png_16))
raw_rgb = icns_record(b"is32", b"\xff\0\0" * 256)
(contents / "unsupported-rgb.icns").write_bytes(icns_record(b"icns", raw_rgb + png_16))
green = png(32, b"\0\xff\0")
cyan = png(32, b"\0\xff\xff")
mixed = icns_record(b"ic11", green) + legacy + icns_record(b"icp5", cyan)
(resources / "Mixed.icns").write_bytes(icns_record(b"icns", mixed))
(resources / "Replacement.png").write_bytes(png(16, b"\0\0\xff"))

outside = contents.parent.parent / "Outside"
outside.mkdir()
magenta = icns_record(b"icp4", png(16, b"\xff\0\xff"))
(outside / "Other.icns").write_bytes(icns_record(b"icns", magenta))
PY
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_application_icon.m" -o "$scratch/icon.o"
mkdir "$scratch/Icon.app/Metadata"
ln -s "$scratch" "$scratch/LaunchAlias"
for fixups in -fixup_chains -no_fixup_chains; do
    guest="$contents/MacOS/Icon"
    "$linker" -arch x86_64 -platform_version macos 13 13 -e _main "$fixups" \
        -o "$guest" "$scratch/icon.o" "$scratch/stubs/AppKit.tbd" \
        "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    cp "$contents/legacy.plist" "$contents/Info.plist"
    "$launcher" "$guest" red "$contents/Resources/Replacement.png" getter-first
    cp "$contents/mixed.plist" "$contents/Info.plist"
    "$launcher" "$guest" mixed "$contents/Resources/Replacement.png" getter-first
    cp "$contents/modern.plist" "$contents/Info.plist"
    "$launcher" "$guest" green "$contents/Resources/Replacement.png" name-first
    "$launcher" "$scratch/LaunchAlias/Icon.app/Contents/MacOS/Icon" green \
        "$contents/Resources/Replacement.png" getter-first
    mv "$contents/Info.plist" "$scratch/Icon.app/Metadata/Info.plist"
    ln -s ../Metadata/Info.plist "$contents/Info.plist"
    "$launcher" "$guest" green "$contents/Resources/Replacement.png" getter-first
    rm "$contents/Info.plist"
    cp "$scratch/Icon.app/Metadata/Info.plist" "$scratch/Outside/Info.plist"
    ln -s ../../Outside/Info.plist "$contents/Info.plist"
    "$launcher" "$guest" missing
    rm "$contents/Info.plist"
    mv "$scratch/Icon.app/Metadata/Info.plist" "$contents/Info.plist"
    mv "$contents/Resources" "$contents/IconResources"
    ln -s IconResources "$contents/Resources"
    "$launcher" "$guest" green "$contents/Resources/Replacement.png" getter-first
    rm "$contents/Resources"
    mv "$contents/IconResources" "$contents/Resources"

    mv "$contents/Resources/Other.icns" "$contents/Resources/LocalIcon.icns"
    ln -s "$contents/Resources/LocalIcon.icns" "$contents/Resources/Other.icns"
    "$launcher" "$guest" missing
    rm "$contents/Resources/Other.icns"
    mv "$contents/Resources/LocalIcon.icns" "$contents/Resources/Other.icns"

    mv "$contents/Resources" "$contents/IconResources"
    ln -s ../../Outside "$contents/Resources"
    "$launcher" "$guest" missing
    rm "$contents/Resources"
    mv "$contents/IconResources" "$contents/Resources"

    mv "$contents/Resources/Other.icns" "$scratch/valid.icns"
    "$launcher" "$guest" missing
    ln -s ../../../Outside/Other.icns "$contents/Resources/Other.icns"
    "$launcher" "$guest" missing
    rm "$contents/Resources/Other.icns"
    printf 'icns\000\000\000\020icp4\000\000\000\000' >"$contents/Resources/Other.icns"
    "$launcher" "$guest" missing
    printf 'icns\000\000\000\022is32\000\000\000\012\375\377' >"$contents/Resources/Other.icns"
    "$launcher" "$guest" missing
    printf 'icns\000\000\000\024ic08\000\000\000\014\377\117\377\121' >"$contents/Resources/Other.icns"
    "$launcher" "$guest" missing
    cp "$contents/unsupported-rgb.icns" "$contents/Resources/Other.icns"
    "$launcher" "$guest" green "$contents/Resources/Replacement.png" name-first
    mv "$scratch/valid.icns" "$contents/Resources/Other.icns"
    echo "Application icon ($fixups): verified both lookup orders, mixed scales, replacement, symlinks, and default fallback"
done
