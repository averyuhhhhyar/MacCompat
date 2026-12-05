#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
stub_writer=$2
clang=$3
linker=$4
python=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
# GNUstep's worker uses a Unix-domain socket below TMPDIR.
scratch=$(mktemp -d /tmp/maccompat-urlsession.XXXXXX)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home TMPDIR=$scratch/tmp

mkdir "$scratch/stubs" "$TMPDIR"
"$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_urlsession_app.m" -o "$scratch/session.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/URLSession$fixups" "$scratch/session.o" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
done
"$python" "$fixtures/urlsession_loopback.py" "$launcher" \
    "$scratch/URLSession-fixup_chains" "$scratch/URLSession-no_fixup_chains"
