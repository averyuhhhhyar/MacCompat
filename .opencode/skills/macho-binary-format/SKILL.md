---
name: macho-binary-format
description: Inspect Mach-O and universal container headers, load commands, segments, sections, symbols, relocations and code-signing metadata without executing the input.
---

1. Identify the file by its bytes. For a universal container, validate byte order,
   architecture table extent and each slice's offset, size and alignment before
   selecting Intel x86_64. Keep container offsets distinct from slice offsets.
2. Read the selected header and bound its command region. For each command require
   a complete header and a valid, advancing `cmdsize` within the remaining region.
   Bound variable-length arrays and strings by their enclosing command. Separate
   well-formed but unsupported data from malformed input.
3. Check file-backed extents separately from VM ranges: zero-fill sections need not
   occupy file bytes. Check symbol/string tables, relocation counts and link-edit
   blobs within the slice before indexing. Reporting an `LC_CODE_SIGNATURE` extent
   does not authenticate its contents.
4. Compare output for a small, legally redistributable real object with `otool -l`
   on macOS or an available LLVM Mach-O reader. Record fixture origin, expected
   fields and tool version. Add small constructed fixtures for truncated, swapped,
   boundary and unsupported cases; run parser tests under ASan+UBSan.

Primary references: Apple's [Mach-O overview](https://developer.apple.com/library/archive/documentation/Performance/Conceptual/CodeFootprint/Articles/MachOOverview.html),
[XNU Mach-O headers](https://github.com/apple-oss-distributions/xnu/tree/main/EXTERNAL_HEADERS/mach-o)
and [cctools](https://github.com/apple-oss-distributions/cctools). Cite the actual
tag/commit and header for each layout; current source may postdate the target OS.
