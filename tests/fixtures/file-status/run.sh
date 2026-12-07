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
    "$python" - "$launcher" "$scratch/FileStatus" "$scratch/result" 9>"$scratch/result" <<'PY'
import os
import struct
import subprocess
import sys
from pathlib import Path

# A metadata-only descriptor permits fstat on a block node without opening the disk for I/O.
node = Path("/dev/block/259:0")
device = str(node.resolve()) if node.is_block_device() else "/dev/null"
fd = os.open(device, os.O_PATH)
os.dup2(fd, 8)
guest = subprocess.run([*sys.argv[1:3], "target", "link", ".", "absent", "dangling", "loop",
                        "hardlink", device], pass_fds=(8, 9))
if guest.returncode != 73:
    sys.exit(f"guest returned {guest.returncode} (expected 73)")

def check(actual, expected, field):
    if actual != expected:
        sys.exit(f"{field}: expected {expected!r}, got {actual!r}")

def check_device(word, native, field):
    major, minor = word >> 24, word & 0xffffff
    check((((minor >> 20) << 8) | major, minor & 0xfffff),
          (os.major(native), os.minor(native)), field)

data = Path(sys.argv[3]).read_bytes()
paths = ("target", "link", ".", "/dev/null", "target", "link", "dangling", "/dev/null",
         "target", "hardlink", device, device, device)
check(len(data), len(paths) * 144, "output length")
for index, path in enumerate(paths):
    host = os.lstat(path)
    record = data[index * 144:(index + 1) * 144]
    dev, mode, links, inode, uid, gid, rdev = struct.unpack_from("<IHHQIII", record)
    check_device(dev, host.st_dev, f"{path} st_dev")
    check_device(rdev, host.st_rdev, f"{path} st_rdev")
    check((mode, links, inode, uid, gid),
          (host.st_mode, min(host.st_nlink, 65535), host.st_ino, host.st_uid, host.st_gid),
          f"{path} mode, links, inode, uid, gid")
    check(struct.unpack_from("<qqi", record, 96), (host.st_size, host.st_blocks, host.st_blksize),
          f"{path} size, blocks, blksize")
    if path == "target":
        for offset, ns in ((32, host.st_atime_ns), (48, host.st_mtime_ns), (64, host.st_ctime_ns)):
            check(struct.unpack_from("<qq", record, offset), divmod(ns, 10**9), f"{path} time at {offset}")
    check(record[28:32], bytes(4), f"{path} alignment padding")
    check(record[120:], bytes(24), f"{path} generation and spares")
print(f"{device}: guest rdev {struct.unpack_from('<I', record, 24)[0]:#010x}, "
      f"Linux {os.major(host.st_rdev)}:{os.minor(host.st_rdev)}")
PY
done
