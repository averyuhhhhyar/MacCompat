#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cd "$(dirname "$0")/.."
dir=${GSTEST_AFFINE_PROBE_DIR:-${GNUSTEP_OBJ_DIR:-}}
if test -n "$dir"; then
  exec "$dir/buffered-affine-probe" "$@"
fi
exec ./obj/standalone-affine-probe "$@"
