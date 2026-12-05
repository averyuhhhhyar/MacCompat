#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compares the decoded fixups of a -no_fixup_chains ColorWindow and its
# providers with LLVM's independent reading of the same tables.
set -eu
inspector=$1
clang=$2
linker=$3
python=$4
objdump=$5
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
sh "$fixtures/build_color_window.sh" "$scratch/app" "$clang" "$linker" legacy-fixups
"$inspector" "$scratch/app/ColorWindow" | grep 'Dyld info: rebase'
find "$scratch/app" -type f | while read -r image; do
    "$python" "$fixtures/../../scripts/compare-dyld-info.py" "$inspector" "$objdump" "$image"
done
