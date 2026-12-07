#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write guest inputs and an independent little-endian result table."""

import json
from pathlib import Path
import random
import struct
import sys


def generate():
    maximum = (1 << 64) - 1
    invalid, overflow = 22, 34
    yield from [
        ("", 0, invalid), (" \t", 0, invalid), ("+", 0, invalid), ("-", 0, invalid),
        ("b", 0, invalid), ("K", 0, invalid), ("+ 1", 0, invalid), ("0x", 0, invalid),
        ("0Xg", 0, invalid), ("09", 0, invalid), ("2 k", 0, invalid), ("2.5M", 0, invalid),
        ("0b101", 0, 0), ("0xBE", 190, 0), ("0xBEB", 3051, 0), ("-0e", 0, 0),
        ("\t\n\r\v\f +010K", 8192, 0), ("-1", maximum, 0), ("-1k", 0, overflow),
        (str(maximum), maximum, 0), (str(maximum + 1) + "?", 0, overflow),
        ("-" + str(maximum), 1, 0), ("-" + str(maximum + 1), 0, overflow),
        ("1KiB", 1024, 0), ("2Bytes", 2, 0), ("1k?", 1024, 0),
    ]
    for power, unit in enumerate("bkmgtpe"):
        shift = 10 * power
        limit = maximum >> shift
        yield str(limit) + unit, limit << shift, 0
        yield str(limit + 1) + unit.upper(), 0, overflow

    rng = random.Random(0x1B017)
    for _ in range(768):
        base = rng.choice([8, 10, 16])
        # B and E would themselves be hex digits, covered separately above.
        unit = rng.choice("kmgtp" if base == 16 else "bkmgtpe")
        shift = 10 * "bkmgtpe".index(unit)
        limit = maximum >> shift
        magnitude = rng.choice([rng.randrange(limit + 1), rng.getrandbits(65), limit, limit + 1])
        sign = rng.choice(["", "+", "-"])
        digits = {8: "0" + format(magnitude, "o"), 10: str(magnitude), 16: hex(magnitude)}[base]
        value = (-magnitude if sign == "-" else magnitude) & maximum
        text = rng.choice(["", " ", "\t"]) + sign + digits
        text += rng.choice([unit, unit.upper()]) + rng.choice(["", "B", "iB", "!ignored"])
        if magnitude > maximum or value > limit:
            yield text, 0, overflow
        else:
            yield text, value << shift, 0


if __name__ == "__main__":
    directory = Path(sys.argv[1])
    cases = list(generate())
    with (directory / "inputs.inc").open("w") as inputs, (directory / "expected").open("wb") as out:
        for text, value, error in cases:
            # JSON's \u000b isn't a valid C universal character name for vertical tab.
            inputs.write(json.dumps(text).replace(r"\u000b", r"\v") + ",\n")
            out.write(struct.pack("<Qii", 0xDEADBEEF01234567 if error else value,
                                  -1 if error else 0, error or 77))
    print(f"expand_number: {len(cases)} cases, including 768 generated, seed 0x1b017")
