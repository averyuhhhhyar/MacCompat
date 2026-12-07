#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

if [ "$1" = --child ]; then
    "$2" --ancestor-procfs --gtest_filter=PthreadIdentity.ProcfsResolvesPeerWithoutThreadPidfdOrTimerQuota
    exit 0
fi

if ! unshare --user --map-root-user --pid --fork true; then
    echo 'Cannot create a private PID namespace on this host.' >&2
    exit 77
fi
exec unshare --user --map-root-user --pid --fork sh "$0" --child "$1"
