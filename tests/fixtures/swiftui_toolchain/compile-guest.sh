#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
if [ "$#" -ne 4 ]; then
    echo "usage: sh $0 SWIFT-FRONTEND DARLING-STDLIB-MODULES OUTPUT.o MODULE-CACHE" >&2
    exit 2
fi
frontend=$1 stdlib=$2 output=$3
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
exec "$frontend" -target x86_64-apple-macosx13.0 -parse-as-library -O \
    -disable-implicit-concurrency-module-import -disable-implicit-string-processing-module-import \
    -disable-all-autolinking -module-cache-path "$4" -I "$stdlib" -I "$here" \
    -emit-object -module-name CenterGuest "$here/CenterGuest.swift" -o "$output"
