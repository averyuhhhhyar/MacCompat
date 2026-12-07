#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Optional native, coverage-guided companions to the two Intel guest encodings.
set -euo pipefail
here=$(realpath "$(dirname "$0")")
root=$(realpath "$here/../../..")
work=$(realpath -m "${1:?provide a writable corpus/build directory}")
runs=${2:-100000}
mkdir -p "$work"/{strings,format,artifacts}
export LC_ALL=C
flags=(-O1 -g -Wall -Wextra -Wpedantic -Werror -fno-omit-frame-pointer
       -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all)
"${CLANG:-clang}" "${flags[@]}" -std=c11 -fno-builtin -DLIBSYSTEM_FUZZ \
    "$here/strings.c" -o "$work/fuzz-strings"
"${CLANGXX:-clang++}" "${flags[@]}" -std=c++23 -I"$root/compat/darwin/include" \
    -I"$root/libs/utils/include" "$root/compat/darwin/tests/format_fuzz.cpp" \
    "$root/compat/darwin/"{formatted_string,io,standard_error,formatted_output,statfs}.cpp \
    -pthread -o "$work/fuzz-format"
for target in strings format; do
    seed=1931823801; max_len=132
    if [[ $target == format ]]; then seed=7329187; max_len=136; fi
    ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=1" \
        "$work/fuzz-$target" "$work/$target" -seed="$seed" -runs="$runs" -max_len="$max_len" \
        -timeout=5 -artifact_prefix="$work/artifacts/"
done
