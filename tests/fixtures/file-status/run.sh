#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
launcher=$1
writer=$2
clang=$3
linker=$4
python=$5
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs" "$scratch/data"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$(dirname "$0")/guest.c" -o "$scratch/guest.o"
cd "$scratch/data"
echo "Darwin file status" >target
chmod 6751 target
ln target hardlink
ln -s target link
ln -s absent dangling
ln -s loop loop
"$python" -c 'import os; os.utime("target", ns=(1234567890123456789, 1234567000123456789))'
for encoding in fixup_chains no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "-$encoding" -e _main \
        -o "$scratch/FileStatus" "$scratch/guest.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    status=0
    "$launcher" "$scratch/FileStatus" target link . absent dangling loop 9>"$scratch/result" || status=$?
    if [ "$status" != 73 ]; then
        echo "$encoding: guest returned $status (expected 73)" >&2
        exit 1
    fi
    "$python" - "$scratch/result" <<'PY'
import os
import struct
import sys
from pathlib import Path

data = Path(sys.argv[1]).read_bytes()
paths = ("target", "link", ".", "/dev/null", "target", "link", "dangling", "/dev/null")
assert len(data) == len(paths) * 152
for index, path in enumerate(paths):
    host = os.lstat(path)
    status, errno = struct.unpack_from("<ii", data, index * 152)
    record = data[index * 152 + 8:(index + 1) * 152]
    if any(os.major(d) > 255 or os.minor(d) > 0xffffff for d in (host.st_dev, host.st_rdev)):
        assert (status, errno) == (-1, 84) and record == b"\xa5" * 144
        continue
    assert (status, errno) == (0, 123)
    dev, mode, links, inode, uid, gid, rdev = struct.unpack_from("<IHHQIII", record)
    assert dev == (os.major(host.st_dev) << 24) | os.minor(host.st_dev)
    assert rdev == (os.major(host.st_rdev) << 24) | os.minor(host.st_rdev)
    assert (mode, links, inode, uid, gid) == (
        host.st_mode, min(host.st_nlink, 65535), host.st_ino, host.st_uid, host.st_gid)
    assert struct.unpack_from("<qqi", record, 96) == (host.st_size, host.st_blocks, host.st_blksize)
    if path == "target":
        for offset, ns in ((32, host.st_atime_ns), (48, host.st_mtime_ns), (64, host.st_ctime_ns)):
            assert struct.unpack_from("<qq", record, offset) == divmod(ns, 10**9)
    assert record[28:32] == bytes(4) and record[120:] == bytes(24)
PY
done
