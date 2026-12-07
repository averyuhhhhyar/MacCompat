#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
: "${SDKROOT:?set SDKROOT to a local macOS SDK}" "${SWIFT_FRONTEND:?}" "${LD64:?}"
src=$(cd "$(dirname "$0")" && pwd)
out=${1:?usage: build-guest.sh OUTPUT-DIRECTORY [fixup_chains|no_fixup_chains]}
fixups=${2:-fixup_chains}
case $fixups in fixup_chains|no_fixup_chains) ;; *) exit 2;; esac
mkdir -p "$out"
args=(-target x86_64-apple-macosx13.5 -sdk "$SDKROOT" -module-cache-path "${SWIFT_MODULE_CACHE:-$out/cache}"
      -I "$SDKROOT/usr/lib/swift" -swift-version 5 -parse-as-library -enable-library-evolution
      -disable-all-autolinking -O -module-name Charts)
if [[ -n ${SWIFT_RESOURCE_DIR:-} ]]; then args+=(-resource-dir "$SWIFT_RESOURCE_DIR"); fi
"$SWIFT_FRONTEND" "${args[@]}" -emit-object "$src/Chart.swift" -o "$out/Charts.o"
"$LD64" -arch x86_64 -platform_version macos 13.5 14.5 "-$fixups" -syslibroot "$SDKROOT" \
    -dylib -current_version 2.0.60 -compatibility_version 1.0 \
    -install_name /System/Library/Frameworks/Charts.framework/Versions/A/Charts \
    -o "$out/Charts" "$out/Charts.o" -L"$SDKROOT/usr/lib/swift" -lswiftCore -lSystem
