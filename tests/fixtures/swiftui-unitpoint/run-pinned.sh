#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

if [ "$#" -ne 1 ]; then
    echo "usage: $0 OPEN_SWIFT_UI_SOURCE_TREE" >&2
    exit 2
fi

fixture=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
source_file=$1/Sources/OpenSwiftUICore/Layout/Geometry/UnitPoint.swift
expected=15f36e50c94725dc18e3577b4777651d155a7ce678b86cf3932f3ef5e2f59dff
hash=$(sha256sum < "$source_file")
if [ "${hash%% *}" != "$expected" ]; then
    echo 'UnitPoint.swift does not match Darling’s OpenSwiftUI pin' >&2
    exit 1
fi

scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cp -- "$1/LICENSE" "$scratch/LICENSE"
# Compile the pinned fields, initializer and center declaration without the
# unrelated graph, animation and serialization dependencies in this file.
{
    sed -n '8,11p;72,73p;76p;80p;102,106p;141p' "$source_file"
    echo '}'
} > "$scratch/UnitPoint.swift"

"${SWIFTC:-swiftc}" -parse-as-library -Onone -module-name SwiftUI -emit-object \
    "$scratch/UnitPoint.swift" -o "$scratch/point.o"
"${CC:-gcc}" -std=c17 -O2 -Wall -Wextra -Wpedantic -Werror -c "$fixture/center.c" -o "$scratch/caller.o"
"${SWIFTC:-swiftc}" "$scratch/point.o" "$scratch/caller.o" -o "$scratch/check-center"
"$scratch/check-center"
