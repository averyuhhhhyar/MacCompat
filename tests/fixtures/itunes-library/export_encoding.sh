#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
library=$(mktemp)
trap 'rm -f -- "$library"' EXIT
for prolog in "<?xml version='1.0'?>" "<?xml-stylesheet encoding='ISO-8859-1' href='style.xsl'?>"; do
    printf '\357\273\277%s\n%s\n' "$prolog" \
        '<plist><dict><key>Tracks</key><dict/><key>Library Name</key><string>Café</string></dict></plist>' > "$library"
    "$1" "$library"
done
