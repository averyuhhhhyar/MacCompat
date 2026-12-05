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
    "$launcher" --root "$1/root" "$1/ColorWindow" &
    pid=$!
    "$observer" "$pid"
    wait "$pid"
    pid=
    echo "ColorWindow launcher and external observer both exited with status 0"
}
run_window "$scratch/app"

sh "$fixtures/build_color_window.sh" "$scratch/initialized" "$3" "$4" initializers
run_window "$scratch/initialized"

# The earlier provider initializer traps if entered. Only a clean plan error is acceptable.
sh "$fixtures/build_color_window.sh" "$scratch/invalid" "$3" "$4" invalid-plan
status=0
"$launcher" --root "$scratch/invalid/root" "$scratch/invalid/ColorWindow" \
    > "$scratch/error" 2>&1 || status=$?
test "$status" -eq 1
grep -F "invalid initializer plan: $scratch/invalid/ColorWindow: initializer target is outside file-backed executable segments" "$scratch/error"
