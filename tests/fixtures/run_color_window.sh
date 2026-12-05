#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
observer=$2
if [ "${SDL_VIDEO_DRIVER:-}" != x11 ]; then
    echo "ColorWindow pixel readback requires SDL_VIDEO_DRIVER=x11 on an X11 display"
    exit 77
fi
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
pid=
cleanup() {
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || :
        wait "$pid" 2>/dev/null || :
    fi
    rm -rf -- "$scratch"
}
trap cleanup EXIT
sh "$fixtures/build_color_window.sh" "$scratch/app" "$3" "$4"
app=$scratch/app/ColorWindow
root=$scratch/app/root

mkdir "$scratch/empty"
if "$launcher" --root "$scratch/empty" "$app" > "$scratch/error" 2>&1; then
    echo "Launcher accepted a missing provider" >&2
    exit 1
fi
grep 'missing dependency' "$scratch/error"

status=0
"$launcher" --root "$root" "$app" unexpected-argument > "$scratch/error" 2>&1 || status=$?
test "$status" -eq 1
grep 'guest main returned 1' "$scratch/error"

run_window() {
    "$launcher" --root "$1/root" "$1/${2:-ColorWindow}" &
    pid=$!
    "$observer" "$pid" ${3:+"$3"}
    wait "$pid"
    pid=
    echo "ColorWindow launcher and external observer both exited with status 0"
}
run_window "$scratch/app"

sh "$fixtures/build_color_window.sh" "$scratch/pools" "$3" "$4" pools
run_window "$scratch/pools"

sh "$fixtures/build_color_window.sh" "$scratch/pid-app" "$3" "$4" libsystem
run_window "$scratch/pid-app" ColorWindow --check-drawn-pid

sh "$fixtures/build_color_window.sh" "$scratch/legacy" "$3" "$4" legacy-fixups
run_window "$scratch/legacy" ColorWindow --check-drawn-pid

system_lib=$scratch/pid-app/root/usr/lib/libSystem.B.dylib
mv "$system_lib" "$scratch/libSystem.B.dylib"
if "$launcher" --root "$scratch/pid-app/root" "$scratch/pid-app/ColorWindow" > "$scratch/error" 2>&1; then
    echo "Launcher accepted a four-provider GUI app without libSystem" >&2
    exit 1
fi
# The launcher's own libSystem then stands in, and does not implement getpid.
grep -F 'missing strong import _getpid from host image /usr/lib/libSystem.B.dylib' "$scratch/error"

sh "$fixtures/build_color_window.sh" "$scratch/initialized" "$3" "$4" initializers
run_window "$scratch/initialized"

# The earlier provider initializer traps if entered. Only a clean plan error is acceptable.
sh "$fixtures/build_color_window.sh" "$scratch/invalid" "$3" "$4" invalid-plan
status=0
"$launcher" --root "$scratch/invalid/root" "$scratch/invalid/ColorWindow" \
    > "$scratch/error" 2>&1 || status=$?
test "$status" -eq 1
grep -F "invalid initializer plan: $scratch/invalid/ColorWindow: initializer target is outside file-backed executable segments" "$scratch/error"

sh "$fixtures/build_color_window.sh" "$scratch/bundle" "$3" "$4" bundle
run_window "$scratch/bundle" ColorWindow.app/Contents/MacOS/ColorWindow

bundle=$scratch/bundle/ColorWindow.app
cp "$bundle/Contents/MacOS/ColorWindow" "$scratch/bundle/ColorWindow"
status=0
"$launcher" --root "$scratch/bundle/root" "$scratch/bundle/ColorWindow" \
    > "$scratch/error" 2>&1 || status=$?
test "$status" -eq 1
grep 'guest main returned 1' "$scratch/error"

plist=$bundle/Contents/Info.plist
cp "$plist" "$scratch/original.plist"
reject_bundle() {
    sed "$1" "$scratch/original.plist" > "$plist"
    status=0
    timeout 10s "$launcher" --root "$scratch/bundle/root" "$bundle/Contents/MacOS/ColorWindow" \
        > "$scratch/error" 2>&1 || status=$?
    if [ "$status" -ne 1 ]; then
        echo "Expected launcher status 1 for $2, got $status" >&2
        cat "$scratch/error" >&2
        exit 1
    fi
    grep -F "$3" "$scratch/error"
}
reject_bundle 's/ColorApplication/MissingApplication/' 'missing principal class' "'MissingApplication' is not a registered NSApplication class"
reject_bundle 's/ColorApplication/ColorView/' 'principal outside NSApplication hierarchy' "'ColorView' is not a registered NSApplication class"
reject_bundle 's/>ColorWindow</>OtherExecutable</' 'executable mismatch' 'CFBundleExecutable does not match'
reject_bundle 's@</dict>@<key>NSMainNibFile</key><string>MainMenu</string></dict>@' 'unsupported nib' 'unsupported Info.plist startup resource'
reject_bundle 's@</dict>@<key>NSPrincipalClass</key><string>NSApplication</string></dict>@' 'duplicate principal' 'duplicate Info.plist key'
reject_bundle 's@<array/>@<array><unknown/></array>@' 'malformed nested value' 'malformed or unsupported Info.plist value for CFBundleSupportedPlatforms'
reject_bundle '/<key>NSPrincipalClass<\/key>/d' 'default principal without a window' 'bundle principal class: NSApplication'
