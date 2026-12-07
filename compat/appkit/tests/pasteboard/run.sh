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
mkdir -m 700 "$scratch/home" "$scratch/ports"
HOME="$scratch/home" TMPDIR="$scratch/ports" xvfb-run -a "$1"
