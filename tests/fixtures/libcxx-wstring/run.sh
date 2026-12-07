#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
shift
if [ -z "${MACOS_SDK:-}${DARWIN_LIBCXX_INCLUDE:-}${DARWIN_LIBCXX_LIB:-}" ]; then
    echo 'Set MACOS_SDK, DARWIN_LIBCXX_INCLUDE and DARWIN_LIBCXX_LIB for the real-dylib wstring fixture.'
    exit 77
fi
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME="$scratch/home" LOGIC_COMPAT_LOG_LEVEL=info
sh "$(dirname "$0")/build.sh" "$scratch" "$@"
failed=0
for encoding in no_fixup_chains fixup_chains; do
    status=0
    "$launcher" "$scratch/wstring-$encoding" >"$scratch/log" 2>&1 || status=$?
    if [ "$status" -ne 73 ] || ! grep -Fq 'guest main returned 73' "$scratch/log"; then
        cat "$scratch/log" >&2
        echo "$encoding: expected guest main to return 73, launcher status $status" >&2
        failed=1
    fi
done
exit "$failed"
