#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
if [ "$1" != --on-xvfb ]; then
    for tool in xvfb-run Xvfb xauth; do
        if ! command -v "$tool" >/dev/null; then
            echo "Hello App needs $tool to isolate automated mouse input"
            exit 77
        fi
    done
    exec xvfb-run -a -s '-screen 0 1024x768x24 -noreset' sh "$0" --on-xvfb "$@"
fi
shift
launcher=$1 stub_writer=$2 clang=$3 linker=$4 observer=$5
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
pid=
cleanup() {
    if [ -n "$pid" ]; then
        kill -KILL "$pid" 2>/dev/null || :
        wait "$pid" 2>/dev/null || :
    fi
    rm -rf -- "$scratch"
}
trap cleanup EXIT
export LOGIC_COMPAT_HOME="$scratch/home"
mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
guest_name="HelloApp-${scratch##*/}"
for fixups in -fixup_chains -no_fixup_chains; do
    sh "$here/build.sh" "$scratch/$guest_name" "$scratch/stubs" "$clang" "$linker" "$fixups" \
        --verify-text-network
    "$launcher" "$scratch/$guest_name" >"$scratch/guest.log" 2>&1 &
    pid=$!
    if ! "$observer" "$pid" --window-class "$guest_name" --hello-app; then
        cat "$scratch/guest.log" >&2
        exit 1
    fi
    status=0
    wait "$pid" || status=$?
    pid=
    if [ "$status" -ne 0 ] ||
        [ "$(grep -cF 'Dismissed: Hello, World! (response 1000)' "$scratch/guest.log")" -ne 2 ]; then
        cat "$scratch/guest.log" >&2
        exit 1
    fi
    grep -F 'at LC_MAIN' "$scratch/guest.log"
    grep -F 'Dismissed: Hello, World! (response 1000)' "$scratch/guest.log"
    echo "Hello App ($fixups): guest exited 0"
done
