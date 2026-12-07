#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
    -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/main.c" -o "$scratch/main.o"
for probe in snprintf vasprintf; do
    "$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
        -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/$probe.c" -o "$scratch/$probe.o"
done
"$clang" -target x86_64-apple-macos13 -std=c11 -O1 -fno-builtin -nostdlibinc \
    -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/strings.c" -o "$scratch/strings.o"

for name in orig file; do
    printf 'libc++abi: "tag" %s(-9223372036854775808/18446744073709551615) %% \000!\n[  wi] -7/8 (null)\n' \
        "$name" "$name" >"$scratch/$name.expected"
done
for fixups in -no_fixup_chains -fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/App" "$scratch/main.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    LOGIC_COMPAT_LOG_LEVEL=error "$launcher" "$scratch/App" "$scratch/file" 2>"$scratch/orig" || {
        echo "formatted output ($fixups): status $? (guest failures report main.c line)" >&2
        od -An -tc "$scratch/orig" >&2
        exit 1
    }
    cmp "$scratch/orig.expected" "$scratch/orig"
    cmp "$scratch/file.expected" "$scratch/file"
    for probe in snprintf vasprintf; do
        "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
            -o "$scratch/$probe" "$scratch/$probe.o" "$scratch/stubs/libSystem.B.dylib.tbd"
        status=0
        "$launcher" "$scratch/$probe" || status=$?
        echo "$probe ($fixups): $status"
        test "$status" = 73
    done

    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/Strings" "$scratch/strings.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    LOGIC_COMPAT_LOG_LEVEL=error "$launcher" "$scratch/Strings" || {
        echo "formatted strings ($fixups): status $? (guest failures report strings.c line)" >&2
        exit 1
    }
done
