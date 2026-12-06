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
mkdir "$scratch/stubs"
"$writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$(dirname "$0")/macho_statfs_app.c" -o "$scratch/app.o"
ln -s /proc "$scratch/proc-link"
ln -s loop "$scratch/loop"
for fixups in fixup_chains no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "-$fixups" -e _main \
        -o "$scratch/Statfs" "$scratch/app.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    for path in "$scratch/proc-link" "$scratch"; do
        "$launcher" "$scratch/Statfs" "$path" "$scratch/absent" "$scratch/loop" 9>"$scratch/result"
        "$python" - "$path" "$scratch/result" <<'PY'
import os, struct, sys
from pathlib import Path
path, result = sys.argv[1:]
data = Path(result).read_bytes()
assert len(data) == 2168
v = os.statvfs(path)
assert struct.unpack_from('<I',data)[0] == v.f_frsize
assert struct.unpack_from('<Q',data,8)[0] == v.f_blocks
assert struct.unpack_from('<Q',data,48)[0] == os.stat(path).st_dev
flags = struct.unpack_from('<I',data,64)[0]
assert struct.unpack_from('<II',data,56) == (0xffffffff, 0xffffffff)
assert struct.unpack_from('<I',data,68)[0] == 0xffffffff
for host, guest in [(os.ST_RDONLY,1), (os.ST_SYNCHRONOUS,2), (os.ST_NOEXEC,4),
                    (os.ST_NOSUID,8), (os.ST_NODEV,16), (os.ST_NOATIME,0x10000000)]:
    assert bool(flags & guest) == bool(v.f_flag & host)
if path.endswith('/proc-link'):
    assert data[72:77] == b'proc\0' and data[88:94] == b'/proc\0'
import re
fd = os.open(path, os.O_PATH)
mount_id = re.search(rb'^mnt_id:\s*(\d+)$', Path(f'/proc/self/fdinfo/{fd}').read_bytes(), re.M)[1]
line = next(line for line in Path('/proc/self/mountinfo').read_bytes().splitlines()
            if line.startswith(mount_id + b' '))
os.close(fd)
source = line.split(b' - ', 1)[1].split(b' ')[1]
source = re.sub(rb'\\([0-3][0-7]{2})', lambda m: bytes([int(m[1], 8)]), source)
assert data[1112:2136].split(b'\0', 1)[0] == source[:1023]
assert b'\0' in data[1112:2136] and data[2136:] == bytes(32)
PY
    done
    echo "$fixups: 2168-byte Intel statfs, mount flags, symlink target, ENOENT/ELOOP/EFAULT/ENAMETOOLONG verified"
done
