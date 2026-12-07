# SPDX-License-Identifier: GPL-3.0-or-later
"""Hold a shared BSD lock while the Intel guest attempts an exclusive truncating open."""
import fcntl
import os
from pathlib import Path
import subprocess
import sys
import time

target = Path("locked")
target.write_bytes(b"before truncate")
with target.open("rb") as holder:
    fcntl.flock(holder, fcntl.LOCK_SH)
    st = os.fstat(holder.fileno())
    identity = f"{os.major(st.st_dev):02x}:{os.minor(st.st_dev):02x}:{st.st_ino}"
    guest = subprocess.Popen([*sys.argv[1:], target])
    try:
        deadline = time.monotonic() + 8
        waiter = ["->", "FLOCK", "ADVISORY", "WRITE", str(guest.pid), identity]
        while not any(line.split()[1:7] == waiter for line in Path("/proc/locks").read_text().splitlines()):
            if guest.poll() is not None or time.monotonic() >= deadline:
                sys.exit("guest never queued an exclusive lock on the original inode")
            time.sleep(0.01)
        if target.read_bytes() != b"before truncate":
            sys.exit("a contending open truncated before acquiring the lock")
        target.rename("moved")
        target.write_bytes(b"replacement")
        fcntl.flock(holder, fcntl.LOCK_UN)
        if guest.wait(timeout=8) or Path("moved").read_bytes() != b"ok":
            sys.exit("guest did not truncate and write the locked inode after release")
        if target.read_bytes() != b"replacement":
            sys.exit("guest truncated the replacement pathname")
    finally:
        guest.kill()
        guest.wait()
