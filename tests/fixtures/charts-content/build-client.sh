#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
: "${SDKROOT:?}" "${SWIFT_FRONTEND:?}" "${LD64:?}" "${CLANG:?}"
src=$(cd "$(dirname "$0")" && pwd)
out=${1:?usage: build-client.sh OUTPUT-DIRECTORY [fixup_chains|no_fixup_chains]}
fixups=${2:-fixup_chains}
case $fixups in fixup_chains|no_fixup_chains) ;; *) exit 2;; esac
mkdir -p "$out"
args=(-target x86_64-apple-macosx13.5 -sdk "$SDKROOT" -module-cache-path "${SWIFT_MODULE_CACHE:-$out/cache}"
      -I "$SDKROOT/usr/lib/swift" -parse-as-library -swift-version 5 -module-name ChartProbe -Onone)
if [[ -n ${SWIFT_RESOURCE_DIR:-} ]]; then args+=(-resource-dir "$SWIFT_RESOURCE_DIR"); fi
if [[ -n ${SDK_MODULE_DIR:-} ]]; then args+=(-I "$SDK_MODULE_DIR"); fi
"$SWIFT_FRONTEND" "${args[@]}" -disable-all-autolinking -emit-object "$src/Construction.swift" -o "$out/Construction.o"
"$CLANG" -target x86_64-apple-macos13.5 -Wall -Wextra -Wpedantic -Werror -c "$src/main.c" -o "$out/main.o"
"$LD64" -arch x86_64 -platform_version macos 13.5 14.5 "-$fixups" -syslibroot "$SDKROOT" \
    -e _main -o "$out/Client" "$out/main.o" "$out/Construction.o" -F"$SDKROOT/System/Library/Frameworks" \
    -framework Charts -L"$SDKROOT/usr/lib/swift" -lswiftCore -lobjc -lSystem
