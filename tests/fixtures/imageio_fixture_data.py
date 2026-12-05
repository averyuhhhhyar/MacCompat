# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate synthetic ICNS frames, or independently verify the exported PNG."""
import struct
import sys
import zlib
from pathlib import Path


PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def png_chunk(kind, data):
    chunk = kind + data
    return struct.pack(">I", len(data)) + chunk + struct.pack(">I", zlib.crc32(chunk))


def png(size, color):
    header = struct.pack(">2I5B", size, size, 8, 2, 0, 0, 0)
    rows = (b"\0" + color * size) * size
    return PNG_SIGNATURE + png_chunk(b"IHDR", header) + png_chunk(b"IDAT", zlib.compress(rows)) + png_chunk(b"IEND", b"")


def icns_record(kind, data):
    return kind + struct.pack(">I", 8 + len(data)) + data


def create(root):
    records = (icns_record(b"TOC ", b"") +
               icns_record(b"icp4", png(16, b"\xff\x00\x00")) +
               icns_record(b"icp5", png(32, b"\x00\xff\x00")))
    (root / "input.icns").write_bytes(icns_record(b"icns", records))
    (root / "bad.icns").write_bytes(icns_record(b"icns", b"icp5\x00\x00\x00\x09"))


def verify(root):
    image = (root / "output.png").read_bytes()
    assert image.startswith(PNG_SIGNATURE)
    assert struct.unpack(">2I", image[16:24]) == (32, 32)
    assert image[24] == 8 and image[25] in (2, 6)
    offset = len(PNG_SIGNATURE)
    compressed = bytearray()
    while offset + 12 <= len(image):
        size, kind = struct.unpack(">I4s", image[offset:offset + 8])
        assert size <= len(image) - offset - 12
        if kind == b"IDAT":
            compressed += image[offset + 8:offset + 8 + size]
        offset += 12 + size
    # The first pixel's filter predictors are zero on the first row.
    assert zlib.decompress(compressed)[1:4] == b"\x00\xff\x00"


if __name__ == "__main__":
    {"create": create, "verify": verify}[sys.argv[1]](Path(sys.argv[2]))
