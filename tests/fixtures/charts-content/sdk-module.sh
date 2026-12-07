#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Import the construction declarations without building the unrelated SwiftUI overlay on Linux.
set -euo pipefail
: "${SDKROOT:?}" "${SWIFT_FRONTEND:?}"
out=${1:?usage: sdk-module.sh OUTPUT-DIRECTORY}
interface=$SDKROOT/System/Library/Frameworks/Charts.framework/Modules/Charts.swiftmodule/x86_64-apple-macos.swiftinterface
printf 'c2f393f40fc433065043eda90bce321fe3b7ffad070fd468248b1482b5f6b010  %s\n' "$interface" | sha256sum -c -
mkdir -p "$out/Charts.swiftmodule"
# Keep the SDK's frozen empty content, full ChartContent requirement list, and empty/single
# builder bodies. Omit the View conformance and the type-eraser attribute (never used here).
sed -n -e '1,3p;5p;10,24p' -e '216,218{s/ : SwiftUI.View where/ where/;p;}' -e '230p' \
    -e '316,336{s/@_typeEraser(AnyChartContent) //;p;}' -e '889,900p;914,925p;935,949p;972,1002p;1292,1298p' \
    "$interface" > "$out/Charts.swiftinterface"
args=(-target x86_64-apple-macosx13.5 -sdk "$SDKROOT" -module-cache-path "${SWIFT_MODULE_CACHE:-$out/cache}" -I "$SDKROOT/usr/lib/swift")
if [[ -n ${SWIFT_RESOURCE_DIR:-} ]]; then args+=(-resource-dir "$SWIFT_RESOURCE_DIR"); fi
"$SWIFT_FRONTEND" "${args[@]}" -compile-module-from-interface "$out/Charts.swiftinterface" \
    -module-name Charts -o "$out/Charts.swiftmodule/x86_64-apple-macos.swiftmodule"
