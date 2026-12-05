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
export LOGIC_COMPAT_HOME=$scratch/home

mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
"$python" "$fixtures/imageio_fixture_data.py" create "$scratch"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_imageio_app.m" -o "$scratch/imageio.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/ImageIOFixture" "$scratch/imageio.o" "$scratch/stubs/ImageIO.tbd" \
        "$scratch/stubs/CoreServices.tbd" "$scratch/stubs/CoreFoundation.tbd" \
        "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    env -u DISPLAY "$launcher" "$scratch/ImageIOFixture" "$scratch/input.icns" \
        "$scratch/output.png" "$scratch/bad.icns"
    "$python" "$fixtures/imageio_fixture_data.py" verify "$scratch"
    echo "ImageIO ($fixups): selected the 32x32 frame and verified its PNG pixel data"

    if [ -n "${LOGIC_TEST_IMAGEIO_ICON:-}" ]; then
        env -u DISPLAY "$launcher" "$scratch/ImageIOFixture" "$LOGIC_TEST_IMAGEIO_ICON" \
            "$scratch/real.png" "$scratch/bad.icns" icon
        echo "ImageIO ($fixups): exported a 32x32 frame from the supplied icon"
    fi
done
