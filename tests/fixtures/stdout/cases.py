# SPDX-License-Identifier: GPL-3.0-or-later
import random
import sys
from pathlib import Path

directory = Path(sys.argv[1])
rng = random.Random(0xC150)
rows = bytearray()
output = bytearray()
returns = bytearray()
for _ in range(512):
    op = rng.randrange(5)
    width = rng.randrange(16)
    value = rng.randrange(256)
    raw = bytes(rng.randrange(256) for _ in range(3))
    rows.extend(bytes((op, width, value)) + raw)
    text = raw.split(b"\0", 1)[0]
    if op == 0:
        number = value - 128
        sign = b"-" if number < 0 else b"+"
        chunk = sign + str(abs(number)).encode().rjust(max(width - 1, 0), b"0")
        result = len(chunk)
    elif op == 1:
        field = text[:value % 4].rjust(width, b" ")
        chunk = b"[" + field + b":" + hex(raw[2])[2:].encode() + b"]"
        result = len(chunk)
    elif op == 2:
        chunk = text + b"\n"
        result = 10
    elif op == 3:
        chunk = raw[1:2]
        result = raw[1]
    else:
        chunk = b"|"
        result = 0
    returns.extend(result.to_bytes(4, "little", signed=True))
    output.extend(chunk)

(directory / "rows").write_bytes(rows)
(directory / "bytes.expected").write_bytes(output)
(directory / "returns.expected").write_bytes(returns)
