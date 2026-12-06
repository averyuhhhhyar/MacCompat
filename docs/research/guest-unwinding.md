# Intel guest unwind metadata

KeyCastr 0.11.1 and Sloth 3.6 previously stopped at Sparkle's strong import of
`_objc_exception_throw`. The unwind change advanced both to `_statfs$INODE64`;
with the [filesystem adapter](host-frameworks.md#libsystem-filesystem-status) they
stop at `_sysctlbyname` before `LC_MAIN`. The Intel KeyCastr Sparkle slice has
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

## Compact record lookup

Pass the section view and the adjusted PC minus the mapped Mach header to
`find_compact_unwind_record`. It searches the version-1 index and the
selected regular or compressed page (common and page-local encodings).
It returns the half-open **encoding range**, which can cover multiple
functions sharing an encoding, plus the raw encoding. Zero is a valid
record indicating no unwind information. An absent section or a PC outside
the directory returns no record. Malformed table reads return an error with
a section-relative offset. Unknown versions and page kinds are unsupported.

The lookup checks the directory and the selected page; it is not an image-wide
validator. It returns the image-relative LSDA (language-specific data area)
and personality **slot** offsets when the selected encoding requires them.
It does not dereference either. The runtime separately validates their mapped
extents, checks the bound slot and interprets the LSDA before use. DWARF
encodings are returned unchanged and are not registered for host unwinding.

Format and lookup references: Darling's pinned LLVM
[encoding header](https://github.com/darlinghq/darling-libunwind/blob/f44643b390f3c8c2ddb52a8f7a1102017d374ff7/libunwind/include/mach-o/compact_unwind_encoding.h#L409-L475)
and [cursor](https://github.com/darlinghq/darling-libunwind/blob/f44643b390f3c8c2ddb52a8f7a1102017d374ff7/libunwind/src/UnwindCursor.hpp#L1615),
both Apache-2.0 WITH LLVM-exception. The upstream cursor reads through its
native address space and resolves pointers. The independent MacCompat reader
operates on a bounded byte span; no upstream code or new dependency is included.

The two CTests above cover both page kinds, sentinel and page boundaries,
invalid indices and truncated tables, and lookups inside three mapped Intel
initializers. An independent static comparison against `llvm-objdump-21
--macho --arch=x86_64 --unwind-info` on KeyCastr's Sparkle matched all 700
start and end offsets and encodings (1,400 boundary PC lookups), all 27 LSDAs,
and personality slot `0x55090`. Neither this comparison nor the fixture
exercises exception propagation.

`macho-initializer.fixture` also links `tests/fixtures/macho_unwind_cleanup.m`
and `tests/fixtures/macho_unwind_catch.m` as separate translation units,
with chained and dyld-info fixups. Each frame has an RBP compact record,
a distinct LSDA in `__gcc_except_tab`, and a personality slot bound to
`___objc_personality_v0`. Neither has a DWARF frame description entry.
This test inspects the dylibs. `objc.compact-exception` executes the same two
translation units in an executable, as described below.

To fuzz the decoder with Clang, use a scratch corpus of little-endian `u32`
PC offsets followed by raw `__unwind_info` bytes. The initial run, seeded
with a synthetic regular page and the compiled tail and Sparkle sections,
completed 100,000 cases with ASan+UBSan:

```sh
clang++-21 -std=c++23 -O1 -g -Ilibs/macho/include -Ilibs/utils/include \
  -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined \
  libs/macho/macho_compact_unwind.cpp libs/macho/tests/macho_compact_unwind_fuzz.cpp \
  -o "$scratch/fuzz"
"$scratch/fuzz" -seed=42 -runs=100000 -max_len=8192 "$scratch/corpus"
```

## Executing a catch-all through `@finally`

`objc.compact-exception` links the two guest frames against the launcher's
export tables. `main` allocates a real `NSObject`, initializes a counter to
zero, and calls `guest_catch`. Clang emits landing pads that enter a catch,
increment the counter, rethrow, end the inner catch and resume unwinding.
The outer catch continues to ordinary guest code. Both `guest_catch` and
`main` check the counter; `main` releases the object. The observed statuses:

```text
fixup_chains: one cleanup, continued after catch, returned 73
no_fixup_chains: one cleanup, continued after catch, returned 73
```

`run_main` prepares host `.eh_frame` records before guest initializers or
`+load`. Each registered range lies inside file-backed `__TEXT,__text`;
the Intel compact encoding gives the RBP-based CFA and the stack locations
of the saved registers. The personality slot must contain the bound host
personality address. Only validated, location-independent copies of the
language-specific tables are published. libgcc performs the two-phase unwind;
the C++ ABI catch stack supports rethrow with no guest argument. The guest
throw adapter retains the object until destruction of its exception payload.
`ExceptionFrames` deregisters the records before releasing their backing
storage, including on early return from launch. Registration is scoped to
the active guest run; detached callbacks outliving it are unsupported.

The supported subset is synchronous throws through LSDA-bearing x86_64 RBP
frames with cleanup actions or terminal catch-all actions. Typed catches,
chained action filters, frameless or intervening non-EH guest frames, DWARF
fallback, foreign exceptions and asynchronous unwinding are unverified or
unsupported. Unsupported records receive no host FDE; a throw requiring
one cannot reliably reach a handler. Limits are 64 KiB per LSDA, 4 MiB for
copied LSDA/FDE payloads and 64 MiB of compact-section rescans per launch.
Exhausting either graph budget publishes no partial frame table.

Darling's pinned [LLVM compact frame restoration](https://github.com/darlinghq/darling-libunwind/blob/f44643b390f3c8c2ddb52a8f7a1102017d374ff7/libunwind/src/CompactUnwinder.hpp)
(Apache-2.0 WITH LLVM-exception) provides the RBP slot rules. Its
[Apple objc4 LP64 exception implementation](https://github.com/darlinghq/darling-objc4/blob/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e/runtime/objc-exception.mm)
(APSL 2.0) retains the object, uses the C++ catch stack and adapts typed
matches through Darwin class metadata. MacCompat uses the host GCC unwinder
and libobjc2's existing retain/release operations; it does not import Apple's
class type-info implementation or forward a Darwin rethrow to libobjc2's
different signature. No third-party source was copied.

**Catch result ABI:** The pinned [objc4 `objc_begin_catch`](https://github.com/darlinghq/darling-objc4/blob/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e/runtime/objc-exception.mm#L609-L617)
returns `__cxa_begin_catch` directly and explicitly says that its return is
not an `id` for `catch (...)`. Both generated landing pads discard `%rax`
after that call. A typed catch binding a guest object would require pointer
adjustment during type matching; unwrapping every begin-catch result is
not the Darwin ABI. The LSDA validator rejects non-null type entries.

With GNUstep and guest fixture builds enabled, reproduce the executable and
negative table tests with `ctest --test-dir BUILD -R '^objc\.(compact-exception|exception-table)$' -V`.
`compat/objc/tests/exception_table_fuzz.cpp` also checks that each accepted
LSDA remains valid at exactly the claimed copy length. A Clang 21 ASan+UBSan
run seeded with the generated cleanup and catch LSDAs completed 200,000 cases.
The parser can be fuzzed without building GNUstep or the guest launcher:

```sh
scratch=$(mktemp -d)
mkdir "$scratch/corpus"
clang++-21 -std=c++23 -O1 -g -Ilibs/utils/include -fsanitize=fuzzer,address,undefined \
    -fno-sanitize-recover=undefined compat/objc/darwin/exception_table.cpp \
    compat/objc/tests/exception_table_fuzz.cpp -o "$scratch/fuzz"
"$scratch/fuzz" -seed=73 -runs=200000 -max_len=8192 "$scratch/corpus"
```
