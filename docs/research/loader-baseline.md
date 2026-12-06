# Intel Mach-O loader baseline

> **Status, 2026-12-05.** The loader sections of this document describe current
> code. The sections about the fixture Objective-C registry, the ColorWindow
> and bridge fixtures, the project's CoreFoundation, AppKit and CoreGraphics
> subsets, the software renderer and the SDL window backend describe code
> that has been removed in favor of the vendored GNUstep libraries; see
> [host images](host-frameworks.md#removed-predecessors). They are kept as a
> record of what was tested and of the Darling sources consulted.

## What the inspector proves

The inspector reports the image UUID, dynamic-linker path, ordered `LC_RPATH`
strings, dylib timestamps and packed versions, and slice-relative extents of
`LC_DYLD_CHAINED_FIXUPS` and `LC_DYLD_EXPORTS_TRIE`. Embedded path strings must
start outside the fixed command fields and terminate inside the command.
The inspector CLI checks dyld data extents against the selected slice.
The library APIs below decode fixups and look up exports separately.

### Segment mapping

`logic_compat::macho::map_image` stages a verified Intel executable, dylib,
or bundle in a move-only Linux mapping. It selects the same slice as the
inspector and checks segment size, rounding, overlap and protection bits before
reserving memory. Its 512 MiB limit applies to the full rounded span, including
gaps and excluding `__PAGEZERO`. File bytes are copied from the selected slice;
partially backed pages and BSS remain zero-filled. The mapper translates guest
initial permissions into host protections; gaps stay inaccessible.
`__PAGEZERO` is validated and omitted from the relocated reservation, so it
does not protect the host's low addresses.

The API exposes a borrowed host base and a preferred guest base with a uniform
address delta. It never enters the image. Absolute placement, decryption,
shared-cache images, write+execute segments, overlapping host
pages, and post-fixup `SG_READ_ONLY` sealing are outside this stage. The mapping
tests check actual host permissions and force a protection failure while
finalizing the second segment, verifying that both regions are unmapped.
The Release mapper also staged the SDK-free linked dylib below: guest base
`0x0`, rounded span `0x3000`, with the Mach-O magic at the returned host base.

### Chained rebase mode

Opt in with `map_image(bytes, MappingMode::chained_rebases)`. The mapper decodes
version-zero `LC_DYLD_CHAINED_FIXUPS` from `__LINKEDIT` before allocating the
mapping. It supports `DYLD_CHAINED_PTR_64` (preferred VM address) and
`DYLD_CHAINED_PTR_64_OFFSET` (image-relative address), with 4 KiB and 16 KiB
chain pages. Offsets, tables, record overlap, pointer extents, reserved bits
and target ranges are checked. Chains cannot run off their own page or enter
zero-fill storage, and rebase destinations must be within declared segment VM
ranges. The write set is capped at 1,048,576 entries.

Only import-free images can be mapped in this mode. The top byte of a generic
64-bit rebase is preserved in the relocated word, separately from range
validation of the image-relative target. Such a tagged word is not accepted
as a callable initializer. Bind entries and other pointer formats return an
unsupported-fixups error; malformed locations
fail before any mapping is created. Writes occur while the destination is
writable, before applying initial permissions. The one-argument API still
returns raw, unmodified image bytes. Controlled tests compare the actual
host pointer values for both formats and exercise malformed chain rejection.

`tests/fixtures/macho_rebase_probe.c` builds without an SDK using the commands
below (substitute this source and use `librebase.dylib` as output). LLVM
identified the generated dylib's format as `DYLD_CHAINED_PTR_64`, with a
single slot at `__DATA+8`. A Release probe verified the slot at host base
`+0x1008` was rewritten to host base `+0x1000`, where the target value was 42.
The Intel Logic executable instead records
`DYLD_CHAINED_PTR_64_OFFSET`, 16 KiB pages, and 5,773 imports. Its bind records
must be implemented before it can use the relocated mapping path.

### Chained import and bind inspection

`inspect_chained_fixups` in `libs/macho/include/logic_compat/macho/fixups.hpp` reports
all three import-table encodings for uncompressed symbol pools, together
with decoded Intel 64-bit bind slots and rebases. Bind locations are relative
to the preferred `__TEXT` address. Import indexes, signed library ordinals,
weak flags, table addends, and unsigned slot addends are kept separate. The
decoder checks ordinal and table bounds, reserved bits, NUL termination and
chain extents. It caps imports at 1,048,576 entries, symbol names at 4096
bytes each and 16 MiB total, and bind slots plus rebases at 1,048,576 entries.
Binding, environment-dependent lookup and compressed symbol pools are outside
this step.

With Clang and LLD 21.1.8, compile `tests/fixtures/macho_bind_provider.c` and
`tests/fixtures/macho_bind_consumer.c` using `-target x86_64-apple-macos13 -c`.
Link each using `ld64.lld -arch x86_64 -platform_version macos 13.0 13.0 -dylib`
and `-install_name @rpath/libprovider.dylib` or
`-install_name @rpath/libconsumer.dylib` respectively; include the provider
dylib on the consumer's link line. No Apple SDK is required. LLVM's
`llvm-otool -L -chained_fixups` identifies the consumer's dependency and
format-2 import table. An ASan+UBSan API probe verified:

| Image offset | Symbol | Library ordinal | Weak | Table addend | Slot addend |
|---:|---|---:|---|---:|---:|
| `0x1000` | `_maccompat_strong_data` | 1 | no | 0 | 7 |
| `0x1008` | `_maccompat_strong_data` | 1 | no | 300 | 0 |
| `0x1010` | `_maccompat_weak_data` | 1 | yes | 0 | 0 |

Changing the first bind index to 3 was rejected at file offset `0x1000`.
Unit fixtures also cover the other import formats, negative table addends,
special library ordinals and malformed table and string cases. The same
ASan+UBSan probe decoded the Intel Logic executable to 5,773 imports,
46,730 binds and 337,391 rebases without resolving or writing any pointers.

### Dyld-info rebase and bind opcodes

Intel images linked for macOS 11 or earlier carry `LC_DYLD_INFO` or
`LC_DYLD_INFO_ONLY` opcode streams instead of chained fixups. The inspector
reports the five table extents as `Inspection::dyld_info`. `inspect_fixups`
in `libs/macho/include/logic_compat/macho/fixups.hpp` decodes either encoding into the
same import, bind and rebase records, so mapping, graph binding, initializer
planning and Objective-C import snapshots are shared. `macho-inspect
--fixups FILE` prints the decoded records.

The decoder accepts every pointer rebase opcode, every bind opcode except
`BIND_OPCODE_THREADED`, immediate, ULEB and special library ordinals, signed
addends and the weak-import flag. Segment offsets wrap modulo 2^64 as the
linker relies on that to move backwards. A rebase target is read from the
slot on disk. Lazy-bind entries are decoded past each terminator and bound
with everything else before any guest code runs; a lazy bind replaces the
rebase that pointed its slot at the stub helper. `dyld_stub_binder` must
still resolve, but is never called.

Deliberate limits, all reported as errors rather than skipped:

* A non-empty weak-bind table is unsupported. Weak-definition coalescing
  across images (C++ inline functions, `operator new` replacement) is not
  implemented.
* Only pointer fixups are accepted; text-relative types are rejected.
* Every fixup must lie in the file-backed part of a writable, non-executable
  segment. dyld only bounds fixups by the segment's VM size.
* A rebase target must lie inside one of the image's segments.
* Duplicate or partially overlapping fixups are malformed. Special ordinals
  decode, but binding still rejects them.
* The same one-million fixup and 16 MiB name limits as chained fixups apply.

Unit tests in `libs/macho/tests/macho_dyld_info_test.cpp` build images byte by
byte: every rebase opcode, bind opcodes with a wrapping offset and import
deduplication, lazy entries, 31 rejected streams checked by error code and
message, inspector validation of the command, and a two-image graph whose
provider exports through dyld-info. That graph checks the applied rebase,
bind with addend, lazy bind, zeroed missing weak import and an untouched
neighbouring slot in mapped memory.

`tests/fixtures/build_color_window.sh … legacy-fixups` links ColorWindow
and all four providers with `-no_fixup_chains`. The executable has 35
rebases, 13 binds and 15 lazy binds through stubs. `macho-run.color-window`
runs it under the external X11 observer with the PID check: both
64,000-pixel frames, `DestroyNotify` and exit 0 passed under ASan+UBSan with
leak detection, in CTest and with the `BUILD_TESTING=OFF` launcher.

Three scratch decoders checked that these tests depend on the behavior.
Skipping the lazy table left the stubs pointing at the helper: the guest
reached the trapping `dyld_stub_binder` and the launcher died with SIGILL.
Offsetting every rebase target by 8 failed Objective-C registration before
guest code ran. Ignoring the scaled skip of
`BIND_OPCODE_DO_BIND_ADD_ADDR_IMM_SCALED` still passed the GUI run, because
LLD does not emit that opcode here, and failed the unit test.

`scripts/compare-dyld-info.py` compares `macho-inspect --fixups` with
`llvm-objdump-21 --rebase --bind --lazy-bind` and `llvm-nm-21 -m`. The
opt-in `macho-inspector.dyld-info-oracle` CTest runs it on the five legacy
ColorWindow images. It also matched by hand on 24 Intel images from
three independently built applications (49,050 rebases, 10,064 binds); see
the [independent application trace](independent-gui-app.md). None of those
images has a weak-bind table, so that rejection is covered by unit tests only.

The GUI ASan+UBSan suite passed 9/9 (6.20 s); dev, ASan+UBSan, TSan,
release-with-debug-information and release passed 5/5. Rebuilding after touching `macho_dyld_info.cpp` took
1.06 s in Debug with ccache disabled. The GUI sanitizer rebuild of the
loader and its dependents took 8.36 s.

### Host images

`bind_graph` can satisfy a load command from a `HostImage`, a table of host
addresses, when no file for the install name exists under the root. See
[host-frameworks.md](host-frameworks.md). Unit tests cover binding with
addends, a missing strong and weak symbol, the size bound on addends,
duplicate images, file precedence and the generated text stub.

### Export lookup

`lookup_export` in `libs/macho/include/logic_compat/macho/exports.hpp` looks up exact
symbol names in `LC_DYLD_EXPORTS_TRIE`. It parses bounded ULEB128 values and
NUL-terminated edges, validates visited node extents, rejects cycles and
ambiguous matches, and decodes terminal metadata within each terminal's
declared size. It distinguishes an absent symbol from malformed or unsupported
data. It reports a re-export's ordinal and imported name without traversing
dependencies. An image without that command can supply the same trie through
the export table of `LC_DYLD_INFO`; an image with both is rejected.
Target-address checks, resolver invocation and whole-trie validation are
outside this API.

An ASan+UBSan probe compared all exported names and values in the two-dylib
fixture against `llvm-objdump-21 --macho --exports-trie`:

| Image | Symbol | Image offset |
|---|---|---:|
| Provider | `_maccompat_strong_data` | `0x1000` |
| Provider | `_maccompat_weak_data` | `0x1400` |
| Consumer | `_maccompat_inline_bind` | `0x1000` |
| Consumer | `_maccompat_table_bind` | `0x1008` |
| Consumer | `_maccompat_weak_bind` | `0x1010` |

### Explicit-provider binding

`map_provider` and `bind_image` in `libs/macho/include/logic_compat/macho/binding.hpp`
stage the controlled two-dylib case. The provider must have an install name,
no dependencies or chained imports, and a modern export trie. The consumer
must have one regular or weak dependency whose name matches that install name.
Binding resolves ordinal 1 against the provider's trie, then applies the
table and inline addends within the export's mapped segment. The binder
resolves imports before staging the consumer, writes bind slots alongside
rebases, and applies the original segment protections afterward. The result
owns both mappings, and a failed bind leaves the supplied provider available.

ASan+UBSan verified the existing SDK-free consumer against the original
provider and against two replacements with the same install name. The
replacements were built from the same source by omitting the definition of
one exported array at a time:

| Provider variant | Observed result |
|---|---|
| Both symbols | Consumer slots `0x1000` and `0x1008` point at provider `0x1000` plus `7` and `300`; slot `0x1010` points at provider `0x1400`. |
| Weak symbol omitted | The two strong slots still resolve; slot `0x1010` is null. |
| Strong symbol omitted | Returns `unresolved_symbol` for `_maccompat_strong_data`. |

Additional tests cover a negative table addend, an out-of-segment result,
provider identity mismatch and retry after a missing strong symbol. The scope
is direct, regular exports. Special ordinals, dependency path search, recursive
loading, re-exports, thread-local exports, resolvers, weak coalescing, and
addends on missing weak symbols remain unsupported. No guest code ran.

### Dependency discovery

`discover_dependencies(entry, allowed_root)` in
`libs/macho/include/logic_compat/macho/dependencies.hpp` reads the Intel metadata of
each reachable dylib. `@loader_path` uses the owning image's directory.
`@rpath` searches the requester's run paths before its ancestors', preserving
load-command order. A run-path entry with `@loader_path` uses the directory of
the image that declared it. The graph returns one node per canonical file and
an ordered edge list for each image, including each edge's original path and
weak flag. Active cycles and missing required dependencies produce
distinct errors. An absent weak provider keeps its edge and ordinal but
has no `image_index`. File and host providers still resolve in the
usual order.

For each file it checks the container and architecture headers (up to 256
entries), then reads at most 64 MiB of **selected slice** data. Padding and
other architectures' payloads do not consume the source budget. File offsets
in inspections and diagnostics still refer to the original container;
`inspect_file`'s explicit `maximum_file_bytes` still limits the whole file.
Discovery caps images at 64, depth at
32 images, edges at 1,024, run paths at 64 per image, and candidate probes at
8,192. Canonical files must be within the supplied root. This checks
containment for a stable on-disk fixture, not hostile concurrent filesystem
changes. The discovery subset handles regular and weak loads, absolute
paths, `@loader_path`, and `@rpath`. For an executable graph, `@executable_path`
anchors both load names and run paths to the canonical main image's directory,
including references declared in its dependencies. Dylib-only inspection has
no main executable. The resolver does not implement re-export and upward edges, environment overrides, or
the shared cache. Discovery by itself does not map or bind images.

The SDK-free three-dylib fixture uses `tests/fixtures/macho_probe.c` as the
object for all three dylibs. Build with the same Clang/LLD target and platform
options as above. Link from leaf to root, using `-needed_library` with each
child's file path and the following install names and run paths:

| File relative to bundle | Install name | Run path | Child |
|---|---|---|---|
| `lib/libtail.dylib` | `@rpath/libtail.dylib` | — | — |
| `sub/libmiddle.dylib` | `@loader_path/sub/libmiddle.dylib` | `@loader_path/missing` | Tail |
| `libroot.dylib` | `@loader_path/../libroot.dylib` | `@loader_path/lib` | Middle |

LLVM verified the declared dependencies. An ASan+UBSan probe discovered all
three files, finding the tail via the root's inherited run path after the
middle path missed. Removing the tail returned `missing_dependency` at the
middle image. Relinking the middle with the root as its child returned
`dependency_cycle`. Focused tests also verify requester-first precedence,
canonical alias deduplication, out-of-root symlink rejection, and the bounds.

### Graph binding

`bind_graph(entry, allowed_root)` fingerprints the validated inputs during
discovery and releases the slice before visiting the next image. In staging
order it opens the image under the same directory authority, checks the
fingerprint (file length, container and architecture-header reads, and
selected bytes), then decodes and maps from that same owned buffer.
Size and bytes come from the same descriptor; an input changed between
passes is rejected. For each image, positive
library ordinals select its own dependency edges in load-command order.
The resolver uses the selected provider's export trie; it never falls back
to another image with the same symbol. Each canonical image is staged once.
The returned `BoundGraph` owns the mappings, indexed by the discovery graph.
On failure, all staged mappings are released before returning an error
containing the failing image path. The live slices and original provider
tries cost at most 128 MiB. If there is no room for both the active source
and a trie copy, the binder keeps the span in its existing slice and
charges the whole retained allocation. A trie is released after its last
consumer; a graph may therefore span more than
128 MiB of input files. The per-image limit remains 64 MiB. Inspections and
Objective-C import records have a separate 128 MiB accounting limit, and
mapped spans total at most 512 MiB. These are not process RSS limits. Graph
discovery and explicit single-provider binding remain available independently.

The SDK-free fixtures `tests/fixtures/macho_graph_{tail,middle,root}.c` use
the Intel Clang/LLD commands above. Give the tail the install name
`@rpath/graph_tail.dylib` and place it under `lib/`. Link the middle against
the tail with install name `@loader_path/sub/graph_middle.dylib` and place
it under `sub/`. Link the root against the tail **then** the middle, with
`-rpath @loader_path/lib`. LLVM reported root ordinals 1 (tail) and 2
(middle), and middle ordinal 1 (tail). ASan+UBSan verified these slots:

| Consumer slot | Resolved host pointer |
|---|---|
| Root `+0x1000` | Tail base `+0x1005` |
| Root `+0x1008` | Middle base `+0x2007` |
| Middle `+0x1000` | Tail base `+0x1003` |

Relinking the middle without `_maccompat_graph_middle` kept its import of
the tail but made the root fail with `unresolved_symbol`. A test probe
recorded 12 protection transitions during provider staging; every
recorded address was unmapped on return. The fixture did not run code.
At that stage the binder was limited to modern chained fixups and direct
regular exports. Initializers, dyld-info opcodes and absent weak libraries
are covered separately.

### Missing weak libraries

For `LC_LOAD_WEAK_DYLIB`, discovery tolerates only a missing provider.
A present but malformed file, an out-of-root provider, and other I/O or
resolution errors still fail. Absent providers have no mapping and are
skipped by initializer and Objective-C registration traversal.

Binding an ordinary positive ordinal to an absent provider writes zero
only for a weak import with zero addends. A strong import targeting the
same ordinal is an unresolved-symbol error. This is separate from
weak-definition coalescing and from `libcompression` deferral, where any
import is rejected.

The graph tests check the preserved ordinal, zeroed slot, rejected
strong import and existing containment checks. `launch.fixture` links a
weak data reference and a following required library in both chained
and dyld-info formats. The weak reference sees the provider's initialized
value when present and evaluates to null when absent; the following
`getpid` import still works. A required load of the same missing file
fails.

### Initializer discovery

`BoundGraph::initializers()` returns a metadata plan captured at bind time,
ordered dependency-first with each image visited once. It reads sections of
type `S_MOD_INIT_FUNC_POINTERS` (`__mod_init_func`) before
`S_INIT_FUNC_OFFSETS` (`__init_offsets`), preserving order within each table
and section type. The plan contains image indices and image-relative offsets.
Pointer slots must have local chained rebases and match their mapped pointer
values. Offset tables must be read-only with no overlapping fixups. Section
bytes must be aligned, readable and file-backed; targets must point inside
file-backed executable ranges. The graph plan is capped at 65,536 entries.
Malformed or unsupported initializer metadata returns a plan error without
invalidating the already-bound mappings.

Compile the three SDK-free graph fixture sources with
`-DMACCOMPAT_GRAPH_INITIALIZERS` and link as above with `-fixup_chains`.
LLD 21.1.8 automatically emits initializer offset tables when chained
fixups are enabled. An ASan+UBSan probe matched the planned offsets against
LLVM's reported sections and the initializer symbols in the original
metadata-only fixture variant, in this order:

| Image | Initializer offset |
|---|---:|
| Tail | `0x3c0` |
| Middle | `0x490` |
| Root | `0x4e0` |

The fixture's side-effect sentinels stayed at `42`, `17` and `19`.
Deterministic unit fixtures additionally exercise rebased pointer tables,
a shared dependency, a pointer without a local rebase, invalid file offsets,
writable offset tables and non-executable targets. Legacy `LC_ROUTINES`
and Objective-C `+load` remain unsupported.

### Fixture initializer execution

The opt-in `macho-initializer.fixture` CTest test cross-links the three
project-owned dylibs in a fresh temporary directory with Clang and Mach-O
LLD. No Apple SDK is needed. It invokes only those fixture initializers
in a re-executed GoogleTest child, after comparing the complete plan with
the fixture's three named initializer symbols. This is process-level crash
isolation for a trusted fixture, not a sandbox for arbitrary Mach-O.

The fixture verifies the five Intel calling-convention arguments with
synthetic values. Starting from `42,17,19`, the child checks the complete
state after each call: `43,17,19`, `43,18,19`, then `43,18,20`. The middle
and root also read their predecessors' sentinels through the graph's
bound imports. A copied fixture with the root's initializer offset
corrupted is rejected before the first call, even though its providers'
initializer metadata is valid. All three sentinels stay unchanged.

```sh
cmake --preset asan -B build/asan-guest-fixture \
    -DLOGIC_TEST_GUEST_INITIALIZERS=ON
cmake --build build/asan-guest-fixture
ASAN_OPTIONS=exitcode=86 UBSAN_OPTIONS=halt_on_error=1:exitcode=86 \
    ctest --test-dir build/asan-guest-fixture -V -R '^macho-initializer.fixture$'
```

Set `LOGIC_FIXTURE_LD64` to the path to `ld64.lld` if it is outside `PATH`.
The host loader and harness are instrumented in this run; the SDK-free
guest fixture code is not. Both child cases also pass in an optimized
Release host build. The library provides metadata plans and leaves invocation
to the test harness.

### Fixture `LC_MAIN` execution

The same opt-in test also links `graph_main` as an Intel Mach-O executable
with `-e _maccompat_fixture_main -fixup_chains`, using the two fixture dylibs.
It needs no Apple SDK or libSystem. `BoundGraph::main_entry()` reports the
image-relative target and requested stack size for executable roots. It
requires an unambiguous `LC_MAIN` without `LC_UNIXTHREAD` and checks that the
target lies in a file-backed instruction section of an executable segment.
Dylib roots have no main entry. An invalid entry does not invalidate the
mapping or the separate initializer plan.

The test child matches the validated entry to the fixture symbol before
invoking any guest code. After the three initializers finish, it calls the
entry with synthetic `argc`, `argv`, `envp` and Apple arguments on the host
stack. The entry checks its four arguments and observes the initialized
dependency state through bound imports. It changes the root sentinel to
`21` and returns `73`; GoogleTest verifies that actual child exit status.
A copy whose `LC_MAIN` points into the mapped Mach-O header rejects startup
before calling any initializer, leaving `42,17,19` unchanged.

This is fixture startup inside an existing Linux process. The test does not
load the declared `/usr/lib/dyld`, create a Darwin stack, run terminators,
provide Darwin runtime services, or start Logic Pro.

### Host-backed Darwin `getpid` fixture

`logic_darwin` provides the signed 32-bit C ABI adapter
`logic_compat_darwin_getpid()`, which returns the calling Linux process's
PID without a project-side cache. In the opt-in test, a separately linked
Mach-O fixture dylib exports `_getpid`. The ordinary chained binder resolves
the SDK-free executable's import to that export. Before startup, the test
child installs the host adapter's function pointer into the fixture
provider's single writable callback slot. The test verifies the slot size
and mapped permissions before writing it.

The executable stores the PID after its dependency initializers and
`LC_MAIN` argument checks. Under ASan+UBSan, the guest result matched
`getpid()` in the re-executed Linux child and differed from `getppid()`.
For example, the guest and child both reported `577502`, with `577497` as
the parent PID. This uses the command in the fixture initializer section
above. It does not provide a general host-symbol resolver, Darwin syscall
dispatch or fork semantics.

#### Optional libSystem provider for GUI apps

The `libsystem` variant of `tests/fixtures/build_color_window.sh` links a
separate ColorWindow against `/usr/lib/libSystem.B.dylib` as well as AppKit,
CoreGraphics and libobjc. The project's libSystem provider exports `_getpid`
and uses the same signed 32-bit adapter as the earlier fixture. The launcher
installs the callback in a validated writable export before guest initialization.
All four dependencies must be direct, strong, distinct leaf images under the
explicit root. Omitting libSystem from the guest's load commands preserves
the three-provider launch path.

On each draw the guest encodes the low and high 16 bits of `getpid()` into
two bottom-row pixels. The observer receives the actual launcher PID from
the parent shell and finds the window using `_NET_WM_PID`. It decodes both
words from X11 readback and compares the full value on both frames; the
expected PID is never passed to the guest. The remaining pixels still check
the quadrant colors and repaint. No libSystem re-export graph, process
globals, general syscall layer, or additional APIs are supplied.

Direct verification with the `BUILD_TESTING=OFF` launcher under Xvfb and
ASan+UBSan with leak detection decoded PID `824713` on both frames. All
64,000 pixels matched each time; the observer received `DestroyNotify`,
and both processes exited 0. Removing libSystem caused a missing-dependency
error before `LC_MAIN`. The combined GUI suite passed 6/6 CTest targets.

### Host-backed Darwin `write` fixture

`logic_darwin` exposes a signed 64-bit write result and a thread-local Darwin
errno slot through `compat/darwin/include/logic_compat/darwin/io.hpp`. It performs one
Linux write on the host descriptor, returns the actual byte count on
success, and returns `-1` with translated Darwin errno on failure. Success
leaves the guest errno slot unchanged; the adapter preserves the caller's
Linux errno. This subset maps common write errors and reports Darwin `EIO`
for unrecognized host errors. It inherits Linux descriptor and signal
behavior; Darwin cancellation and descriptor virtualization are outside scope.

The opt-in fixture binds Mach-O `_write` and `___error` imports to a
project-owned dylib whose two callback slots are supplied by the dedicated
test child. Under ASan+UBSan, the child read the exact 16-byte payload
`maccompat write\n` from a pipe. Guest writes to descriptor `-1` and a full
nonblocking pipe returned `-1` with Darwin `EBADF` (`9`) and `EAGAIN`
(`35`), respectively. Linux `EAGAIN` is `11` on the tested host. A
successful write also left the guest's preset errno unchanged, and a
host-side test verified the separate Linux errno slot was preserved.

### Objective-C fixture dispatch

`logic_objc` supplies bounded, serial C ABI adapters for dynamically
allocated root classes, class registration and name lookup, selector
interning, and instance lifetime. The fixture Mach-O dylib exposes the
corresponding Objective-C imports and a narrow `_objc_msgSend` for a single
dispatch shape: one 64-bit unsigned result and two pointer arguments
(`self` and `_cmd`). The SDK-free `.m` fixture calls that symbol through a
typed declaration and checks the Clang type encoding. It does not depend
on image metadata registration or compiler-generated selector references.

Under ASan+UBSan, the fixture created and registered `MaccompatFixtureRoot`,
interned `answer`, installed a method, and sent it to a new instance.
The method verified the receiver and selector and returned
`0x0123456789abcdef`. The fixture rejected a `double` method encoding,
verified that a checked send for the missing method failed without
changing the output, then disposed of the object and class. The production
adapter does not provide general message forwarding. In this fixture
bridge, an unchecked unsupported send traps rather than silently returning
a value.

The subset relies on opaque handles and serialized use. Metaclasses,
general subclass behavior, variadic dispatch, ARC, forwarding, and Foundation
remain unsupported. The static image subset below reuses this messenger.

### Guest autorelease pools

Clang's SDK-free Intel `@autoreleasepool` blocks import
`_objc_autoreleasePoolPush` and `_objc_autoreleasePoolPop`; the fixture calls
`_objc_autorelease` explicitly to enqueue objects. `llvm-nm-21 --arch=x86_64
-um` on the `pools` variant of ColorWindow identifies all three imports from
libobjc. The provider uses a separate callback table, so installing it does
not change the layout of older Objective-C providers.

The nested fixture observed zero releases before the inner pop. That pop
sent `release` to the second inner object, then to the object it enqueued
during its callback, then to the first inner object. The outer object still
answered `0x0123456789abcdef` before its own pool drained. Its release was
fourth; all four objects were disposed and their class could be removed.
The standalone `pools` ColorWindow additionally defers `NSWindow` release,
checks that the receiver slot is still occupied inside the pool and that it
can allocate another window after pop, and uses the normal external X11 oracle.

The bounded thread-local stack supports 64 active boundaries and 1,024
pending releases per thread. Tokens are thread-affine and single-use;
popping a valid ancestor drains its younger pools first. Nil passes through.
Pop sends a deferred release through the same ownership path as an explicit
`objc_release`. Enqueuing without a pool, invalid tokens, capacity overflow,
or an unbalanced pool left by a release callback abort. Threads must drain
their pools before exiting. There is no
implicit pool, tagged-pointer handling, custom `-autorelease` override,
ARC return-value optimization. Weak references on supported counted objects
are described [below](#zeroing-weak-slots).

All seven GUI CTest targets passed with ASan+UBSan and leak detection,
including the nested guest and three host pool tests. Non-GUI dev,
ASan+UBSan and TSan each passed 5/5; the release guest suite passed 6/6.

### Retained objects across pool and callback boundaries

Apple's [manual ownership policy](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/MemoryMgmt/Articles/mmRules.html)
distinguishes acquisition by retain, relinquishing an owned reference by
release, and deferring a release with autorelease. No Intel macOS reference
execution was run for this milestone.

The Intel fixture allocates a counted object with a guest `answer` method
and typed `dealloc` callback. Inside `@autoreleasepool` it calls
`objc_retain` and `objc_autorelease`, checking that both return the original
object. It checks for zero deallocations immediately after pool pop; the
class must still be registered and the receiver must still answer. Its
explicit final `objc_release` must call `dealloc` once with that receiver
and selector and make the class eligible for removal.

Instances start at +1. Final release reserves the slot until any inherited
`dealloc` finishes, so a callback cannot dispose and reallocate the same
slot or resurrect the receiver. Classes with a custom `release` keep their
existing callback semantics; default retain is rejected for custom
retain/release classes, including the current window implementation.
`object_dispose` remains explicit destruction outside a final-release
callback. Stale pointers cannot be recognized after their slot is reused.

The `pools` ColorWindow variant exercises the same imported ownership calls
with an AppKit event: `keyDown:` retains the event, AppKit relinquishes its
own reference when the callback returns, and the subsequent draw checks
its Space key code before releasing it. The libobjc provider uses a separate
ownership callback table without changing older tables' layout.

The combined GUI suite passed 7/7 under ASan+UBSan with leak detection.
A `BUILD_TESTING=OFF` launcher ran the retained-event variant directly:
the observer verified all 64,000 pixels on both frames and `DestroyNotify`,
and both processes exited with status 0. The non-GUI TSan suite passed
5/5; concurrent ownership of registry objects remains unsupported.

`llvm-nm-21 --arch=x86_64 -um` shows both `_objc_retain` and `_objc_release`
in the Intel Logic main and MAApplication. Both also import
`_objc_retainAutoreleasedReturnValue`; the main imports `_objc_storeStrong`
and `_objc_storeWeak`. The assignment tests below cover strong and weak
storage; optimized return-value ownership and Logic execution remain unverified.

#### Strong slot assignment

`tests/fixtures/macho_arc_assignment.m` is compiled for Intel macOS with
`-fobjc-arc -O0`. Clang 21 lowers its `*slot = replacement` to
`callq _objc_storeStrong`, with the writable slot address in `%rdi` and
the new object in `%rsi`. The rest of the ownership fixture stays under
manual memory management so it can control the other outstanding references.

The provider returns immediately for identical values. On replacement it
stores the retained new object before releasing the old one, so an old
object's `dealloc` can inspect the slot and drop another reference to the
new object safely. Clearing to nil likewise publishes nil before any final
`dealloc`. ColorWindow's `pools` variant imports the same function from
libobjc to keep its Space event alive until redraw.

The Intel guest observed one `dealloc` per object. The replacement still
answered after the old object's callback and after self-assignment; its
final `dealloc` saw nil. As a negative control, a scratch provider that
retained *after* releasing the old object failed the same test with
`invalid or disposed instance`. The unmodified provider passed all 7/7
GUI CTest targets under ASan+UBSan with leak detection, and the release
guest suite passed 6/6.

This is the [Clang strong-store contract](https://clang.llvm.org/docs/AutomaticReferenceCounting.html#arc-runtime-objc-storestrong)
for an initialized, aligned slot and supported non-block objects. Stores
are not atomic; this does not add general ARC support.

#### Zeroing weak slots

The same ARC-compiled source assigns through an `id __weak *` slot. Clang 21
emits `callq _objc_storeWeak` with the slot address in `%rdi` and replacement
in `%rsi`. The provider exports `_objc_initWeak`, `_objc_storeWeak`,
`_objc_destroyWeak`, and `_objc_loadWeakRetained` using a separate callback
table, so existing provider tables keep their sizes.

Assignment does not take ownership. Replacing A with B detaches the slot
from A; other weak slots for A remain attached. A retained weak load takes
a +1 reference to a live object, which the caller must release. Destroy
weak locations before their storage goes away. These calls participate in
the existing **serial** object runtime, not concurrent weak load/final
release synchronization. The Intel Logic main also imports `_objc_copyWeak`
and `_objc_moveWeak`.

The Intel guest observed that releasing A cleared its independent witness
but left the reassigned slot pointing to B. A retained weak load kept B
alive after its creation reference was released; releasing the load zeroed
the slot before reuse. Each object's `dealloc` ran once. Direct disposal
also cleared two attached slots. The serial registry supports 256 non-nil
slots for live instances with default ownership.

All seven GUI CTest targets passed under ASan+UBSan with leak detection.
Using a separate `BUILD_TESTING=OFF` launcher, the `pools` ColorWindow
variant verified its event's weak slot cleared after the strong slot was
released. The observer matched all 64,000 pixels on both frames and received
`DestroyNotify`; both processes exited 0. Dev, ASan and non-GUI TSan each
passed 5/5; the release guest suite passed 6/6.

`objc_copyWeak` and `objc_moveWeak` initialize distinct fresh destination
slots. Copy leaves the source attached; move transfers the registration
and leaves the source nil. Neither operation gives the caller ownership
of the referent. Moving an existing registration needs no free table
entry. A move during the referent's `dealloc` still clears the destination
on return and does not permit a retained load to resurrect the object.
The updated `pools` ColorWindow checks copied and moved weak slots against
the retained key event, then checks that both remaining registrations are
nil after its last strong release.

### Compiler-emitted Objective-C metadata

`objc::register_image` uses the bound graph's retained inspection and
mapped bytes to validate `__objc_classlist`, root and metaclass records,
traditional or relative method entries, and writable `__objc_selrefs`. It bounds
pointer fields by the appropriate mapped sections, including linker-merged
class names and encodings in `__cstring`, and verifies that the implementation
lies in executable `__text`. It checks all records before publishing the
class or writing any selector slots. The class handle borrows code from
the graph; release all instances and dispose the class before unmapping.

The fixture uses Clang's actual `@implementation` output and
`[receiver answer]` expression. The opt-in script selects LLD's traditional
method-list format with `-no_objc_relative_method_lists`. Under ASan+UBSan
the compiler-generated message returned `0x0123456789abcdef`, and the
method confirmed `_cmd` was the interned selector. A fixture copy with
its method count set to `0xffffffff` was rejected before class publication
or guest execution. The same source also runs with LLD's
`-objc_relative_method_lists`. That build uses 12-byte entries in
`__objc_methlist`: the selector displacement must land on an aligned
`__objc_selrefs` slot, the type must name a bounded encoding string, and
the implementation must land in executable `__text`. ASan+UBSan verified
the same dispatch result and rejection of all three independently corrupted
offsets before class publication or guest execution.

The registrar validates the root metaclass's layout and links, loads its
method into a separate table, and patches writable local `__objc_classrefs`
slots. Under ASan+UBSan,
Clang's `[receiver answer]` returned `0x0123456789abcdef` and
`[MaccompatStaticRoot answer]` returned `0xfedcba9876543210` using the same
selector, with both list formats. Clearing `RO_META` produced a malformed
metaclass error before class publication or guest execution.

The same image can also contain one ivar-free direct subclass. Each class
may declare one word-returning instance method and one word-returning class
method. The registrar orders the two pairs by superclass, checks the class
and metaclass links before publication, and allows up to 32 selector
references. With both method-list formats, `[child answer]` selects the
subclass implementation (`0x1234`), while `[MaccompatStaticChild answer]`
inherits the root implementation and preserves the subclass receiver
(`0x5678`). The fixture also verifies that a root cannot be disposed while
its subclass exists. Retargeting either the child's class or metaclass
superclass link to itself was rejected before either class became visible.

Shared-cache direct selectors, external class references, general metaclass
objects, cross-image or deeper static hierarchies, protocols, categories,
`+load`, and read-only reference
slots are outside the subset.

### Intel `objc_msgSendSuper2`

Clang's Intel target emits `_objc_msgSendSuper2` with a pointer to a two-word
`objc_super` in `%rdi` and the selector in `%rsi`. For instance and class
overrides of `answer`, the guest loads its lexical class and metaclass,
respectively, from `__objc_superrefs`. Registration validates those slots and
maps them to their owning local class handles before publication.

The messenger starts lookup at the lexical class's **parent**, uses the
instance or class method table according to the original receiver, and
tail-calls the selected IMP with the original `self` and `_cmd`. The
compiler-emitted instance override checks the root's word result and the
root checks the child instance by identity. The class override checks the
root implementation's result for the child class. A third-level runtime
test distinguishes lexical lookup from starting at the dynamic class.
An unknown lexical reference is rejected before publication.

ColorWindow's Space handler calls `[super setNeedsDisplay:1]`. X11 verifies
that this invalidates the original content view and that the repaint completes
before shutdown. A missing IMP or invalid/nil receiver is unsupported and
traps in the shim. Forwarding, Darwin metaclass layout, and foreign
lexical class records remain unsupported. No native
macOS comparison was run. The combined GUI ASan+UBSan suite passed 6/6
with leak detection, and the `BUILD_TESTING=OFF` launcher passed the
external ColorWindow observer checks independently.

#### Intel structure-return super send

For `[super rectForIndex:-13 scale:2.75]`, Clang 21's Intel Mach-O call
site passes a 32-byte result buffer in `%rdi`, the `objc_super` pointer in
`%rsi`, the selector in `%rdx`, the integer in `%ecx`, and the double in
`%xmm0`. The `_objc_msgSendSuper2_stret` shim shares the lexical lookup and
argument save/restore path with the normal super messenger. It tail-calls
the IMP with the result buffer still in `%rdi` and the original receiver
in `%rsi`; it does not copy or reinterpret the aggregate.

The SDK-free fixture compares all four returned fields against
`{{-13, 2.75}, {19.5, 47.25}}`. Its root method returns that width and
height only for the exact child instance and selector; the child method
would return `{3, 4}`. ColorWindow separately calls `[super bounds]` inside
`drawRect:` and checks all four fields against the dirty rectangle before
painting. `llvm-nm-21` confirms both normal and stret super imports from
libobjc. This verifies the two registered CGRect signatures.

#### Ordinary Intel structure-return dispatch

For `[view bounds]`, the guest imports `_objc_msgSend_stret` from libobjc.
The messenger uses the dynamic receiver in `%rsi` for ordinary lookup and
preserves the result buffer in `%rdi` and selector in `%rdx` for the IMP.
ColorView's compiled override returns `{{-7.5, 11.25}, {43.5, 65.75}}`
only for the exact allocated view and `bounds` selector. Before painting,
the guest checks each of those four fields and independently checks the
base implementation's `{{0, 0}, {320, 200}}` through `[super bounds]`.

The mixed-argument fixture additionally checks `[self rectForIndex:17 scale:-1.25]`
returns `{{17, -1.25}, {3, 4}}` from the child implementation. A direct nil
messenger call returns the result-buffer address without writing to it;
Clang may instead zero the expression result at the caller. Missing IMPs
still trap. Arbitrary aggregate encodings, forwarding, and native macOS
runtime behavior are not verified.

Under ASan+UBSan with leak detection, all six GUI CTest targets passed.
The `BUILD_TESTING=OFF` launcher also passed the external observer checks
for both 64,000-pixel frames, Space, `DestroyNotify` and exit status 0.

### CoreFoundation string fixture

The SDK-free Intel fixture binds `CFStringCreateWithCString`,
`CFStringGetLength`, and `CFRelease` to an explicit provider backed by
`logic_corefoundation`. It creates an immutable owned copy with the
default allocator and UTF-8 encoding. The mixed input `A`, `é`, `🙂`
has seven UTF-8 bytes, three Unicode scalars and four UTF-16 code units;
the guest received length **4**. An empty string returned length **0**.
The guest released both strings, and the child exited normally with
LeakSanitizer enabled. It also verified rejection of invalid UTF-8
(overlong forms, a surrogate, an out-of-range scalar, a bad continuation
byte and truncation) and of an unsupported encoding.

This subset only supports live string handles from this adapter and
one owned reference per creation. Custom allocators, other encodings,
`CFRetain`, generic CF object lifetime, constant strings and Objective-C
bridging remain unsupported. Inputs are capped at 1 MiB.

### CoreFoundation run-loop source fixture

The SDK-free Intel fixture binds the current-loop, source, and stop calls
through a project-owned provider. It adds one version-0 source to the
default mode, signals it twice, and releases the creating reference.
The loop retains the source, clears its coalesced signal, and calls the
guest `perform(info)` exactly once. That callback calls `CFRunLoopStop`.
The guest observes `Stopped` (2), then `TimedOut` (3) when polling the
now-unsignaled source, and `Finished` (1) after removing it. A version-1
context is rejected. The fixture passes under ASan+UBSan with leak
detection enabled.

The adapter supports only the owning thread, one source, default mode,
and runs of up to one second. Cross-thread wakeups, timers, nested loops,
and GUI integration are tracked in [DEFECTS.md](../../DEFECTS.md).

### Intel window lifecycle fixture

An SDK-free Intel Mach-O fixture runs Clang's generated
`[controller runWindow]` message on `MaccompatFixtureWindowController`.
The method calls the project-owned window interface through a fixture
dylib. `logic_window` implements that interface with SDL inside
`src/platform/linux/`; neither SDL nor X11 types appear at the guest boundary.

In the X11 configuration, the harness confirms a viewable **320 × 200**
window and uses an independent X11 connection to send the `WM_PROTOCOLS`
message with `WM_DELETE_WINDOW` after the keyboard and repaint checks
below. SDL receives the message from the server. The guest gets one close request, verifies
that a second wait times out, then destroys the still-live window. The
observer connection receives `DestroyNotify`; the child verifies SDL video
shutdown and exits with the guest's status `73`. There is no SDL queue
injection on this path. The dummy-driver test queues an unrelated
and a matching close event to cover the headless lifecycle.

Turn on both `LOGIC_BUILD_SDL` and `LOGIC_TEST_GUEST_INITIALIZERS` to build
this test. It defaults to SDL's dummy video driver for headless runs; set
`SDL_VIDEO_DRIVER=x11` under a display server to exercise the native
protocol path. Only the optional X11 test links directly to Xlib.
The fixture class uses the project interface; it is not an AppKit `NSWindow`.
AppKit classes, event-loop integration and general input remain unimplemented.

#### Software frame presentation

The window method paints a four-quadrant, **320 × 200** opaque RGBA8
frame into guest-owned storage with eight padding bytes per row. It
submits through `logic_compat_window_present_rgba`, which checks the
aligned stride and buffer size and copies into SDL's software window
surface. No SDL types cross the guest boundary. The fixture first
verifies rejection of a short buffer, short stride and misaligned data.
The host checks that only the two valid submissions reach presentation.

On Xvfb, a separate X11 connection uses `XGetImage` to verify **all
64,000 pixels** against the expected quadrant colors. The dummy-driver
path checks the four surface corners. This tests software framebuffer
presentation; it does not implement CoreGraphics drawing APIs, AppKit
view drawing, or compositing.

#### Keyboard delivery and repaint

After verifying the initial frame, the independent X11 connection focuses
the viewable fixture window and sends Space `KeyPress` and `KeyRelease`
through Xvfb. The Linux backend translates the matching non-repeating
Space down into a project-owned event. The guest checks the event and key
before painting its second frame. `XGetImage` verifies all **64,000 pixels
again**: the upper-left quadrant changes from `#e02145` to `#28cce1`, and
the other three stay unchanged. Only then does the test sender request
close. The observer receives `DestroyNotify`, and the child exits with
status `73`.

The X11 events are synthetic **server-delivered** events (`XSendEvent`),
with no SDL queue injection on this path. The headless dummy-driver path
does inject SDL events to exercise the same guest checks. Only Space
down is exposed; key-up, modifiers, repeat delivery, text input and the
AppKit responder chain remain unsupported.

#### `NSWindow` show and close

`logic_appkit` registers an `NSWindow` class on the main thread. The first
fixture uses a host-created receiver. `orderFront:` opens the existing
Linux-backed window; `isVisible` reports that it is shown;
`close` destroys the backend window without disposing the receiver.
Repeated show and close messages do not repeat the native operations.

The SDK-free fixture uses Clang-generated sends. Its Intel messenger looks
up the selected implementation and tail-calls it with the first five integer
argument registers and untouched stack arguments. The checked word-send
helper rejects a void method without invoking it.

On Xvfb, the guest observes hidden, then visible, then still visible after
`WM_DELETE_WINDOW`. It sends `close` twice and observes hidden again while
the receiver is valid. The independent connection receives `DestroyNotify`,
the video subsystem shuts down, and the child exits with status `73`.

Recompiling only the changed host fixture runner and relinking it took
3.34 s in the local GUI ASan build; the next Ninja build did no work
(0.01 s). The Xvfb CTest fixture, including guest cross-linking, took 0.84 s.

#### Guest `NSWindow` construction

A second fixture looks up `NSWindow` and sends `alloc` and
`initWithContentRect:styleMask:backing:defer:` without receiving a host-created
object. Intel Mach-O Clang 21 emits `objc_alloc` and `objc_release` for the
corresponding messages; fixture-only shims look up their typed methods.
An assembly probe placed the initializer's 32-byte rect on the stack and
style, backing, and defer in `%rdx`, `%rcx`, and `%r8`. The fixture exercises
that layout through the compiler-generated call.

The guest checks that unsupported backing and fractional dimensions are
rejected, then initializes a deferred, titled and closable buffered window with an
origin-zero **276 × 184** content rect. An independent X11 connection checks
the viewable client dimensions before sending `WM_DELETE_WINDOW`. The guest
observes that close is still pending, sends `close`, checks visibility,
releases the receiver, and verifies it can allocate and release another.
The observer receives `DestroyNotify`, the video subsystem shuts down, and
the guest exits with status `73`.

This subset supports a single live instance, integer dimensions from 1
through 8192, and explicit release. Unsupported first initialization consumes
the allocation and returns nil. Native window decorations are outside the
client rectangle. Other styles, origins, backing modes, non-deferred creation,
general retain counts and general AppKit event
dispatch remain unsupported. No Intel macOS runtime comparison was run.

The GUI ASan incremental rebuild took 3.51 s for five changed C++ translation
units and relinking. A no-op build took 0.01 s. The full Xvfb fixture,
including guest cross-linking, took 1.01 s and passed three consecutive reruns.

#### Guest `NSApplication` close dispatch

The SDK-free guest looks up `NSApplication`, checks that repeated
`sharedApplication` sends return the same object, and calls `run`. AppKit
waits on the project-owned window interface and routes a native close to
`NSWindow`'s `performClose:` implementation. The guest's borrowed window
delegate receives `windowShouldClose:` with the still-visible window.
The test bridge sends `WM_DELETE_WINDOW` over its independent X11 connection;
it does not dequeue events or close the window.

The delegate calls `stop:` and vetoes the first request. The guest verifies
that `run` returned after one callback with the window still visible. It
sends a second native request and runs again. This time the delegate calls
`stop:` and accepts; AppKit closes the window before returning to the guest.
The guest verifies that it is hidden, then releases it. The observer records
`DestroyNotify`, the video subsystem shuts down, and the child exits with `73`.

This main-thread subset handles close requests and the Space key-down path
below for one shown window. `run` returns when stopped or when the backend
cannot wait, including when there is no shown window. General `NSEvent` dispatch, run-loop modes,
cross-thread wakeups, launch callbacks, modal and document policy, and
termination are unsupported. No Intel macOS runtime comparison was run.

The GUI ASan incremental build took 3.94 s including reconfiguration, and a
no-op build took 0.01 s. Xvfb ran all five CTest targets with ASan+UBSan and
leak detection; the Mach-O fixture took 1.18 s and passed three consecutive
reruns.

#### AppKit first-responder repaint

The AppKit fixture installs a borrowed first responder with
`makeFirstResponder:`. It checks that a method with the wrong `keyDown:`
encoding is rejected without replacing the responder. After the guest draws
its first 320 × 200 frame, an independent X11 connection verifies all 64,000
pixels and sends server-delivered Space `KeyPress` and `KeyRelease`. The
X11 path does not inject events into the SDL queue.

`NSApplication` receives the translated Space down through the existing
window boundary and dispatches it through `NSWindow` to the responder's
`keyDown:`. The guest checks the borrowed event's `type` (10) and `keyCode`
(49) before changing the upper-left quadrant from `#e02145` to `#28cce1`.
The observer verifies all 64,000 pixels in the new frame. The guest handles
exactly one key-down, stops and returns from `run`, then vetoes and accepts
the two close requests as described above. X11 reports `DestroyNotify`
and the guest exits with `73`.

This path supports one non-repeating Space down and a borrowed `NSEvent`
with two accessors. A guest can retain the event beyond the callback.
The fixture presents guest-drawn pixels through the project window backend.
Key-up, modifiers, key equivalents, and responder focus negotiation remain unsupported.

The incremental GUI ASan build took 3.80 s; a no-op build took 0.01 s.
With leak detection enabled, the full Xvfb suite passed all five CTest
targets. The Mach-O fixture took 1.10 s and passed three consecutive reruns.

#### Content-view redraw

The current fixture installs a guest-owned `NSView` subclass with
`setContentView:`. `NSApplication` updates the window on entry to `run` and
after event dispatch. Both frames are painted from the view's `drawRect:`
callback. The guest verifies that the rect arrives by value with origin
`(0, 0)` and size `320 × 200`. An Intel Mach-O Clang method probe produced
`v48@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16` for the callback.

The Space handler calls `setNeedsDisplay:YES` twice and stops the loop.
The fixture checks that neither invalidation draws inline and that the
update pass calls `drawRect:` only once before `run` returns. It then checks
that `setNeedsDisplay:NO` cancels a pending redraw. X11 verifies all 64,000
pixels of each frame, delivers the two close requests, and reports
`DestroyNotify`. The guest detaches and disposes the view and exits with `73`.

This subset borrows one attached view that inherits `setNeedsDisplay:`.
It has no default content view, retain semantics, subviews, partial
invalidation, or layout.

The GUI ASan incremental build took 3.72 s; a no-op build took 0.01 s.
All five Xvfb CTest targets passed with ASan+UBSan and leak detection.
The Mach-O fixture took 1.19 s and passed three consecutive Xvfb reruns.

#### Scoped graphics context and CoreGraphics repaint

Inside `drawRect:`, the Intel guest obtains `+[NSGraphicsContext currentContext]`
and `-[NSGraphicsContext CGContext]`. The guest calls `CGContextSetRGBFillColor`
and `CGContextFillRect` through Mach-O imports. AppKit clears the current context
and presents its own backing buffer when the callback returns. The observer
reads the presented window and sends test input; the fixture no longer has a
raw pixel submission callback on this path.

The guest draws four quadrants on the initial frame and repaints only the
upper-left quadrant after Space. The two fills of that quadrant extend past
the left and top edges to test clipping. On opaque backing the initial
translucent fill over `#d82c32` produces `#e02145`; the second blend over
that retained result produces `#28cce1`. Zero alpha, invalid components and
fractional rectangles leave the frame unchanged. The guest also checks that no context is current
before the first draw or after either draw, and that a borrowed wrapper has
no backing context outside the callback. Xvfb reads all 64,000 pixels of
each frame, confirming the other three quadrants survive the repaint,
then reports `DestroyNotify`; the child exits with `73`.

The context uses lower-left coordinates and supports normal source-over fills of
positive integral rectangles, clipped to opaque RGBA8 backing. It does not expose
color management, other blend modes, general affine transforms, paths, or
offscreen contexts. No comparison against an Intel macOS runtime was run.

`CGContextSaveGState` and `CGContextRestoreGState` operate on the current
draw's fill color, including alpha, its rectangular clip and its translation.
Each save takes an independent copy,
and each restore pops one in last-in-first-out order. Pixels already drawn
are unchanged by restoration. The subset supports 64 outstanding saves
per draw; a 65th aborts. An unmatched restore is a no-op. These limits
and error choices have not been compared with native macOS. The Mach-O
provider exposes a separate pair of callbacks to preserve its prior ABI.

On its initial draw ColorWindow saves an opaque fill, then saves a
half-alpha fill. Restoring the inner state and drawing over `#008020`
produces `#158f32`; restoring the outer state draws `#e02145`. The same
observer verified all 64,000 pixels before and after Space and received
`DestroyNotify`, with launcher and observer both exiting 0. In a scratch
provider with both operations disabled, the first frame failed readback
(observer status 1, guest status 4). All eight GUI ASan+UBSan CTest
targets passed with leak detection; the launcher acceptance test took
1.06 s, including cross-linking its variants.

##### Rectangular clip

The initial clip is the whole client rectangle. `CGContextClipToRect` intersects
it with a rectangle in lower-left coordinates. Both opaque and translucent
fills use the resulting half-open bounds. Negative clip extents are
standardized; zero-area, disjoint, fractional or non-finite clip inputs
leave an empty drawable region until restore. This is an integral-coordinate
subset, not an antialiased fractional clip or a path clip.

After Space, ColorWindow clips first to the left 80 columns, then to the top
50 rows. A full-window fill paints only their 80 × 50 intersection. The
first restore allows painting another strip within those 80 columns; the
second allows painting to the right of them. All three fills are needed
for the upper-left quadrant to turn cyan and the upper-right to stay green.
The independent X11 observer verifies all 64,000 pixels on both frames.
Two scratch renderers passed the initial frame but failed this repaint: one
replaced the outer clip with the inner one, and one restored color but left
the inner clip in force. Both still exited zero after native close; the
observer exited 1. Run `macho-run.color-window` on Xvfb using the recipe below.

The combined GUI ASan+UBSan suite passed 8/8 with leak detection; a separate
`BUILD_TESTING=OFF` launcher passed the same external observation. A scratch
per-pixel model matched 32,000 fill, clip, save and restore operations (seed
82357) under the sanitizers. The incremental GUI build took 5.18 s and the
no-op build 0.01 s on the development host.

The GUI ASan incremental build took 4.14 s including reconfiguration; a
no-op build took 0.01 s. All five Xvfb CTest targets passed with ASan+UBSan
and leak detection enabled. The Mach-O fixture took 1.10 s and passed three
consecutive reruns.

##### Integral CTM translation

`CGContextTranslateCTM` adds its two offsets to the current user-to-device
translation. Fills and new clips use that translation at call time; an
installed clip remains in device coordinates. Each `drawRect:` starts at
identity. Fractional or non-finite offsets and additions that overflow
`double` leave both components unchanged. Rotation and general matrix
concatenation are unsupported. This behavior has not been compared
against a native Intel macOS runtime.

At `1ee6201`, after Space, ColorWindow translated by `(20, 60)` and installs a clip on
the left 80 device columns. Adding `(-30, -40)` moves the origin to
`(-10, 20)`; a new clip covers the top 50 rows and intersects those same
80 columns. The first restore recovers `(20, 60)` and the wider clip,
letting the guest fill the next strip. The second restores identity and the
full client area, letting it complete the cyan quadrant. `llvm-nm-21`
reports `_CGContextTranslateCTM` imported from CoreGraphics.

Four scratch renderers independently ignored fill translation, moved an
existing clip, failed to restore the offset, or failed to restore the clip.
Each passed the initial X11 frame and exited zero after native close;
each failed the observer's repaint check (status 1). This distinguishes
geometry and state restoration from merely running the guest successfully.

The integrated GUI ASan+UBSan suite passed 8/8 with leak detection. The
`BUILD_TESTING=OFF` launcher also passed both full pixel readbacks and the
`DestroyNotify`/exit checks. A scratch model using per-pixel membership in
user coordinates matched 32,000 fill, clip, translate, save and restore
operations under the sanitizers (seed 82357). The incremental GCC GUI build
took 5.26 s; the no-op build took 0.01 s.

##### Integral CTM scaling

`CGContextScaleCTM` multiplies the current X and Y scale factors and leaves
the device-space origin where it is. The renderer maps a user point as
`device = scale * user + translation`. A later `CGContextTranslateCTM`
therefore adds `scale * offset`; a translation made before the scale is not
rescaled. Fills and new clips use the transform at call time, and an
installed clip stays in device coordinates. Negative factors reflect new
geometry about the current origin. A zero factor collapses new geometry on
that axis until the state is restored. Save and restore cover the scale
with the translation, clip and fill color.

Fractional or non-finite factors, and products that overflow `double`, leave
both factors unchanged. Device edges are computed in x87 extended precision
and clamped to the clip, so finite inputs cannot produce a non-finite edge.
Coordinates whose scaled magnitude exceeds 64 bits of precision can round.
Fractional scale, rotation and general matrix concatenation are unsupported.
None of this has been compared against a native Intel macOS runtime.

After Space, ColorWindow now translates by `(20, 60)`, clips to the left 80
device columns, then scales by `(4, 5)` and translates by `(-10, -8)`, giving
`device = (4x - 20, 5y + 20)`. A clip of `{{0, 26}, {85, 10}}` selects the
top 50 rows and a fill of `{{5, -4}, {80, 40}}` covers the window, so only
the fixed 80 columns of those rows change. The two restores and following
fills complete the cyan quadrant as before. The linked executable imports
`_CGContextScaleCTM` from CoreGraphics (`llvm-nm-21 -um`, chained import 8);
the provider exports it and forwards through the separate writable
`_maccompat_host_scale_ctm` slot, leaving earlier callback tables unchanged.

Six scratch renderers each changed one behavior: adding a later translation
unscaled, rescaling the earlier translation, ignoring the scale, moving the
installed clip with the scale, keeping the scale across restore, and
ignoring the scale when installing a clip. Each passed the initial X11
frame and the guest exited zero after native close; the observer reported
the repaint missing and exited 1 for every one, with no sanitizer report.

Unit tests cover composition with an earlier and a later translation,
reflection into a fixed clip, clipping under a scale, restore, zero scale,
rejected factors, and an inactive context. The GUI ASan+UBSan suite passed
8/8 with leak detection (5.82 s), and the `BUILD_TESTING=OFF` launcher passed
both full pixel readbacks and the `DestroyNotify`/exit checks for all
ColorWindow variants. The incremental GCC GUI sanitizer build took 5.01 s;
the standalone launcher relinked in 2.10 s.

#### Separately linked Intel GUI application

`tests/fixtures/macho_gui_app.m` builds as `ColorWindow`, a separate
SDK-free Mach-O executable with its own `LC_MAIN` and no fixture API calls.
The binder resolves these absolute install names inside a temporary root:

- `/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit` (`NSApp`,
  `_OBJC_CLASS_$_NSApplication`, `_OBJC_CLASS_$_NSWindow`)
- `/System/Library/Frameworks/CoreGraphics.framework/Versions/A/CoreGraphics`
  (`CGContextSetRGBFillColor`, `CGContextFillRect`)
- `/usr/lib/libobjc.A.dylib` (runtime calls and compiler-generated messaging)

These are project-built compatibility providers. Clang emits class-reference
slots for `[NSApplication sharedApplication]` and `[NSWindow alloc]`. The
compiled `ColorView : NSView` inherits from the project provider; `NSGraphicsContext`
still uses runtime lookup. The launcher populates the provider data, registers
the executable's compiled view and independent delegate, and calls the
validated entry on the host stack. A separate
observer process finds the viewable 320 × 200 window by `_NET_WM_PID`,
checks all 64,000 pixels before and after Space, sends `WM_DELETE_WINDOW`,
and observes `DestroyNotify`. The app releases its window and returns `0`;
the observer must also exit successfully. The app has no pixel-readback or
test-input callbacks.

For the two direct class sends, the binder records the consumer slot, provider
index, export name and target address from the chained bind. Registration
checks the slot against that snapshot and the supplied provider/name pairs
before writing the live class handles. Tests reject a missing live class, the
wrong provider, and a changed slot without publishing `WindowDelegate`.
Only strong zero-addend imports in `__objc_classrefs` are covered; these
provider exports are address markers, not Darwin class or metaclass records.

The binder separately snapshots strong zero-addend class/metaclass imports
in `__objc_data`. Registration checks the subclass's local `isa`, its
superclass bind to the AppKit `NSView` marker, and the metaclass's `isa` and
superclass binds to the `NSView` metaclass marker. These last two targets
coincide because the SDK-free declaration makes `NSView` a root. A compiler
probe with a declared ancestor produced a different metaclass `isa` target.
This is not the actual AppKit `NSView` ancestry. The tested view has no ivars
and two required relative instance methods (`drawRect:` and `keyDown:`),
with an optional `bounds` override. All records must be valid and selectors
distinct before registration. Teardown disposes image-owned
classes and leaves the host's `NSView` registered.

This case requires an X11 display and skips in the dummy-driver run. It
does not boot system dyld, use Apple's frameworks, or establish that an
unmodified macOS application can launch. Rooted resolution is opt-in,
retains the existing canonical containment check, and has no host fallback.

The incremental GUI ASan build took 5.43 s and the no-op build took 0.01 s.
All five Xvfb CTest targets passed with ASan+UBSan and leak detection;
the Mach-O fixture took 1.23 s and passed three consecutive reruns.

#### Standalone launcher

##### Intel bundle entry

Apple documents [`NSApplicationMain`](https://developer.apple.com/documentation/appkit/nsapplicationmain(_:_:))
as a main-thread function called by guest `main`: it creates and runs the app
and exits the process rather than returning to its caller. Its formal `argc`
and `argv` are ignored by Cocoa. [`NSPrincipalClass`](https://developer.apple.com/documentation/bundleresources/information-property-list/nsprincipalclass)
names the bundle's main class. An SDK-free Clang 21 Intel Mach-O call probe
for `int NSApplicationMain(int, const char **)` emitted `_NSApplicationMain`
with `argc` in `%edi` and `argv` in `%rsi`. This verifies the compiler ABI;
no native Intel macOS execution was available.

For the `bundle` variant of `tests/fixtures/build_color_window.sh`, pass
`ColorWindow.app/Contents/MacOS/ColorWindow` to the launcher. `llvm-nm-21
--arch=x86_64 -um` reports `_NSApplicationMain` and `_NSApp` imported from
AppKit. The executable dynamically registers `ColorApplication`, which is
named in `Contents/Info.plist`. Its inherited `sharedApplication` creates
the singleton and publishes `NSApp`; its `finishLaunching` override opens
the view and window. The configured provider calls process `exit` after
the app loop finishes. The guest treats a successful return to its `main`
as failure. Raw executables retain the previous direct `LC_MAIN` return path.

The bundle reader supports up to 256 KiB of flat XML string dictionaries.
It defaults an absent principal key to `NSApplication`, rejects an explicitly
unknown or non-application class, and checks `CFBundleExecutable` when
present. Duplicate keys, binary plists, entity expansion, nibs and
storyboards are unsupported. The host process exit path is not a Darwin
`atexit` implementation. Launch notifications, general `NSBundle` and
`crt_externs` remain unimplemented.

The `BUILD_TESTING=OFF` launcher ran the bundled executable directly with
ASan+UBSan and leak detection. X11 verified both 64,000-pixel frames and
`DestroyNotify`; the process exited 0 from `NSApplicationMain`. The
combined GUI configuration passed 6/6 CTest targets.

##### Running the launcher

`macho-run --root COMPATIBILITY_ROOT EXECUTABLE [ARG ...]` runs the validated
Intel `LC_MAIN` on x86_64 Linux and returns the guest's exit status. The entry
can be outside the root; all dependencies must resolve inside it. Provider
slots are resolved from the mapped export trie and checked against writable
segment bounds. This launcher supports the three mandatory leaf providers listed
above and the optional [libSystem getpid provider](#optional-libsystem-provider-for-gui-apps),
a default stack size, and a validated initializer plan. It supplies guest `argv`
with empty environment and Apple vectors. There is no Darwin bootstrap stack
or system dyld. Only run trusted guest code and providers: execution uses the
launcher's address space and permissions.

To build and run the example on an X11 display, use a new output directory
and the installed Intel Mach-O cross-linker:

```sh
cmake --preset dev -B build/gui -DLOGIC_BUILD_SDL=ON -DSDL_X11=ON -DBUILD_TESTING=OFF
cmake --build build/gui --target macho-run
sh tests/fixtures/build_color_window.sh build/color-example clang-21 ld64.lld-21
SDL_VIDEO_DRIVER=x11 build/gui/bin/macho-run --root build/color-example/root build/color-example/ColorWindow
```

Press Space and close the window for the successful guest exit. With the
GUI sanitizer configuration below, `macho-run.color-window` runs the same CLI
as a shell child and starts `color-window-observer` separately with its PID.
Neither executable uses GoogleTest. The test requires the observer to verify
both full frames and `DestroyNotify` and the launcher to exit with zero.
It also checks missing-provider diagnostics and propagation of the guest's
nonzero return on an unexpected argument.

The `initializers` build variant adds a test-only color export to the AppKit
provider. Its constructor sets the color only after `NSApp` is installed.
The executable constructor checks its five arguments (including null
`ProgramVars`) and the registered `WindowDelegate`, then copies that color.
The first frame uses the copy: running either initializer out of order or
omitting either produces the wrong quadrant. Both this and the empty-plan
variant are exercised. The `invalid-plan` variant has a valid, earlier
provider initializer that traps if entered and a later executable initializer
pointing outside executable segments. Startup must return status 1 with the
plan diagnostic, without entering the provider or `LC_MAIN`.

All six GUI ASan+UBSan CTest targets passed with leak detection. The launcher
test took 0.20 s and passed three consecutive reruns. A clean `BUILD_TESTING=OFF`
ASan build of `macho-run` took 33.59 s with ccache enabled and passed the same
external Xvfb check when invoked directly. The incremental GUI sanitizer build
took 8.06 s; a no-op build took 0.01 s.

On the development host the GUI ASan rebuild compiled three affected
translation units and relinked the window library and fixture in 3.28 s.
The subsequent Ninja no-op build took 0.01 s; the Xvfb fixture test,
including guest cross-linking, took 0.78 s.

The X11 lifecycle passed under ASan+UBSan with leak detection on Xvfb.
Reproduction on the development host (set `LOGIC_FIXTURE_LD64` if `ld64.lld`
is outside `PATH`):

```sh
cmake --preset asan -B build/asan-gui-fixture \
    -DLOGIC_BUILD_SDL=ON -DLOGIC_TEST_GUEST_INITIALIZERS=ON \
    -DSDL_X11=ON -DSDL_X11_SHARED=OFF -DSDL_WAYLAND=OFF \
    -DSDL_X11_XSCRNSAVER=OFF -DSDL_X11_XTEST=OFF
cmake --build build/asan-gui-fixture
SDL_VIDEO_DRIVER=x11 ASAN_OPTIONS=exitcode=86:detect_leaks=1 \
    UBSAN_OPTIONS=halt_on_error=1:exitcode=86 \
    xvfb-run -a -s '-screen 0 1024x768x24' \
    ctest --test-dir build/asan-gui-fixture -V -R '^(macho-initializer.fixture|macho-run.color-window)$'
```

With SDL's dlopen-based X11 configuration, the lifecycle completed but
LeakSanitizer reported allocations originating in X11 input-method and display
scale initialization after shutdown. Linking SDL directly to X11 avoided
those reports without disabling leak detection or adding suppressions.

### Metadata fuzzing

`libs/macho/tests/macho_metadata_fuzz.cpp` exercises chained and dyld-info fixup
inspection and export lookup on arbitrary images. The two SDK-free dylibs above supply
valid starts, binds and exports. Put copies in a scratch corpus directory;
the fuzzer modifies that directory. The ordinary GCC build remains unchanged.

```sh
clang++ -std=c++23 -O1 -g -Wall -Wextra -Wpedantic -Werror \
    -Ilibs/macho/include -Ilibs/macho/host/include -Ilibs/utils/include \
    -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined \
    libs/macho/macho_dependencies.cpp libs/macho/macho_inspector.cpp libs/macho/macho_mapping.cpp \
    libs/macho/macho_exports.cpp libs/macho/macho_initializers.cpp \
    libs/macho/macho_dyld_info.cpp libs/macho/tests/macho_metadata_fuzz.cpp -lcrypto -o "$scratch/fuzz"
"$scratch/fuzz" -runs=20000 -max_len=16384 -seed=42 \
    -artifact_prefix="$scratch/" "$scratch/corpus"
```

Clang 21.1.8 completed 20,000 runs in 35 seconds without a sanitizer finding
on this corpus. A 5,000-run smoke test after graph binding also passed.
These runs cover metadata, not filesystem graph traversal.

`libs/macho/tests/macho_dyld_info_fuzz.cpp` wraps its input in a valid image, so
mutations land in the data slots and the rebase, bind and lazy-bind tables
instead of breaking the load commands. Build it the same way using that
harness in place of `macho_metadata_fuzz.cpp`. Seeded with one input
covering every opcode, 2,000,000 runs (`-max_len=2048 -seed=42`) took 131 s
and grew the corpus to 379 inputs without a finding. The whole-image fuzzer,
seeded with chained and `-no_fixup_chains` ColorWindow images, completed
300,000 runs (`-max_len=32768`) in 40 s without a finding.

### Independent fixture

From the repository root, with LLVM 21.1.8 tools available:

```sh
clang -target x86_64-apple-macos13 -c tests/fixtures/macho_probe.c -o /tmp/probe.o
ld64.lld -arch x86_64 -platform_version macos 13.0 13.0 -dylib \
    -install_name @rpath/libprobe.dylib -current_version 2.3.4 \
    -compatibility_version 1.2.0 -rpath @loader_path/lib \
    -o /tmp/libprobe.dylib /tmp/probe.o
llvm-otool-21 -h -l /tmp/libprobe.dylib
build/dev/bin/macho-inspect --symbols /tmp/libprobe.dylib
```

The locally linked fixture used Ubuntu LLD 21.1.8 and no Apple SDK. Both tools
reported x86_64, 12 commands, `__LINKEDIT` at 8192 (128 bytes), run path
`@loader_path/lib`, install name `@rpath/libprobe.dylib`, and versions 2.3.4 /
1.2.0. Chained-fixup and export-trie extents were 8192+48 and 8240+32. The
inspector listed `_maccompat_probe` at `0x2f0`. UUID comparison is
case-insensitive and the generated UUID can vary with link inputs.

## Logic Pro 10.8 static observations

The user-supplied DMG (SHA-256
`22db10d9b2d01d5c1baa13347fd228dfb68901cffb3d158e8375a32d71606029`)
contains a nested DMG. The local `LogicPro.dmg` matched that digest on recheck
for this checklist. The original inventory used 7-Zip 26.00 to extract
selected files to a private temporary directory; the recheck did not repeat
the extraction. No bundled scripts, installers, or binaries were run.
The application plist declares `com.apple.logic10`, version 10.8, build 5895,
minimum macOS 13.5, and principal class `CLgApplication`. This identifies the
supplied artifact; its publisher signature was not authenticated.

On Linux x86_64, LLVM 21.1.8 `llvm-otool -arch x86_64 -h -l` independently
matched the inspector on command counts, run paths, and dyld data extents:

| Image | Kind | Commands | Chained fixups (offset+size) | Exports trie (offset+size) |
|---|---|---:|---:|---:|
| Logic Pro X | Executable | 120 | 39960576+230400 | 40190976+32 |
| MAApplication | Dylib | 44 | 606208+36536 | 642744+49056 |
| es2 | Bundle | 17 | 32768+1144 | 33912+520 |

The executable is universal. Its generic Intel slice starts at 16384 and spans
41121648 bytes; the arm64 slice starts at 41140224. The Intel slice declares
macOS 13.5 and SDK 14.0, `/usr/lib/dyld`, `LC_MAIN` entry offset `0xacf270`,
and 92 regular plus 9 weak direct library loads. Its `__TEXT` starts at
guest VM address `0x100000000` and slice file offset zero, following a 4 GiB
file-empty `__PAGEZERO` range. Run paths are `@loader_path/../Frameworks` and
`@executable_path/../Frameworks`. The archive lists 49 immediate entries under
`Frameworks` and 18 under `PlugIns` (including a MIDI plug-in directory).

### Logic dependency discovery on Linux

On the supplied 10.8 build 5895, `macho-run` previously rejected the
77,224,464-byte main executable before reading its first dependency. With
the 41,121,648-byte Intel snapshot and the original framework binaries in
their bundle locations, discovery reaches:

```text
Logic Pro X → MAApplication → MASwiftUtilities
MASwiftUtilities: missing dependency /System/Library/Frameworks/SwiftUI.framework/Versions/A/SwiftUI
```

Debug, Release and ASan+UBSan exited 1 before binding or guest initialization. To
repeat on a local copy, set `app` to the `.app` directory with its original
`Contents/Frameworks` layout:

```sh
build/dev/bin/macho-run "$app/Contents/MacOS/Logic Pro X"
llvm-objdump-21 --macho --universal-headers "$app/Contents/MacOS/Logic Pro X"
llvm-objdump-21 --macho --arch=x86_64 --chained-fixups \
    "$app/Contents/Frameworks/MASwiftUtilities.framework/Versions/A/MASwiftUtilities"
```

With the [one-getter SwiftUI host image](logic-swiftui-contract.md), the same
unmodified Intel main and frameworks get one dependency further. The GCC
Debug launcher reports `MASwiftUtilities: missing dependency
/usr/lib/swift/libswiftCore.dylib` and exits 1. Discovery still precedes
binding: this run did not execute any initializer or SwiftUI call. Comparing
the generated framework stub with the utility's imports leaves 87 of 88
strong SwiftUI names unresolved.

**Static inventory:** all 49 binaries at the top level of `Contents/Frameworks`
were inspected. Following load commands from the Intel main by bundled install
name reaches all 46 frameworks; the three standalone dylibs are not on those
edges. These 47 Intel slices total 153,803,296 bytes. That exceeded the former
whole-graph snapshot limit; binding now limits simultaneously live source bytes.
They reference 92 distinct absolute install names; 19 match
the 20 host images in the GUI build. This excludes dynamic loads, plug-ins,
and dependencies of the absent macOS system frameworks.

LLVM's `--chained-fixups` reports 34,861 import records across the 47 images.
Of these, 7,258 use the special weak-lookup ordinal `-3`. For positive
ordinals naming absolute providers at baseline `26007ce`, comparing `(install name, symbol)` with
the text stubs from `objc-fixture-test --stubs DIRECTORY` yields 5,655 distinct
strong pairs absent from those stubs. `MASwiftUtilities` has 88 strong SwiftUI
imports. A matching symbol name does not establish ABI or runtime behavior.
The inventory used LLVM's import tables. MacCompat's full fixup walk also
completes for all 47 images: `scripts/missing-imports.py` counts 15,684 missing
strong `(requesting image, absolute provider, symbol)` combinations.

The Intel `MAPlugInGUISwift` dylib contains 37,471 rebases, 4,464 binds and
2,439 imports. All rebase locations and reconstructed target words matched
`llvm-objdump-21 --macho --arch=x86_64 --dyld-info`, including seven with a
nonzero high byte. For example, slot `0x7742f0` encodes target `0x6a6630`
and high byte `0x80`; LLVM reports `0x80000000006a6630`. Mapping tests verify
the stored word after relocation in both supported pointer formats. The real
framework was inspected, not mapped or executed.

On this host, `/usr/bin/time` on the GCC Release `macho-inspect` of the same
main measured 79,896 KiB peak RSS before slice reads and 44,432 KiB after.
The default inspection reports compared byte-for-byte equal, as did the
`--symbols` reports. The memory measurement used the default inspection.

The sparse `MachOGraph` regressions bind a consumer and provider beyond a
4 GiB container offset, check mapped pointer values and absolute diagnostics,
and reject an oversized Intel slice, an oversized architecture table, and a
mismatched foreign header. At baseline `26007ce`, a three-file probe retained two 64 MiB
Intel slices and rejected the third (32 bytes) at the aggregate limit. The
Mach-O unit binary passed 68/68 with the high-byte regression. Full GCC
Debug, ASan+UBSan and TSan suites with guest fixtures under Xvfb each passed
43/43 with no skips. The Clang 21 metadata fuzzer completed 100,000 runs with
ASan+UBSan (`-max_len=32768 -seed=42`).

With the live-source limit, `MachOGraph.BindsMoreThan128MiBOfSelectedSlices`
binds 64, 48 and 35 MiB images and reads back both the entry-to-middle and
the middle-to-tail pointers. The other `MachOGraph` tests cover an exactly
full live budget, a one-byte excess, and changed inputs between passes.
A separately linked executable and two dylibs totaled 157,332,976 bytes:
adding a file-backed 50 MiB constant to each of the three `macho_graph_*.c`
initializer fixture objects reproduced the original failure. The same files
then ran all initializers and returned 73 from `LC_MAIN`. The updated
parser also completed 100,000 ASan+UBSan metadata fuzz runs and 200,000
dyld-opcode runs (seed 5895).

To reproduce the compiled large graph from the repository root, set `BUILD`
to the absolute path of a build with `LOGIC_TEST_GUEST_INITIALIZERS=ON`,
and use the fixture Clang and Mach-O linker on `PATH`:

```sh
(
set -eu
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
startup="$scratch/startup"
mkdir -p "$startup/lib" "$startup/sub"
for image in tail middle root; do
    clang-21 -target x86_64-apple-macos13 -DMACCOMPAT_GRAPH_INITIALIZERS \
        -DMACCOMPAT_GRAPH_EXECUTABLE -c "tests/fixtures/macho_graph_$image.c" \
        -o "$scratch/$image.o"
done
clang-21 -target x86_64-apple-macos13 -x c -c -o "$scratch/pad.o" - <<'C'
const unsigned char source_padding[50 * 1024 * 1024] = {[50 * 1024 * 1024 - 1] = 1};
C
link_image() {
    ld64.lld-21 -arch x86_64 -platform_version macos 13 13 -fixup_chains "$@"
}
tail="$startup/lib/graph_tail.dylib"
middle="$startup/sub/graph_middle.dylib"
link_image -dylib -install_name @rpath/graph_tail.dylib \
    -o "$tail" "$scratch/tail.o" "$scratch/pad.o"
link_image -dylib -install_name @loader_path/sub/graph_middle.dylib \
    -o "$middle" "$scratch/middle.o" "$scratch/pad.o" "$tail"
link_image -e _maccompat_fixture_main -rpath @loader_path/lib \
    -o "$startup/graph_main" "$scratch/root.o" "$scratch/pad.o" "$tail" "$middle"
wc -c "$startup/graph_main" "$middle" "$tail"
MACCOMPAT_TEST_FIXTURE_DIR="$scratch" "$BUILD/bin/macho-initializer-fixture-test" \
    --gtest_filter='*.ReachesExecutableMainAfterInitializers'
)
```

This recipe produced 157,332,880 bytes with Clang/LLD 21.1.8 and returned
73 under GCC Debug, ASan+UBSan and TSan. Symbol-name lengths and the linker version can change
the total slightly; confirm it exceeds 134,217,728 bytes.

### Compatibility checklist

#### Static Logic evidence

Intel chained import records and bind sites (Ubuntu LLVM 21.1.8):

| Link-time provider | Logic Pro X records / sites | MAApplication records / sites |
|---|---:|---:|
| AppKit | 359 / 988 | 1 / 1 |
| libobjc | 62 / 8,044 | 8 / 78 |
| CoreGraphics | 176 / 176 | 0 / 0 |
| Foundation | 246 / 804 | 31 / 31 |
| SwiftUI | 377 / 377 | 337 / 337 |

Read with `llvm-objdump-21 --macho --arch=x86_64 --chained-fixups IMAGE`
(group imports by `lib_ordinal`) and `--dyld-info` (group bind slots by provider).
The main has 77 provider labels, including `_NSApplicationMain` from AppKit,
`_objc_msgSendSuper2` and structure-return sends from libobjc, and 64
`_CGContext…` imports, including save/restore state and image drawing. Its
AppKit imports include 122 class and 42 metaclass symbols. MAApplication's
sole direct AppKit import is the `NSColor` class. The direct loads and bind
sites identify declared dependencies and imports. They do not establish which
APIs run at startup or which providers are loaded later.

- [x] Select and inspect the Intel main, `MAApplication` framework and `es2`
  bundle. These are three samples from the supplied artifact; none is a
  project fixture.
- [x] Decode the main's chained fixups: 5,773 import records, 46,730 bind sites
  and 337,391 rebases. The [inspection probe](#chained-import-and-bind-inspection)
  did not resolve imports or write pointers.

#### Runtime evidence from other programs

- [x] `launch.fixture` exercises bounded graph binding against
  [host images](host-frameworks.md), bundled framework paths, missing weak
  loads, dependency-first initializers and `LC_MAIN` with exit status
  propagation. The fixture suite covers both chained and dyld-info fixups.
- [x] `objc.fixture`, `appkit.nib-application` and `appkit.window` exercise
  compiled Intel Objective-C against libobjc2 and GNUstep. The window
  fixture verifies window creation, key-driven repaint and close via an
  independent X11 observer; it also covers a nib-loaded window and menu
  action. See the [current fixture evidence](../astra-handover.md#compatibility-evidence).
- [x] The unmodified [KeepingYouAwake Launcher](independent-gui-app.md#complete-run-2026-12-05)
  reaches `LC_MAIN`, loads its main nib and exits 0 through `terminate:`.
  It is a background helper; its request to launch the enclosing app fails.
- [ ] Run an unmodified windowed Intel application through startup, input,
  repaint and close. [Sloth](../../DEFECTS.md) still stops during binding;
   [KeyCastr](independent-gui-app.md#keycastr-after-the-application-icon)
   passes the AppKit icon bind and stops at Sparkle's CoreFoundation `NSInputStream` import.
  Neither has reached `LC_MAIN`.

#### Logic requirements still unverified

- [x] Read the unmodified universal executable in graph discovery and
  [inventory the linked app frameworks and host import gaps](#logic-dependency-discovery-on-linux).
- [ ] Resolve the system dependencies and bind the graph within a bounded
  memory budget. Discovery currently stops at `libswiftCore.dylib`; linking and runtime
  compatibility have not been established.
- [ ] Verify Objective-C registration, initializers, `LC_MAIN` and
  `NSApplicationMain` for Logic. The main contains `__init_offsets` and Swift
  metadata; the current Objective-C adapter rejects Swift class metadata,
  and there is no guest Swift core runtime. SwiftUI exports one value getter. Darwin process and
  thread behavior, guest unwinding and dynamic image loading also remain
  incomplete; see the [defect ledger](../../DEFECTS.md).
- [ ] Identify the APIs used to open and render Logic's first window and
  handle input. Static imports include AppKit and CoreGraphics, as well as
  Metal and MetalKit. The fixture repaint verifies a limited CoreGraphics
  path; there is no Metal implementation or Logic rendering trace.
- [ ] After GUI startup, establish plug-in discovery and initialization,
  Core Audio, Audio Units and MIDI behavior. The `es2` inspection, archive
  entries and CoreAudio/AudioToolbox imports provide static evidence only.
  No audio, MIDI or plug-in behavior has been verified.

## Build and inspection measurements

After adding relative Objective-C method lists, touching only
`src/objc/image.cpp` rebuilt one translation unit and updated `liblogic_objc.a`
in Debug (0.59 s with ccache disabled). An opt-in ASan build also relinked its
fixture harness (0.91 s total). Both subsequent Ninja builds reported no work.
Guest fixture cross-linking runs only in the opt-in CTest test and does not
participate in the normal GCC rebuild.

In the Debug profile `objc-pool.unit` had grown to 34.21 s, almost all of it
in death tests: the host's piped core handler (apport) took about 1.07 s per
expected `abort`, and `RLIMIT_CORE=0` does not bypass a piped handler. The
two unit-test executables with death tests now clear the dumpable flag at
startup (`tests/unit/quiet_death_tests.cpp`), which their children inherit.
The same test takes 0.01 s and the Debug suite 3.41 s. These executables no
longer leave a core file on an unexpected crash; run them under GDB instead.

Single wall-clock samples on the development host (GCC 15.2, Ninja, mold, four
build jobs): fresh Debug configure 0.21 s; build with ccache disabled 4.95 s;
tests 3.56 s; CLI-only relink 0.02 s; no-op build below 0.01 s timer resolution.
The incremental rebuild after changes to the public inspector header and its
consumers took 1.56 s with the normal preset. Release inspection of the
77 MB universal application executable took 0.01 s with about 78 MiB maximum
RSS, including whole-file reading and report generation. This is a baseline
for inspection, not a measurement of guest runtime overhead.
