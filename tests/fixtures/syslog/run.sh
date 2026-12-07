#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
writer=$2 clang=$3 linker=$4 capture=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -O1 -std=c11 -nostdlibinc -fno-builtin \
    -Wall -Wextra -Wpedantic -Werror -c "$(dirname "$0")/message.c" -o "$scratch/message.o"
priority=11
if [ "$(id -u)" = 0 ]; then priority=27; fi
cat > "$scratch/expected" <<EOF
$priority dynamic_cast error 1: Both of the following type_info's should have public visibility. At least one of them is hidden. Static%s, Dest%n.
$priority dynamic_cast error 2: One or more of the following type_info's has hidden visibility or is defined in more than one translation unit. They should all have public visibility. Static%s, Dynamic{}, Dest%n.
EOF
printf '%s long:%%:' "$priority" > "$scratch/long"
awk 'BEGIN { for (i=0; i<702; ++i) printf "A"; print "" }' >> "$scratch/long"
printf '%s before NUL\n' "$priority" >> "$scratch/long"
printf '%s %4096s\n' "$priority" end > "$scratch/limits"
printf '%s %4097s\n%s %5120s\n' "$priority" end "$priority" end >> "$scratch/limits"
printf '%s guest syslog message exceeds transport limit\n' "$((priority - 1))" >> "$scratch/limits"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/Guest" "$scratch/message.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    for mode in expected long limits; do
        set --
        if [ "$mode" = long ]; then set -- boundaries; fi
        if [ "$mode" = limits ]; then set -- check limits; fi
        status=0
        "$capture" "$scratch/Guest" "$@" > "$scratch/actual" || status=$?
        test "$status" = 73
        diff -u "$scratch/$mode" "$scratch/actual"
    done
    status=0
    MACCOMPAT_TEST_SYSLOG_STREAM=1 "$capture" "$scratch/Guest" > "$scratch/actual" || status=$?
    test "$status" = 73
    diff -u "$scratch/expected" "$scratch/actual"
    echo "syslog ($fixups): severity, stream fallback, both variadic messages, long names and rejected %n checked"
done
