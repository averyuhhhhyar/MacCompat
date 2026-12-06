# Intel guest unwind metadata

KeyCastr 0.11.1 and Sloth 3.6 currently stop at Sparkle's strong import of
`_objc_exception_throw` before `LC_MAIN`. The Intel KeyCastr Sparkle slice has
27 LSDA descriptors in `__TEXT,__unwind_info`, and binds
`___objc_personality_v0` and `__Unwind_Resume`. This is static evidence, not
an observed throw or catch.

## Lookup contract

Darling's pinned [dyld `ImageLoaderMachO.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/src/ImageLoaderMachO.cpp#L1826-L1843)
(Apple APSL 2.0) returns a mapped Mach header and the address and size of
each of the image's compact and DWARF unwind sections. Its pinned
[LLVM libunwind cursor](https://github.com/darlinghq/darling-libunwind/blob/f44643b390f3c8c2ddb52a8f7a1102017d374ff7/libunwind/src/UnwindCursor.hpp#L1953-L1974)
(Apache-2.0 with LLVM exception) adjusts saved return addresses before
asking dyld for that metadata. Neither implementation can be used directly
with MacCompat's private anonymous mappings and `BoundGraph` ownership.
MacCompat uses its own validated segment and section records; no source
was copied.

`BoundGraph::find_unwind_sections` maps a host instruction address to its
image, then returns borrowed spans for `__TEXT,__unwind_info` and
`__TEXT,__eh_frame`. File-backed executable segment bounds exclude
non-executable segments, host provider placeholders, holes, and page
padding. A match does not distinguish instructions from data inside an
executable segment. The lookup checks that `__TEXT` backs the mapped
header and that each returned section's file and VM offsets agree.
Invalid output ranges report a container-relative error. The caller owns
return-address adjustment and must keep the graph and its mappings live.

The SDK-free `macho-initializer.fixture` uses Clang 21 and `ld64.lld-21`
to generate an Intel dylib graph. Its lookup test checks both section
views for each dependency against the original file bytes, and checks
that their writable data addresses do not select an unwind image. LLVM
also reports both sections in the generated tail dylib; the compact
section starts with a version-1 table. `macho-inspector.unit` checks a
missing section, the last file-backed byte, unmapped holes, page padding,
and inconsistent section offsets. Run both tests with fixture builds
enabled using `ctest --test-dir BUILD -R '^macho-(inspector\.unit|initializer\.fixture)$'`.

This API supplies metadata ranges only. No compact unwind record decoder,
guest frame restoration, personality dispatch, or exception runtime is
installed. It does not change what apps can bind or which guest code can
execute.
