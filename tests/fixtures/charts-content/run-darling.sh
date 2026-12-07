#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Optional Intel fixture: use a disposable copy-mode prefix, not the user's installed prefix.
set -euo pipefail
umask 077
: "${DARLING:?path to the Darling launcher with an Intel Swift runtime}"
darling=$(realpath "$DARLING")
src=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/charts-fixture.XXXXXXXX")
work=$(realpath "$work")
trap 'rm -rf -- "$work"' EXIT
export SDK_MODULE_DIR=$work/sdk-module SWIFT_MODULE_CACHE=${SWIFT_MODULE_CACHE:-$work/cache}
bash "$src/sdk-module.sh" "$SDK_MODULE_DIR"
for f in fixup_chains no_fixup_chains; do
    bash "$src/build-client.sh" "$work/$f" "$f"
    bash "$src/../../../compat/charts/build-guest.sh" "$work/$f" "$f"
done
mkdir -p "$work/env"/{home,prefix,shm,tmp}
timeout -k 2 70 bwrap --die-with-parent --ro-bind / / --dev /dev --bind "$work/env/shm" /dev/shm \
    --unshare-pid --proc /proc --unshare-net --unshare-ipc --bind "$work/env" /var/tmp \
    --chdir /var/tmp env -i PATH=/usr/bin:/bin HOME=/var/tmp/home TMPDIR=/var/tmp/tmp \
    LC_ALL=C DPREFIX=/var/tmp/prefix DARLING_NONROOT=1 DARLING_NOOVERLAYFS=1 bash -eu -c '
        member=System/Library/Frameworks/Charts.framework/Versions/A/Charts
        status=0; "$1" exec "$2/fixup_chains/Client" > baseline.log 2>&1 || status=$?
        if ! grep -Fq "Library not loaded: /$member" baseline.log || test "$status" = 73; then cat baseline.log; exit 1; fi
        mkdir -p "prefix/$(dirname "$member")"
        for f in fixup_chains no_fixup_chains; do
            cp "$2/$f/Charts" "prefix/$member"
            status=0; "$1" exec "$2/$f/Client" || status=$?
            echo "Charts ($f): guest returned $status"; test "$status" = 73
        done' bash "$darling" "$work"
