#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
stub_writer=$2
clang=$3
linker=$4
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
unset DISPLAY GNUSTEP_HOME
export LOGIC_COMPAT_HOME=$scratch/home

mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -O1 -fobjc-arc -fno-stack-protector \
    -Wall -Wextra -Wpedantic -Werror -c "$fixtures/macho_core_services_uti.m" -o "$scratch/uti.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -e _main "$fixups" \
        -o "$scratch/UTI" "$scratch/uti.o" "$scratch/stubs/CoreServices.tbd" \
        "$scratch/stubs/CoreFoundation.tbd" "$scratch/stubs/libobjc.A.dylib.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    "$launcher" "$scratch/UTI"
    echo "CoreServices ($fixups): application, bundle and PNG strings verified"
done
