#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

if [ "$1" = --child ]; then
    # /proc is inherited, not remounted for the new PID namespace.
    awk '$1 == "NSpid:" && NF > 2 && $2 != $NF { outer = 1 } END { exit !outer }' /proc/self/status
    # LSan's exit scan uses /proc/<local-pid>/task, which need not name this process here.
    LSAN_OPTIONS="${LSAN_OPTIONS:+$LSAN_OPTIONS:}leak_check_at_exit=0" \
        "$2" --gtest_filter=PthreadIdentity.ProcfsResolvesPeerWithoutThreadPidfdOrTimerQuota
    exit 0
fi

if ! unshare --user --map-root-user --pid --fork true; then
    echo 'Cannot create a private PID namespace on this host.' >&2
    exit 77
fi
exec unshare --user --map-root-user --pid --fork sh "$0" --child "$1"
