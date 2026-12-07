# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import struct
import subprocess
import sys


def data_sections(image):
    magic, cpu, _, _, count = struct.unpack_from("<5I", image)
    assert (magic, cpu) == (0xFEEDFACF, 0x01000007)
    command = 32
    for _ in range(count):
        kind, size = struct.unpack_from("<II", image, command)
        if kind == 0x19 and image[command + 8:command + 24].rstrip(b"\0") == b"__DATA":
            nsects, = struct.unpack_from("<I", image, command + 64)
            assert size == 72 + 80 * nsects
            for header in range(command + 72, command + size, 80):
                name = image[header:header + 16].rstrip(b"\0").decode("ascii")
                yield name, header
        command += size


def cases(image):
    sections = dict(data_sections(image))
    regular = sections["__thread_data"]
    zerofill = sections["__thread_bss"]
    descriptors = sections["__thread_vars"]
    data_addr, data_size, data_file = struct.unpack_from("<QQI", image, regular + 32)
    zero_addr, zero_size, zero_file = struct.unpack_from("<QQI", image, zerofill + 32)
    desc_size, desc_file = struct.unpack_from("<QI", image, descriptors + 40)
    assert desc_size == 2 * 24 and data_size == 1 and zero_size == 3 and zero_file == 0
    zero_start = zero_addr - data_addr
    assert zero_start > data_size

    # Identify the descriptor for the zero-filled array by its linked offset.
    records = range(desc_file, desc_file + desc_size, 24)
    key_offsets = [struct.unpack_from("<QQ", image, record + 8) for record in records]
    assert sorted(key_offsets) == [(0, 0), (0, zero_start)]
    zero_descriptor = records[key_offsets.index((0, zero_start))]
    template_end = zero_start + zero_size
    bad_descriptor = "invalid TLV descriptor thunk, key or offset"
    bad_alignment = "invalid TLV section alignment or descriptor size"
    bad_backing = "TLV section is outside its file backing"

    def patch(fmt, at, value):
        copy = bytearray(image)
        struct.pack_into(fmt, copy, at, value)
        return copy

    yield "control", image, None
    yield "last template byte", patch("<Q", zero_descriptor + 16, template_end - 1), None
    yield "one past template", patch("<Q", zero_descriptor + 16, template_end), bad_descriptor
    yield ("offset in padding", patch("<Q", zero_descriptor + 16, zero_start - 1),
           "TLV descriptor offset is in template padding")
    yield "preinitialized key", patch("<Q", zero_descriptor + 8, 1), bad_descriptor

    # A different real libSystem import of the same length keeps both encodings intact.
    marker, other = b"__tlv_bootstrap\0", b"__Block_release\0"
    assert len(marker) == len(other) and marker in image
    yield "wrong bound thunk", image.replace(marker, other), bad_descriptor

    yield "partial descriptor", patch("<Q", descriptors + 40, desc_size - 1), bad_alignment
    yield "descriptor file offset", patch("<I", descriptors + 48, desc_file + 1), bad_backing
    yield "regular file offset", patch("<I", regular + 48, data_file + 1), bad_backing
    yield "misaligned zerofill", patch("<Q", zerofill + 32, zero_addr + 1), bad_alignment
    yield ("zerofill file offset", patch("<I", zerofill + 48, data_file),
           "TLV zerofill section declares file contents")

    # Describe the initialized byte as zerofill; its backing still contains 0x51.
    assert image[data_file] == 0x51
    nonzero = patch("<I", regular + 64, 0x12)
    struct.pack_into("<I", nonzero, regular + 48, 0)
    yield "nonzero zerofill", nonzero, "nonzero mapped bytes in TLV zerofill section"

    yield ("ordinary data in template", patch("<Q", sections["__common"] + 32, data_addr + data_size),
           "another section overlaps the TLV layout")
    yield ("unnecessary template gap", patch("<I", zerofill + 52, 0),
           "TLV template sections overlap or are not contiguous")
    flags, = struct.unpack_from("<I", image, 24)
    assert flags & 0x00800000
    yield ("missing descriptor flag", patch("<I", 24, flags & ~0x00800000),
           "MH_HAS_TLV_DESCRIPTORS does not match descriptor sections")
    # Reclassify an actual, rebased constructor pointer as S_THREAD_LOCAL_INIT_FUNCTION_POINTERS.
    yield ("TLS initializer", patch("<I", sections["__tlv_probe"] + 64, 0x15),
           "TLV initializer functions are unsupported")
    yield ("cross-image TLS pointer", patch("<I", sections["__tlv_probe"] + 64, 0x14),
           "cross-image TLV pointers are unsupported")


def check(launcher, path, fixups):
    candidate = path.with_name("Candidate")
    for name, image, diagnostic in cases(path.read_bytes()):
        candidate.write_bytes(image)
        result = subprocess.run([launcher, candidate], capture_output=True, timeout=8)
        log = result.stderr.decode(errors="replace")
        if diagnostic is None:
            passed = (result.returncode == 73 and result.stdout == b"dependency\nctor\nmain\n"
                      and "guest main returned 73" in log)
        else:
            passed = (result.returncode == 1 and result.stdout == b"" and diagnostic in log
                      and "at LC_MAIN" not in log and "guest main returned" not in log)
        if not passed:
            raise SystemExit(f"{fixups}, {name}: expected {diagnostic or 'guest status 73'}, "
                             f"got status {result.returncode}, stdout {result.stdout!r}\n{log}")


if __name__ == "__main__":
    check(sys.argv[1], Path(sys.argv[2]), sys.argv[3])
