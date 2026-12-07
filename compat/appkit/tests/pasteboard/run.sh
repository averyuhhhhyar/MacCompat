#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
for tool in xvfb-run Xvfb xauth; do
    command -v "$tool" >/dev/null || { echo "cold pasteboard test needs $tool"; exit 77; }
done
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
# GNUstep uses TEMP, TMP or TMPDIR (in that order) for its local name server.
unset TEMP TMP
for attempt in 1 2 3; do
    home=$scratch/home$attempt ports=$scratch/ports$attempt
    mkdir -m 700 "$home" "$ports"
    status=0
    HOME="$home" TMPDIR="$ports" xvfb-run -a "$1" || status=$?
    # Only an ambiguous sampling interval is retryable. Require a conclusive pass.
    [ "$status" -eq 75 ] || exit "$status"
done
echo 'Could not resolve pasteboard registration timing in three cold sessions' >&2
exit 1
