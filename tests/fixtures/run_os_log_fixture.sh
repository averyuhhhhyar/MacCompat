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
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"

"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_os_log_app.m" -o "$scratch/log.o"
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/Log" "$scratch/log.o" "$scratch/stubs/libSystem.B.dylib.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/CoreFoundation.tbd"
    for level in info error off trace; do
        LOGIC_COMPAT_LOG_LEVEL=$level "$launcher" "$scratch/Log" "$level" \
            >"$scratch/stdout" 2>"$scratch/stderr" || { cat "$scratch/stderr" >&2; exit 1; }
        test ! -s "$scratch/stdout"
        sed -n 's/^.*\] \(\[[a-z]*\] os_log .*\)$/\1/p' "$scratch/stderr" >"$scratch/actual"
        : > "$scratch/expected"
        if [ "$level" = info ] || [ "$level" = trace ]; then
            echo '[info] os_log fixture.sparkle/updates: update {available} at 100%' >>"$scratch/expected"
        fi
        if [ "$level" != off ]; then
            echo '[error] os_log fixture.sparkle/updates: request failed' >>"$scratch/expected"
            echo '[error] os_log fixture.sparkle/updates: (null)' >>"$scratch/expected"
        fi
        if [ "$level" = trace ]; then
            echo '[debug] os_log fixture.sparkle/updates: DISABLED DEBUG' >>"$scratch/expected"
        fi
        if [ "$level" != off ]; then
            echo '[error] os_log default: disabled operation' >>"$scratch/expected"
        fi
        if [ "$level" = info ] || [ "$level" = trace ]; then
            echo '[info] os_log default: date format selected' >>"$scratch/expected"
            echo '[info] os_log default: load: 100%' >>"$scratch/expected"
            echo '[info] os_log default: % range 25% 000A %' >>"$scratch/expected"
            echo '[info] os_log default: range -2147483648 -4 0 1 4 2147483647 00AF ABCD1234' >>"$scratch/expected"
        fi
        if [ "$level" = trace ]; then
            echo '[debug] os_log default: default debug' >>"$scratch/expected"
        fi
        if [ "$level" != off ]; then
            echo '[critical] os_log default: default fault' >>"$scratch/expected"
        fi
        diff -u "$scratch/expected" "$scratch/actual"
        python3 -I - "$scratch/stderr" "$level" <<'PY'
import re
import sys
from pathlib import Path

log = Path(sys.argv[1]).read_text()
assert "PRIVATE TYPE NAME" not in log and "123456789abcdef0" not in log.lower()
assert "DEFAULT SECRET" not in log
rows = [line.split("] os_signpost ", 1)[1] for line in log.splitlines() if "] os_signpost " in line]
if sys.argv[2] != "trace":
    assert not rows, rows
else:
    assert rows and re.fullmatch(r"default event default_event id=[0-9a-f]{32} ready", rows.pop()), rows
    pattern = r"com\.apple\.swift/(\w+) (begin|end|event) section_scan id=([0-9a-f]{32}) (.+)"
    records = []
    for row in rows:
        match = re.fullmatch(pattern, row)
        assert match, row
        records.append(match.groups())
    assert len(records) == 11, records
    assert [category for category, *_ in records] == ["SectionScan"] * 8 + ["OtherScan"] * 2 + ["SectionScan"]
    records = [r[1:] for r in records]
    begin = "metadata scan for <private>"
    labels = [records[i][1] for i in (0, 1, 4, 6, 8)]
    assert len(set(labels)) == 5
    a, b, address, exclusive, other = labels
    assert records == [
        ("begin", a, begin), ("begin", b, begin),
        ("end", a, "result=<non-null>"), ("end", b, "result=<null>"),
        ("begin", address, begin), ("end", address, "result=<null>"),
        ("begin", exclusive, begin), ("end", exclusive, "result=<null>"),
        ("begin", other, "no arguments"), ("end", other, "no arguments"),
        ("event", a, "event <private>"),
    ], records
PY
    done
    echo "Unified logging ($fixups): ARC handles, public strings, level filtering and private/invalid records checked"
done
