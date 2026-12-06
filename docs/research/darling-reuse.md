# Darling reuse assessment · 2026-12-05

> **Status, 2026-12-05.** The loader sections of this document describe current
> code. The sections about the fixture Objective-C registry, the ColorWindow
> and bridge fixtures, the project's CoreFoundation, AppKit and CoreGraphics
> subsets, the software renderer and the SDL window backend describe code
> that has been removed in favor of the vendored GNUstep libraries; see
> [host images](host-frameworks.md#removed-predecessors). They are kept as a
> record of what was tested and of the Darling sources consulted.

Research target: public `darlinghq/darling` default branch commit
`57ba2a9be62e15e241233c1b78aac842edc3ea5c`; its `src/external/dyld` submodule
is pinned in the parent tree to `d3b7b84eeaa87c5ff666e454996ab7601a369649`.

## Relevant implementations

For the [Hello App fixture](../../tests/fixtures/hello-app/main.m), Cocotron's
[`NSApplication.m`](https://github.com/darlinghq/darling-cocotron/blob/fea5f3222081461c7af4520ec1304a4f7a5ccf88/AppKit/NSApplication.m#L1389-L1410)
validates the three Darwin activation policies and tells its window server
when the policy changes (Christopher J. W. Lloyd, MIT). MacCompat can accept
Regular because its GNUstep process already runs in that mode. It declines
other requests rather than storing a policy that the backend cannot enforce.
No Cocotron code imported; Linux Dock and policy transitions were not tested.
Apple-origin
[`runtime/NSObject.mm`](https://github.com/darlinghq/darling-objc4/blob/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e/runtime/NSObject.mm)
at Darling's objc4 pin (APSL 2.0) shows that
`objc_unsafeClaimAutoreleasedReturnValue` leaves a +0 result. Without Apple's
call-site hand-off, the GNUstep bridge leaves the object for ordinary
autorelease processing; it does not claim a pending object by identity or
copy objc4's return-address protocol.

| Source at inspected revision | What it does | License / test evidence | Reuse decision |
|---|---|---|---|
| [`src/startup/mldr/loader.c`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/startup/mldr/loader.c) (parent blob `a63782cccc2444a1317958798e74288c1b188c68`) | Maps Mach-O segments, uses `LC_SEGMENT_64`, sections, thread state and dylib commands. This is a process loader, not a validating inspector. | Darling parent root [`LICENSE`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/LICENSE), GPL-3.0-or-later. | Do not transplant into the parser: its responsibilities include address-space mapping, page protections and process startup; parser use would couple to loader behavior. Revisit its segment semantics when implementing a loader. |
| [`darling/src/macho_utils_slices.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/darling/src/macho_utils_slices.cpp) (blob `5181ff8a625c64d169e6a20824b1edca222e53b4`) | Fat-slice enumeration/selection; contains real range, alignment, duplicate-architecture and inner-header consistency checks. | File header explicitly says GPL version 3 or later. Darling's [`tests/macho-utils-slices.c`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/tests/macho-utils-slices.c) (blob `934299dfa0b6057506e057ed453e7a202930785e`) exercises generated thin/fat files. Its comments say some “best slice” platform rules were observed on macOS 26.7.3 (x86_64), not documented behavior. | Useful design and regression-test reference, but not a drop-in parser: depends on Apple Mach-O headers, memory mapping, Clang blocks, dyld's private `MachOFile.h`/`GradedArchs`, and executes macOS slice-ranking policy. We implemented a project-owned, bounds-checked subset instead and did not copy Darling code. Do not import its undocumented platform policy into the inspector. |
| [`tests/macho_arch_names.c`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/tests/macho_arch_names.c) | Integration tests for Darling's public architecture-name functions. | Same parent GPL-3.0-or-later; tests exercise macOS 26 observations. | Useful future reference if implementing the `mach-o/utils.h` API; not needed by this CLI. |
| [`src/external/xnu`](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/external/xnu) submodule, commit `49d79c28140d7621df1ee3926d58a8ea78372c26` | Mach kernel sources and Mach-O declarations consumed by Darling. | Apple-originated source carries Apple Public Source License headers; do not assume Darling's top-level GPL covers vendored Apple text. | Use as a reference only after per-file license review. This project does not copy SDK headers. |

Darling's top-level build intentionally selects Clang and compiles Mach-O slices;
that large runtime cannot be adopted as this GCC-only inspector's implementation.
Its cctools submodule points at revision `3580428d4ccc2bf791831da8381d21dabffe69d5`;
porting an entire toolchain dependency solely to parse one file would exceed the
current need.

For file-backed slice selection, the pinned `macho_utils_slices.cpp` uses
[`fstat` and a read-only mapping of the whole file](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/darling/src/macho_utils_slices.cpp#L263-L281).
Its callback borrows bytes from that mapping. MacCompat uses its own selector
for both memory and random-access reads and validates every architecture entry.
The graph binder fingerprints the discovery reads. It verifies those bytes on
the staging pass and maps from the same bounded buffer; only a needed provider's
original trie outlives that pass. The pinned dyld's
[`MachOLoaded.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/MachOLoaded.cpp#L183-L200)
(Apple APSL 2.0) uses mapped link-edit data; Darling's
[`mldr/loader.c`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/startup/mldr/loader.c#L426-L453)
(parent GPL-3.0-or-later) maps from a file descriptor. Neither supplies the
input-identity or original-trie lifetime contract above. No source imported.

## Current project's scope and confidence

The C++ parser defines the needed on-disk field widths and reads by byte order;
it does not include Apple or Darling Mach-O headers. The tests synthesize minimal
well-formed images and mutate fields to create boundary failures. There was no
redistributable real Mach-O file or cross-linker in the repository/toolchain.
The pre-existing local `.dmg` is proprietary user data, was not opened, and is
not used as a fixture. Therefore the parser has deterministic structural tests,
but not yet a differential test against `otool` or a real Intel macOS binary.

Darling is GPL-3.0-or-later; this project is now marked GPL-3.0-or-later. No
Darling file was imported, so no Darling notice was copied into project source.
If later reuse occurs, pin the file-level commit and transitive dependencies,
retain the original headers, add exact license/patch records, and run the upstream
behavioral test through the project's boundary.

## Loader metadata follow-up

At the same dyld submodule pin, [`dyld3/MachOFile.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/MachOFile.cpp)
implements UUID extraction and the install-name/version queries on an already
validated image. [`dyld3/MachOAnalyzer.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/MachOAnalyzer.cpp)
validates embedded paths and interprets chained fixups in a larger loaded-image
context. Both files are Apple-origin APSL 2.0 and rely on private dyld types,
Apple Mach-O layouts and Clang blocks. They were used as behavioral references;
no code or headers were imported. The inspector extends its existing bounded
byte readers instead. See the [loader baseline](loader-baseline.md) for
independent comparisons with real images.

## Segment mapping

The pinned Darling [`mldr/loader.c`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/startup/mldr/loader.c)
has no file-local license notice; the parent project distributes it under its GPL
license. Its `load` routine depends on `mldr.c`'s two-pass architecture macros,
Mach-O headers, and patched dyld startup state. It skips `__PAGEZERO`, adds
the slice offset, and explicitly zeros the tail of a partially backed page
before mapping the rest of BSS. The executable segment protection policy is
described there as a workaround.

MacCompat adopts the segment and zero-fill semantics with an independent
implementation using the existing byte parser. A single anonymous reservation
allows exact copying and rollback without fixed address replacement or an open
file descriptor. No Darling code or headers were copied. Segment flag values
were checked against [`xnu-8796.121.2` `loader.h`](https://github.com/apple-oss-distributions/xnu/blob/xnu-8796.121.2/EXTERNAL_HEADERS/mach-o/loader.h)
(Apple APSL 2.0); only layout facts were used.

## Chained rebases

At dyld pin `d3b7b84eeaa87c5ff666e454996ab7601a369649`, the Apple-origin
[`fixup-chains.h`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/include/mach-o/fixup-chains.h)
defines the payload and on-disk pointer fields.
[`MachOLoaded.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/MachOLoaded.cpp)
walks and applies chains, while `MachOAnalyzer.cpp` validates starts and import
records. The files carry Apple Public Source License 2.0 headers. Their loaded
image casts, private dyld diagnostics/types and Clang blocks make direct reuse
unsuitable for MacCompat's GCC byte parser. No files or code were imported.
MacCompat implements the documented Intel rebase layout with explicit byte
reads, a prevalidated write set, and writes during segment staging.

For the upper byte observed in `MAPlugInGUISwift`, the same pin's
[`Generic64::unpackedTarget`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/MachOLoaded.cpp#L1068-L1071)
places the 8-bit field in bits 56–63. The [rebase application](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/MachOLoaded.cpp#L1294-L1302)
distinguishes address and offset formats. MacCompat validates only the address
part against the image and restores the high byte in the stored integer word.
The [LLVM comparison](loader-baseline.md#logic-dependency-discovery-on-linux)
covers all seven such rebases in that framework. No code was imported.

For import and bind inspection, the same pin's APSL 2.0 sources
`MachOAnalyzer.cpp` (`forEachChainedFixupTarget`) and `MachOLoaded.cpp`
(`Generic64` and `isBind`) distinguish the library ordinal in an import
record from the import-table index in a bind slot. The narrow ordinal
encoding keeps positive values through 240; the wide format keeps values
through 65520. The on-disk header specifies the unsigned 8-bit bind-slot
addend, independently of the import-table addend. MacCompat uses those
layouts with explicit bounds, library-count and NUL-termination checks;
no Darling or Apple code was imported.

## Dyld-info opcodes

Darling runs Apple's dyld inside the guest, so its handling of
`LC_DYLD_INFO` is the pinned dyld's `dyld3/MachOAnalyzer.cpp`
(`forEachRebase`, `forEachBind`, `invalidBindState`) and
`src/ImageLoaderMachOCompressed.cpp`. Both carry Apple APSL 2.0 headers and
depend on dyld's loaded-image types, diagnostics and Clang blocks; Darling's
own GPL `mldr` leaves fixups to dyld. No code was imported. MacCompat took
these facts from the source: opcode values (checked against the pinned XNU
`loader.h`), the terminator ending a regular table but only separating
lazy entries, lazy entries being implicit pointer binds limited to seven
opcodes, unsigned wrapping of segment offsets, and dyld's requirement that
pointer fixups lie in writable, non-executable segments. MacCompat decodes
into its existing fixup records and is stricter about file-backed slots,
rebase targets and overlaps.

LLVM 21.1.8 `llvm-objdump` and `llvm-nm` (Apache-2.0 with LLVM exception)
are used only as an external oracle through `scripts/compare-dyld-info.py`.

## Export lookup

The pinned Apple-origin `dyld3/MachOLoaded.cpp` (`trieWalk`,
`findExportedSymbol`) and `dyld3/MachOFile.cpp` (`read_uleb128`) are APSL 2.0.
The lookup code combines trie walking with dyld image state, private
diagnostics and recursive dependency resolution. MacCompat uses it as a
format reference and independently bounds every node, terminal and edge
against byte spans; no upstream code was copied. Export flags were checked
against the pinned XNU `loader.h` above.

## Explicit-provider binding

At the same Darling dyld pin,
[`dyld3/ClosureBuilder.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/ClosureBuilder.cpp)
(`addChainedFixupInfo`, `wmo_missingSymbolResolver`) builds import targets
and uses a null target for missing weak imports. `MachOLoaded.cpp`
(`fixupAllChainedFixups`) indexes that target table and adds the slot addend.
Both carry Apple APSL 2.0 notices. The implementation depends on Clang blocks,
dyld closures and shared-cache state. MacCompat uses the observed two-stage
binding semantics with its own bounded decoder and mapping owner. No upstream
code was imported.

## Dependency discovery and run paths

At the same dyld pin, `ClosureBuilder::expandAtExecutablePath` uses the
main program load path, including for dependent images' `LC_RPATH` entries.
MacCompat resolves this relative to its canonical main image and retains
its own candidate containment checks. It does not port the APSL 2.0 source or
implement Darling's policy for restricted processes.

The pinned Apple-origin `dyld3/ClosureBuilder.cpp` (APSL 2.0;
`expandAtLoaderPath`, `forEachResolvedPathVar`, `recursiveLoadDependents`)
expands `@loader_path` relative to the image that owns the reference and
searches `LC_RPATH` from the requesting image back through its loaders.
The implementation also handles shared-cache state, environment overrides,
upward dependencies and closures. MacCompat implements the bounded
filesystem discovery subset against the existing inspector instead of
importing the closure builder or its dependencies.

The app-bundle launcher uses that same resolver with `.app/Contents` as
its local file boundary. This admits sibling `Frameworks` references
without taking on Darling's system search policy.

## Bind a discovered graph

The same pinned `ClosureBuilder.cpp` (`recursiveLoadDependents`,
`addChainedFixupInfo`) records dependencies in load-command order and builds a
resolved target table per image. `MachOLoaded.cpp` applies that table to
chained slots. Both are Apple APSL 2.0 sources. MacCompat reuses its own
path discovery, decoders, export lookup and mapping owner for an acyclic
subset, without importing closure serialization, shared-cache logic or
upstream code.

### Missing weak libraries

At the same Darling dyld pin, the Apple APSL 2.0 sources
`src/ImageLoader.cpp` (`recursiveLoadLibraries`) and
`dyld3/ClosureBuilder.cpp` (`recursiveLoadDependents`, `wmo_dependent`,
`wmo_missingSymbolResolver`) preserve the dependency slot when a weak
library is unavailable. The legacy loader leaves its image pointer null;
the closure builder uses `kMissingWeakLinkedImage` and can emit an
absolute zero target for an unresolved weak import. The checked-in
`testing/test-cases/dylib-static-weak-link.dtest` sources exercise a null
weak data reference when the dylib is missing and an ordinary value
when present. They have no in-file license notices.

MacCompat implements the ordinal-preserving case independently, using
an empty optional image index and its existing zero-target binding path.
Only missing providers are tolerated: it preserves errors for malformed
files, root containment, and strong imports, and retains its addend
restriction. The SDK-free local fixture exercises the present and absent
cases through both fixup formats. No Darling source or headers were
imported.

### Cocoa host image

At the Darling parent pin above, [`src/frameworks/dev-stubs/Cocoa`](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/dev-stubs/Cocoa)
builds a Mach-O development stub linked to `system` and Foundation.
`src/main.m` and `src/classes.m` carry the Darling GPL-3.0-or-later notice.
This stub does not provide the existing GNUstep AppKit and Foundation symbols
or MacCompat's AppKit overrides. MacCompat routes the Cocoa install name to
its existing providers and takes no Darling code for this image.

### Quartz Composer view

At the same Darling pin, [`src/frameworks/Quartz`](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/Quartz)
builds a Mach-O umbrella and re-exports multiple frameworks. The GPL-3.0-or-later
`src/Quartz.c` contains stub logging setup. The `QuartzComposer` subframework's
GPL-3.0-or-later `src/QCView.m` and `include/QuartzComposer/QCView.h` define an
`NSObject` subclass using `darling-stub-forwarding.h`; they supply no view
decoding, layout or composition playback to reuse. MacCompat uses GNUstep
`NSView` for the archived view and independently implements the three explicit
failure/status methods KeyCastr calls. No Darling source was imported.

### QuartzCore path and animation

The pinned [Darling Cocotron QuartzCore](https://github.com/darlinghq/darling-cocotron/tree/fea5f3222081461c7af4520ec1304a4f7a5ccf88/QuartzCore)
has working `CAShapeLayer` and `CABasicAnimation` implementations.
`CAShapeLayer.m` (Lubos Dolezel, GPL-3.0-or-later) uses copied paths and
retained colors, with drawing through CoreGraphics and its layer renderer.
`CABasicAnimation.m` stores endpoints in the animation base classes;
`CAAnimation.m` carries a GPL-3.0-or-later notice. The complete library
depends on Darling's CoreFoundation, Onyx2D, OpenGL, IOSurface, and other
frameworks. MacCompat adapts the shape ownership code with its notice
preserved and uses GNUstep paths and drawing in place of that renderer.
The end-to-end fixture tests mutation isolation, fill, stroke, and the
actual opacity fade. See the [dependency record](../../third_party/README.md)
for the exact adapted file.

### Carbon keyboard layout

The [Darling Carbon pin above](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/Carbon)
re-exports HIToolbox. `HIToolbox/src/TextInputSources.mm` stores layout data
in a retained dictionary, takes the `uchr` data from the CoreGraphics backend
through `_CGSCopyCurrentKeyboardLayoutInfo`, and returns borrowed properties.
`HIToolbox/src/Events.cpp` returns type zero from `LMGetKbdType`; `constants.c`
defines the property and notification strings. Those files have no in-file
license notice; Darling's parent repository is GPL-3.0-or-later.

The pinned Cocotron `CoreGraphics/DarlingUnicodeKeyLayout.h` (MIT) generates
`uchr` records across X11 and Wayland; its general encoder also handles
third-level modifiers, dead keys, and sequences. The parent project's
`CoreServices/src/CarbonCore/UnicodeUtilities.cpp` decoder (GPL-3.0-or-later)
reads them. MacCompat reuses the retained dictionary ownership pattern and
its existing physical keycode map. Its narrow fixed table comes directly
from the active XKB map using the documented `UCKeyboardLayout` format,
without the CGS backend or general encoder. MacCompat adapts the direct
character, modifier and key-action behavior from `UCKeyTranslate` in the
pinned decoder. That decoder follows type-table offsets from a pointer
with no byte length; the adapted path checks live snapshot identity and
uses fixed layout bounds instead. The upstream notice is preserved in
`keyboard_layout.m`; see the [dependency record](../../third_party/README.md).

### CoreServices legacy type identifiers

At Darling parent commit `57ba2a9be62e15e241233c1b78aac842edc3ea5c`,
[`LaunchServices/constants.c`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/CoreServices/src/LaunchServices/constants.c)
defines `kUTTypeApplication`, `kUTTypeBundle` and `kUTTypePNG` as
`CFSTR` pointers. `include/LaunchServices/UTCoreTypes.h` declares all
three as `extern const CFStringRef`; both files have no file-local
license notice and are covered by the parent GPL. The CoreServices
build re-exports LaunchServices. Darling's separate `UTType.m`
(Lubos Dolezel, GPL-3.0-or-later) implements queries against its
LaunchServices registry.

MacCompat uses the three identifier values and the pointer ABI with
its existing GNUstep string ownership. It imports no Darling code,
headers, registry or dependencies for these exports. No native
macOS oracle was run; the guest fixture exercises the imported object
values and ownership, and the ImageIO fixture uses the PNG identifier.
Darling's `tests/src/uttype_conformance_and_tags.m` exercises the modern
registry and tag APIs and was outside this subset.

### libcompression

At the [Darling parent pin](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/libcompression),
`src/libcompression/src/compression.c` implements buffer and stream calls
over zlib, liblzma, LZFSE, LZ4 and Brotli. Its LZMA streams use XZ framing
through Darling's liblzma pin `9f53b9bcc4c8abf5d5a439d0bd21c34a62fb937f`.
The adapter contains no image initializer. Sparkle's in-process binaries
issue no compression imports in the [observed Intel graphs](independent-gui-app.md#sparkle-after-libcompression);
the separately launched delta helpers do. The current launcher therefore
defers the dependency under a no-import rule. No Darling code or codec
dependency was imported.

### IOKit power assertions

Darling pins [`darling-iokituser` at `10e3f172`](https://github.com/darlinghq/darling-iokituser/tree/10e3f17273f566b66d0cb8a6b6c5728931dff80c).
`pwr_mgt.subproj/IOPMAssertions.c` and `IOPMLibPrivate.c` are Apple-origin
APSL 2.0. `IOPMCopyAssertionsByProcess` uses `_pm_connect` to find `powerd`
through the Mach bootstrap service, then `io_pm_assertion_copy_details`
and Core Foundation serialization to fetch the assertions. A null output
slot is a bad argument. When connection fails, the copy routine returns
`kIOReturnNotFound` before writing the caller's slot. The signed `IOReturn`
and error bit patterns come from
[Darling's XNU pin](https://github.com/darlinghq/darling-xnu/blob/49d79c28140d7621df1ee3926d58a8ea78372c26/iokit/IOKit/IOReturn.h)
(also APSL 2.0). MacCompat implements those two failure outcomes
independently. No upstream code or Mach transport was imported.

### ImageIO icon reads and writes

Darling's pinned [`src/frameworks/ImageIO`](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/ImageIO)
implements source/destination operations in `src/CGImageSource.m` and
`src/CGImageDestination.m`, over Onyx2D image providers, decoders and
destinations. The files have no individual license header; the parent
repository is GPL-3.0-or-later. The build also links Darling CoreFoundation,
Foundation and `darling_texturecodec`. `CGImageProperties.m` confirms
the `PixelWidth` and `PixelHeight` key strings. None of that code or
those additional dependencies was imported. MacCompat uses the existing
GNUstep GUI PNG codec, plus an independent bounds-checked scanner for
the PNG records in Sloth's ICNS icon.

### Security imports in Sparkle

The pinned Darling parent points `src/external/security` to
[`darling-security@0c5fa107`](https://github.com/darlinghq/darling-security/tree/0c5fa10702cf4e9c2ab541d0db6517d199060e9d).
The paths below are relative to that revision.

| Source | Implementation and reuse decision |
|---|---|
| `OSX/libsecurity_authorization/lib/Authorization.c`, `Authorization.h`, `AuthorizationDB.h` | The C implementation carries an Apple copyright notice without an in-file license grant; the headers carry APSL 2.0 notices. The client sends synchronous XPC requests to `authd`, returning `errAuthorizationInternal` when that connection is unavailable. MacCompat uses the status and signatures as references; an authorization service requires the missing XPC/Mach stack. |
| `OSX/libsecurity_codesigning/lib/SecStaticCode.cpp`, `SecCode.cpp` and `OSX/sec/Security/SecImportExport.c` | The Apple-origin APSL 2.0 sources use `DiskRep`, Security's CF runtime types, requirement evaluation, and the Security key/keychain import machinery. None is a standalone verifier or key parser. |
| `OSX/libsecurity_transform/lib/SecTransform.cpp`, `SecDigestTransform.cpp` | Neither file carries an in-file license notice. They use Security's transform graph, CoreFoundation and digest implementation. Only the ABI and the three string values were used. |

No Darling code, headers, or dependencies were imported. The adapter reports
the unsupported operations with Darwin failure values and creates error
objects with the existing GNUstep Foundation provider.

### ServiceManagement job submission and removal

At the same [Darling parent pin](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/ServiceManagement):

| Source | Implementation and reuse decision |
|---|---|
| `ServiceManagement.c`, `include/ServiceManagement/ServiceManagement.h`, `include/ServiceManagement/SMErrors.h` | No in-file license notices; the parent is GPL-3.0-or-later. These define the two exported domain strings, the legacy C ABI and `kSMErrorServiceUnavailable` (`7`). |
| `SMLegacy.m`, `SMInternal.h`, `SMAppService.m` | GPL-3.0-or-later notices (Lubos Dolezel or the Darling Team). Legacy submission converts a job dictionary to launchd data, removal submits a label and optionally polls, and the shared transport calls `launch_msg`. Darling uses one launchd for both domains and does not enforce authorization for these calls. MacCompat has no launchd and does not adopt that policy. It implements only the unavailable-service result described by `SMLegacy.m`, with no host job operations. |
| `tests/src/servicemanagement_legacy.m` (relative to the parent repo) | Lubos Dolezel copyright, no in-file license grant. It exercises real launchd operations and records native observations for bad job descriptors. It requires launchd; MacCompat instead tests the no-service ABI with a separate SDK-free guest. |

Darling pins [`darling-corefoundation`](https://github.com/darlinghq/darling-corefoundation/blob/5e72ecad5758ed2cd78338312e0e88760fb31e27/CFError.c)
at `5e72ecad5758ed2cd78338312e0e88760fb31e27`. Its Apple-origin APSL 2.0
`CFError.c` dispatches `CFErrorGetCode` to `-[NSError code]` for bridged
errors, with a separate path for native CF objects. MacCompat only needs
the Foundation-backed path and uses GNUstep's `NSError`. No upstream source,
headers or dependencies were imported.

### SystemConfiguration console user

Darling pins [`darling-configd@fb73bb6c`](https://github.com/darlinghq/darling-configd/tree/fb73bb6cd0a3721549cc0ca9965e8b64082a1b6b).
`SystemConfiguration.fproj/CMakeLists.txt` builds
`darling/src/SystemConfiguration.fproj/stubs.cpp` (no in-file license
notice) and excludes `SystemConfiguration.fproj/SCDConsoleUser.c`.
The built shim uses the caller's POSIX UID/GID and looks at `$USER` or
the password database. That data does not establish a guest console
session, so the shim was not reused.

`SystemConfiguration.fproj/SCDConsoleUser.c` and
`SCDynamicStoreCopySpecific.h` carry Apple APSL 2.0 notices. The Apple
implementation queries the console-user key via `SCDynamicStoreCopyValue`
and returns null on a missing record without writing the optional UID/GID
outputs. The widths of the output slots were checked in the pinned
Darling XNU `bsd/sys/_types.h`. MacCompat implements this no-record
behavior independently; it has no dynamic store or `SCError` API, so the
reference client's `kSCStatusNoKey` side effect is outside the subset.
No upstream code, headers, or dependencies were imported.

### WebKit release notes

At the [Darling parent pin](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/WebKit),
`WKWebView.m`, `WKWebViewConfiguration.m`, `WKUserScript.m`,
`WKUserContentController.m`, and `WKContentRuleListStore.m` carry Lubos
Dolezel's 2017 GPL-3.0-or-later notice. The facade delegates to
`WKWebViewBackend`; its default `WKUnavailableWebViewBackend.m` (Lubos
Dolezel, 2026, GPL-3.0-or-later) reports an asynchronous failure through
libdispatch. `WebView.m` has no file-local notice and only constructs the
legacy placeholder. `WebKit.m` contains the limited `WebPreferences`
implementation with the 2017 GPL-3.0-or-later notice.

The separate [`darling-webkit@7fb2a4b4`](https://github.com/darlinghq/darling-webkit/tree/7fb2a4b4c3f6fab752cf0c42384d7894e7edc3da)
fork has actual modern and legacy engines. `Source/WebKit/UIProcess/API/Cocoa/WKWebView.mm`
carries a two-clause BSD notice; `Source/WebKitLegacy/mac/WebView/WebView.mm`
carries a three-clause BSD notice. Its `Source/WebKit/PlatformMac.cmake`
requires WebKitLegacy and a broader Darwin stack (including
ApplicationServices, Security and AVFoundation). Its macOS port and
process model do not integrate directly with this launcher.

MacCompat adapts the `WKUserScript` initializer and immutable-copy behavior
and `WKWebViewConfiguration` ownership in `compat/appkit/gnustep/webkit.m`,
retaining the original notice. The view and callback layer use GNUstep
AppKit and its run loop. No engine, forwarding stubs, or Darling
framework dependencies were imported. The SDK-free guest exercises the
adapted ownership and both notes views; Darling's tests depend on its
runtime and were not run here.

### ApplicationServices Process Manager

At the [Darling parent pin](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/ApplicationServices),
the umbrella re-exports `HIServices`. Its `src/Processes.cpp` (Lubos
Dolezel, 2012–2013, GPL-3.0-or-later) checks process existence with
signal zero and uses `_LSASNCreateWithPid`, `_LSASNExtractHighAndLowParts`,
and `_LSCopyApplicationInformationItem`. The last three resolve in
`src/frameworks/CoreServices/src/LaunchServices/LSRunning.m` (Lubos
Dolezel, 2020, GPL-3.0-or-later): the ASN encodes `{0, pid}`, and the
display name comes from `proc_pidpath` and bundle metadata. The ABI
fields and status values were checked in the Apple APSL 2.0
`basic-headers/MacTypes.h`, and in
`HIServices/include/HIServices/Processes.h` and
`src/frameworks/CoreServices/include/CarbonCore/MacErrors.h`
(no in-file license notices). No headers were copied.

MacCompat adapts the PID check, PSN translation, and output handling in
`compat/application_services/application_services_image.cpp` with its notice intact.
It uses the canonical guest path and the existing bounded plist reader
for the current guest, and Linux's executable link for other processes.
No LaunchServices, XPC, private CoreFoundation, or window-server code
was imported. The GPL-3.0-or-later `tests/src/process_manager.c` records
native observations for the error codes and self/bundle name behavior.
The project fixture exercises those cases through the Mach-O ABI rather
than linking Darling's full test.

### Foundation NSZeroRect

Darling pins [`darling-foundation@fda45432`](https://github.com/darlinghq/darling-foundation/tree/fda45432816b6eb92c868c4ac64f169339a38490).
`include/Foundation/NSGeometry.h` declares `NSZeroRect` as exported
constant data and aliases `NSRect` to `CGRect` on LP64.
`src/NSGeometry.m` defines the zero-valued aggregate. It carries Stuart
Crook's PureFoundation LGPL notice; the repository includes LGPL 2.1.
The header carries no file-local notice. The LP64 field types and order
are defined in Darling CoreFoundation's pinned
[`darling-swift-corelibs-foundation` `CFCGTypes.h`](https://github.com/darlinghq/darling-swift-corelibs-foundation/blob/bec43f6507ca3f8373b51e97b1cfb80b58ce8845/CoreFoundation/Base.subproj/CFCGTypes.h).
MacCompat implements the ABI value in its GNUstep host table without
copying source or bringing over the Foundation or CoreGraphics dependencies.

### Foundation URL sessions

At [`darling-foundation@fda45432`](https://github.com/darlinghq/darling-foundation/tree/fda45432816b6eb92c868c4ac64f169339a38490),
`include/Foundation/NSURLSession.h` declares the Objective-C API. The
transport lives in [`darling-cfnetwork@0ae8a66c`](https://github.com/darlinghq/darling-cfnetwork/tree/0ae8a66c5d13ac695bcba7c6b7ffc661ab2e0b7f).
`src/URL/NSURLSession.m` carries an Apportable copyright notice;
`NSURLSessionCurl.m` documents its Swift Corelibs-inspired design and
loads `/usr/lib/libcurl.4.dylib` for the Mach-O runtime; the curl error
mapping file carries a GPL-3.0-or-later notice. CFNetwork also depends on
Darling Foundation, CoreFoundation, libdispatch, SystemConfiguration,
and Security. Its tests cover local transfers and error codes.

The existing GNUstep Base pin supplies the same entry points (LGPL)
using a work-thread run loop and libcurl. MacCompat enables and tests
that implementation with the native system library. It imports no
Darling session code, headers or test code.

### libSystem assertion failure

At the [`darling-Libc` pin](https://github.com/darlinghq/darling-Libc/blob/c0cd6950468ffbc0b29ef37322badee49da61054/gen/FreeBSD/assert.c),
`gen/FreeBSD/assert.c` defines `__assert_rtn`. It distinguishes a named
function, a null function, and the `(const char*)-1` legacy sentinel
used by `include/assert.h` in place of `__eprintf`. The implementation
has a three-clause Berkeley notice; the header carries a four-clause
Berkeley/USL notice. The implementation prints to stderr through
Darwin's `_simple` helpers, records CrashReporter metadata when
available, and aborts.

MacCompat implements the three diagnostic forms and terminating
behavior with the host's stdio and `abort`. It does not import the
Darling files, the `_simple` library, or CrashReporter support.
`launch.fixture` checks the text and terminating signal on Linux in
both Mach-O fixup formats; no macOS runtime comparison was run.

### libSystem byte clearing

At the [`darling-libplatform` pin](https://github.com/darlinghq/darling-libplatform/tree/86b6ef2958d5275d7f075cc11aef65275783394b),
`xcodeconfig/libplatform.aliases` maps Mach-O `___bzero` to
`__platform_bzero`. The Intel implementation in `src/string/x86_64/bzero.S`
calls the platform fill routine with a zero byte and restores the original
destination in RAX, despite the `void` declaration. Its comment reports
that behavior on native Intel macOS and under Rosetta.
`tests/darling_bzero_return_regress.c` checks the pointer and the filled
bytes. The assembly, alias list and test carry no file-local license
notice; the repository license is Apache-2.0. The Apple-origin
`src/string/generic/bzero.c` and `private/platform/string.h` carry APSL 2.0
notices.

MacCompat uses the host fill routine behind a pointer-returning adapter,
with no memory access at length zero. No Darling source, SDK headers or
platform fill dependencies were imported. The project's own guest fixture
tests the result and neighboring bytes; no native macOS probe was run.

### libSystem unified logging

Darling pins [`darling-libtrace@733930ed`](https://github.com/darlinghq/darling-libtrace/tree/733930ed0a9374c9feb344cfec4e81317b25d2e6).
`include/os/log.h` declares the six-argument packed emitters.
`libsystem_trace/os_log.c` forwards `_os_log_error_impl` to
`_os_log_impl`, which sends an ASL record and optionally echoes to stderr
in `OS_ACTIVITY_DT_MODE`. `os_log_create.c` interns Darwin OS objects by
subsystem and category; `unpack_buffer.m` decodes compiler-generated
commands using `libsbuf` and Foundation. The implementation files carry
the PureDarwin project's BSD-2-Clause notice, also in `LICENSE.txt`.
The Mach-O library uses ASL, Darwin OS objects, dispatch and XPC
headers. The host creation, decoder/pack, and stderr tests passed at
the pin (`tests/host/run-create.sh`, `run.sh`, `run-stderr.sh`).

MacCompat follows the emitter forwarding and interned-handle behavior.
The adapter uses retained GNUstep objects and the existing Linux logger;
it independently recognizes only the record Sparkle emits. It does not
import the decoder, Darwin headers, ASL or their dependencies. Darling's
tests cover its own implementation; `libsystem.os-log` exercises this
adapter through real Mach-O imports. No native macOS comparison was run.

### libSystem bounded random numbers

At the [`darling-Libc` pin](https://github.com/darlinghq/darling-Libc/tree/c0cd6950468ffbc0b29ef37322badee49da61054),
`include/stdlib.h` declares `uint32_t arc4random_uniform(uint32_t)`.
`gen/FreeBSD/arc4random.c` forwards the Intel shared libc call to
`ccrng_uniform`. The pinned
[`darling-corecrypto`](https://github.com/darlinghq/darling-corecrypto/blob/d5d523c28ae557db134d9ab937b642aa118b2c38/src/ccrng.c)
implementation uses a remainder without rejecting biased samples and
has no zero-bound check. The alternate libc branch returns zero for
bounds below two and uses rejection sampling.

The libc implementation carries the Mazières and Miller ISC-style
notice; the header carries Apple APSL 2.0 and Berkeley notices.
The corecrypto source has no file-local notice and its repository
includes the GPLv3 text. Libc's BSD-2-Clause `tests/arc4random.c`
uses the Darwin test harness to stress several RNG entry points.
No upstream code or RNG dependencies were imported or run.

MacCompat binds only `arc4random_uniform` directly to glibc. Its
documented unbiased range, zero-bound result, and 32-bit calling
convention suit the guest. The fixture checks range and ABI, and no
native macOS comparison was run.

### libSystem descriptor close

At the [`darling-xnu` pin](https://github.com/darlinghq/darling-xnu/tree/49d79c28140d7621df1ee3926d58a8ea78372c26),
`gen/bsdsyscalls/_close.S` emits the Intel `_close` stub for syscall 6,
with `cerror` as its error path. `libsyscall/custom/SYS.h` sends that
call to Darling's emulation dispatcher. Its `impl/unistd/close.c` under
`darling/src/libsystem_kernel/emulation/src/xnu_syscall/bsd/` checks
cancellation before calling `sys_close_nocancel`. That routine handles
guarded descriptors and kqueue, clears per-descriptor state, and for
ordinary descriptors makes one Linux close syscall and translates the
error using `src/conversion/errno.c`.

The generated stub and the Darling close and conversion sources have
no file-local notices. `libsyscall/custom/SYS.h` carries Apple's APSL
2.0 notice and NeXT attribution; `bsd/kern/kern_descrip.c` carries Apple,
Berkeley, and USL notices. `bsd/man/man2/close.2` carries a four-clause
Berkeley notice. The upstream `tests/kqueue_close.c` exercises a race
with `kevent` and needs kqueue and the Darwin test harness.

MacCompat reuses its own `_write` syscall and errno path to close an
ordinary Linux descriptor once. The local file-services draft wraps
libc `close`; the guest path uses the raw syscall, consistent with the
existing I/O boundary while guest cancellation is unavailable. No
Darling code was imported. The project fixture does not exercise
kqueue, guarded descriptors, or native macOS behavior.

### libSystem stream closure

In [`darling-Libc@c0cd6950`](https://github.com/darlinghq/darling-Libc/tree/c0cd6950468ffbc0b29ef37322badee49da61054),
`stdio/FreeBSD/fclose.c` rejects null with `EFAULT`, flushes via
`__sflush`, calls the stream's close callback even after a flush
error, and releases the stream. `fopen.c`, `fwrite.c`, `fileno.c`,
and `flags.c` use the same Darwin stdio internals. These sources
carry Berkeley notices (including the Chris Torek attribution in
the close implementation); `include/stdio.h` and `include/_stdio.h`
carry Apple APSL 2.0 and Berkeley notices. The Darwin structure and
inline macros access fields such as `_flags` and `_file` directly.

The local draft delegates close to host stdio, which is suitable for
Sparkle's opaque call path. MacCompat uses that approach with its
existing Darwin errno slot and exports the stream producer and a small
set of companion calls. No Darling code or headers were imported.
The Darwin `tests/fflush.c` ENOSPC test uses `darwintest` and a mounted
disk image; the Linux fixture instead uses `/dev/full`, and a unit
test uses a nonblocking pipe. No native macOS test was run.

### libSystem formatted string input

At the [`darling-Libc` pin](https://github.com/darlinghq/darling-Libc/tree/c0cd6950468ffbc0b29ef37322badee49da61054),
`stdio/FreeBSD/sscanf.c` consumes the native argument list and delegates
to `vsscanf_l` in the current locale. `vsscanf.c` builds a Darwin
`FILE` over the input string, then invokes the scanner in `vfscanf.c`.
These files carry Berkeley notices with individual contributor
attributions (Chris Torek and Donn Seeley for the entry points).

MacCompat follows the variadic forwarding approach but uses host
`vsscanf`, avoiding Darwin `FILE`, locale internals, and a second
formatted-input parser. It preserves host errno and reports host
errors in the guest errno slot. No source or headers were copied,
and no native macOS differential test was run.

### Distributed keyboard-layout notification

At the pinned [`darling-swift-corelibs-foundation` revision](https://github.com/darlinghq/darling-swift-corelibs-foundation/blob/bec43f6507ca3f8373b51e97b1cfb80b58ce8845/CoreFoundation/AppServices.subproj/CFNotificationCenter.h),
the Apache-2.0-with-runtime-exception header declares the callback and the
`CFIndex`-sized suspension behavior. There is no notification center
implementation in that source tree. Darling's pinned
[`TextInputSources.mm`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/Carbon/HIToolbox/src/TextInputSources.mm)
has no file-local notice and obtains a snapshot from CoreGraphics.
The GPL-3.0-or-later [`CGSConnectionX11.m`](https://github.com/darlinghq/darling-cocotron/blob/fea5f3222081461c7af4520ec1304a4f7a5ccf88/CoreGraphics/X11.backend/CGSConnectionX11.m)
invalidates that snapshot on XKB map and group events; posting the
distributed notification is left as a TODO.

MacCompat reuses its existing Layout/TIS snapshot and the run-loop watcher
pattern used by its GNUstep dispatch bridge. It registers its own XKB
event connection and implements only the callback matching KeyCastr's
call sites. No Darling or Cocotron source was copied.

### Darwin descriptor opening

At the [`darling-xnu` pin](https://github.com/darlinghq/darling-xnu/tree/49d79c28140d7621df1ee3926d58a8ea78372c26),
the emulation `impl/fcntl/open.c` delegates to its `openat` layer,
which applies Darling's per-thread working directory and cancellation
policy. The emulation `open.c` has no file-local notice.
`bsd/sys/fcntl.h` defines the guest flags, and `bsd/man/man2/open.2`
describes the final-symlink behavior. Apple's VFS path in
`bsd/vfs/vfs_syscalls.c` carries an APSL 2.0 notice.

MacCompat uses the host working directory and maps the common flags
from the local draft. Unlike the draft's separate `lstat` check, a
read-only `O_SYMLINK` open never follows the final component in either
host call. No upstream files, Darling per-thread directory state, or
Darwin kernel wrappers were imported.

### Mach absolute time and timebase

At the [`darling-xnu` pin](https://github.com/darlinghq/darling-xnu/tree/49d79c28140d7621df1ee3926d58a8ea78372c26),
`darling/src/libsystem_kernel/emulation/src/other/mach/lkm.c` reads
`CLOCK_MONOTONIC`, and `emulation/src/xnu_syscall/mach/impl/mach_time.c`
provides a 1:1 tick-to-nanosecond trap. These files have no file-local
notices. Apple's Intel `rtclock.c` and `libsyscall/wrappers/mach_timebase_info.c`
carry APSL 2.0 notices. MacCompat uses the same host-clock approach as
Darling and the local draft. It returns `KERN_INVALID_ARGUMENT` for
null timebase storage as a compatibility-layer extension; the inspected
Apple wrapper does not check null. No upstream source was copied.

### CoreData binding descriptors

At Darling's [parent pin](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/dev-stubs/CoreData/src/classes.m),
the GPL-3.0-or-later dev stub forwards descriptor methods without
implementing state. The GUI build uses Cocotron's MIT-licensed
[`NSAttributeDescription`](https://github.com/darlinghq/darling-cocotron/blob/fea5f3222081461c7af4520ec1304a4f7a5ccf88/CoreData/NSAttributeDescription.m)
and [`NSPropertyDescription`](https://github.com/darlinghq/darling-cocotron/blob/fea5f3222081461c7af4520ec1304a4f7a5ccf88/CoreData/NSPropertyDescription.m).
Both sources carry Dan Knapp's notice and depend on entity, model and
coding internals; Cocotron's attribute enum is also a different
ABI type.

MacCompat uses GNUstep Foundation for a standalone pair of descriptor
classes. It implements the properties used by ShortcutRecorder and
binds their explicit CoreData class and metaclass imports. No Darling,
Cocotron or ShortcutRecorder source was copied.

### libSystem temporary paths

[`darling-Libc@c0cd6950`](https://github.com/darlinghq/darling-Libc/blob/c0cd6950468ffbc0b29ef37322badee49da61054/stdio/FreeBSD/mktemp.c)
implements `mkdtemp` through `mkdirat(..., 0700)` and `mkstemps`
through exclusive open at mode `0600`, reusing `find_temp_path`.
The source has a three-clause Berkeley notice. The Darwin test
`tests/mktemp.c` exercises path mutation, pointer identity, mode
and file type. MacCompat follows the local draft and uses the
host functions for the six-`X` templates Sparkle uses. Darling
handles other lengths of `X` runs; those are outside this bridge.
No source was copied and the upstream `darwintest` suite was not run.

### libSystem extended attributes

At the [`darling-xnu` pin](https://github.com/darlinghq/darling-xnu/tree/49d79c28140d7621df1ee3926d58a8ea78372c26),
the emulation implementations `getxattr.c`, `removexattr.c` and
`xattr_utils.h` map Darwin path attributes to Linux calls. These files
have no file-local notices; the parent project carries GPLv3, while
Apple's `bsd/sys/xattr.h` carries APSL 2.0. The adapter follows the
host-syscall strategy using the existing MacCompat errno path and
the Linux `user.` namespace. It rejects offset I/O and unsupported
options; deliberate exclusions include AppleDouble and system
attributes. No upstream code or headers were imported.

### libSystem effective user ID

At the [`darling-xnu` pin](https://github.com/darlinghq/darling-xnu/tree/49d79c28140d7621df1ee3926d58a8ea78372c26),
the generated Intel stub `gen/bsdsyscalls/___geteuid.S` aliases
`_geteuid` to syscall 25. Its `sys_geteuid` implementation under
`darling/src/libsystem_kernel/emulation/src/xnu_syscall/bsd/impl/unistd/`
reads a server-backed credential cached by `getuid.c`, and explicitly
zero-extends the UID. The generated and emulation files have no local
notices; `libsyscall/custom/__geteuid.S` has a Darling GPL-3.0-or-later
notice. Apple's `bsd/kern/kern_prot.c` carries APSL 2.0 and additional
NeXT and Berkeley notices. Its `geteuid` reads the effective credential.

MacCompat uses the host credential directly because the guest runs
inside the launcher process. No source or server dependencies were
copied. The guest fixture compares the unsigned result to the effective
UID reported by the host and verifies that guest errno is unchanged.

### libSystem stream reads and positioning

The same [`darling-Libc` pin](https://github.com/darlinghq/darling-Libc/tree/c0cd6950468ffbc0b29ef37322badee49da61054)
contains `stdio/FreeBSD/{fread,fseek,ftell,rewind}.c`. They carry
Berkeley notices and Chris Torek attribution. `fread` returns whole
items, `fseek` clears EOF on success, `ftell` accounts for unread
buffered input, and `rewind` clears stream indicators even when
seeking fails. These sources depend on Darwin's `FILE` fields,
callbacks, and locks. The local draft delegates to host stdio.
MacCompat follows that approach through the opaque stream bridge,
keeping host and Darwin errno separate and inspecting read errors
under the stream lock. No upstream code or headers were imported,
and no native macOS comparison was run.

### libSystem descriptor ownership

At the [`darling-xnu` pin](https://github.com/darlinghq/darling-xnu/tree/49d79c28140d7621df1ee3926d58a8ea78372c26),
`gen/bsdsyscalls/_fchown.S` emits the Intel stub for syscall 123
with `cerror_nocancel`. Darling's `impl/unistd/fchown.c` beneath
`darling/src/libsystem_kernel/emulation/src/xnu_syscall/bsd/` returns
success with the Linux syscall disabled; its `fchownat.c` is also a
success stub. These files and the generated stub have no local notices.
XNU's `bsd/vfs/vfs_syscalls.c` and `bsd/sys/_types.h` carry Apple APSL
2.0 notices. The former updates the referenced vnode and skips each
ID whose value is all ones; the latter declares both IDs as unsigned
32-bit values. `bsd/man/man2/chown.2` carries a Berkeley notice.

MacCompat takes the local draft's Linux `fchownat` / `AT_EMPTY_PATH`
approach for ordinary files and symlinks, through the existing
descriptor syscall and errno path. It rejects negative descriptors
before the host call, including Linux's special current-directory
value. No Darling code was imported. The SDK-free launch fixture
checks actual host metadata; no native macOS comparison was run.

### Guest `dlsym(RTLD_DEFAULT)`

At the [`darling-dyld` pin](https://github.com/darlinghq/darling-dyld/tree/d3b7b84eeaa87c5ff666e454996ab7601a369649),
`include/dlfcn.h` defines `RTLD_DEFAULT` as `(void*)-2`.
`src/dyldAPIsInLibSystem.cpp` forwards `dlsym` to the active dyld
implementation. The lookup in `dyld3/APIs.cpp` and the older path in
`src/dyldAPIs.cpp` both add the Mach-O underscore and search exports in
the loaded image namespace. They return a code or data address on a hit
and null on a miss. The dyld3 path skips images hidden from flat
lookup and applies interposition. The sources and header carry Apple
APSL 2.0 notices. The Apple APSL 2.0 test under
`unit-tests/test-cases/dlsym-RTLD_DEFAULT` checks executable precedence
over a loaded bundle and dylib; it requires Darwin's build tools and
`dlopen`.

MacCompat uses the existing loader's export-trie parser and bound
image graph, and copies declared host export names at bind time.
The project fixture tests executable precedence, mapped code and data,
host data-slot identity and misses in both fixup formats. No dyld source
or headers were imported, and the upstream `dlopen` test and native macOS
comparison were not run.

### libSystem stack protection

The pinned [`darling-Libsystem@13498fbf`](https://github.com/darlinghq/darling-Libsystem/tree/13498fbff4362323471103ecf16ec1a9ef7d99a9)
re-exports `libsystem_c` and invokes `_libc_initializer` from `init.c`.
In [`darling-Libc@c0cd6950`](https://github.com/darlinghq/darling-Libc/tree/c0cd6950468ffbc0b29ef37322badee49da61054),
`sys/_libc_init.c` calls `__guard_setup`. Both initializer sources carry
Apple license notices. `sys/OpenBSD/stack_protector.c` carries a
two-clause BSD notice (Hiroaki Etoh, Federico G. Schwindt, and Miodrag
Vallat, 2002). It initializes eight `long` words from the Apple vector
or OS entropy and routes failure diagnostics through ASL and CrashReporter
before aborting.

MacCompat uses the same LP64 object extent and terminating behavior.
It obtains entropy directly from Linux, with no fixed fallback, and
keeps the failure diagnostic independent of Darwin crash logging.
The Intel disassembly and SDK-free guest confirm the relevant binding
behavior. No Darling source or headers were imported.

### libSystem dispatch

Darling pins [`darling-libdispatch@820e37e0`](https://github.com/darlinghq/darling-libdispatch/tree/820e37e0e7937d8649e384bf5804f34365ae3646).
Its `src/queue.c` exports the main queue object and run-loop drain and
handle hooks. `src/source.c` implements timer sources and cancellation,
`src/once.c` implements once-only initialization, `src/time.c` computes
deadlines, and `src/event/event_epoll.c` provides the Linux event backend.
Those Apple-origin files carry Apache-2.0 notices. Darling builds its
guest dispatch as a Mach-O dylib with Mach-generated interfaces;
the build links Darwin libc, kernel, pthread, Blocks, dyld and libobjc
providers.

MacCompat reuses the corresponding queue, event, once and time
implementations from the standalone [Swift corelibs Linux release](../../third_party/README.md).
It preserves the Apple Apache-2.0 and Swift Apache-2.0-with-exception
notices, including those on the Blocks headers. The vendored Swift
Blocks implementation is not linked; libobjc2 provides its symbols.
No Darling build files, Darling-specific patches, Mach shims or SDK
headers were imported.

Darling's `os/object.h` makes dispatch objects Objective-C-capable for
the guest. The Linux port builds opaque C objects. Sparkle's Intel
call sites ARC-retain and release the returned source, so MacCompat
represents timer sources as GNUstep objects owning the native source.
The main queue import resolves to an immortal Objective-C class
token. Both wrappers translate arguments at the export boundary.
GNUstep's native dispatch integration and the bridge use the same
`_dispatch_get_main_queue_handle_4CF` and
`_dispatch_main_queue_callback_4CF` hooks.

### CoreFoundation class and data exports

At the same [`darling-corefoundation` pin](https://github.com/darlinghq/darling-corefoundation/tree/5e72ecad5758ed2cd78338312e0e88760fb31e27),
`CMakeLists.txt` builds `NSArray.m`, `NSDictionary.m`, `NSURL.m`, and
other Foundation classes into the CoreFoundation image. The Apple-origin
APSL 2.0 `CFRuntime.c` initializes `__NSArray0__` and `__NSDictionary0__`
as pointers to allocated empty collections. The bundled Intel Sparkle
dereferences those slots before passing the resulting objects to ARC
and Objective-C methods. `CFBundle.c` defines the three bundle key
strings, and `CFNumber.c` implements the Objective-C boolean path by
calling `-[NSNumber boolValue]`; both carry Apple APSL 2.0 notices.

MacCompat exports the thirteen observed classes through CoreFoundation
using the same GNUstep class identities as Foundation. The data slots
hold live GNUstep objects for the life of the process; the boolean
adapter uses GNUstep `NSNumber`. No Darling source, headers, or
dependencies were copied for these exports.

### CoreFoundation named-domain preferences

At the same `darling-corefoundation` pin, `CFApplicationPreferences.c`
resolves `CFPreferencesCopyAppValue` through the application's domain
search list. `CFPreferences.c` defines the two string sentinels and
routes set and synchronize to an application/user/host domain.
`CFXMLPreferencesDomain.c` snapshots changed values and merges dirty
keys with the latest on-disk dictionary; a failed write leaves keys
pending. These three files carry Apple APSL 2.0 notices. The backend
depends on Darling's CF runtime, path and file utilities, domain search,
and locks. Its path policy can address other users and host-wide
defaults, neither of which the Sparkle call sites need.

MacCompat uses GNUstep's existing property-list codec for the same
named-domain data types. It does not use GNUstep `NSUserDefaults` as
the CFPreferences store: at the pinned Base version its file-backed
`synchronize` can lose the error from an individual domain write.
The project-owned storage confines paths to the guest home and
persists only the current-user/any-host domain. No Darling or Apple
source, SDK headers, or new dependency were imported.

### CoreFoundation bundle info dictionaries

At the same `darling-corefoundation` pin, `CFBundle_InfoPlist.c`
implements `CFBundleCopyInfoDictionaryInDirectory` through
`_CFBundleCopyInfoDictionaryInDirectoryWithVersion`, and
`CFBundle_Resources.c` (`_CFBundleGetBundleVersionForURL`) chooses the
layout. Both carry Apple APSL 2.0 notices. Facts taken from the source:

* The layout is `Contents` for ordinary bundles and `Resources` for a
  path ending in `.framework`, each falling back to the other and then
  to the bundle directory itself. An obsolete `Support Files` layout
  also exists.
* `Info-macos.plist` takes precedence over `Info.plist`; names are
  matched case-insensitively.
* Every call reads the file again. The result is a new mutable
  dictionary owned by the caller, with a private key holding the plist
  URL, after processing of platform-qualified keys.
* Only a URL with no file-system representation yields null. A missing
  file, unreadable data or a non-dictionary root yields a dictionary
  without the plist's keys.

The implementation depends on the CF runtime, CFURL resource loading,
directory iteration with blocks and the CF property-list parser, so it
was not ported. MacCompat implements the same lookup order over
directory descriptors and decodes with the vendored GNUstep
`NSPropertyListSerialization`. No Darling or Apple source or headers
were imported. Darling has no focused test for this function; the
guest fixture covers the contract. Differences from the reference are
listed with the [host image](host-frameworks.md#corefoundation-bundle-info-dictionaries).

### CoreFoundation string-encoding conversion

At the same `darling-corefoundation` pin, `CFStringUtilities.c` holds
`CFStringConvertIANACharSetNameToEncoding` and
`CFStringConvertEncodingToNSStringEncoding`, and
`CFStringEncodingDatabase.c` holds the name and code-page tables. Both
carry Apple APSL 2.0 notices. The constants are declared in
`CFString.h` and `CFStringEncodingExt.h` of the pinned
`darling-swift-corelibs-foundation@bec43f65` (Apache 2.0 with Runtime
Library Exception). Facts taken from the sources:

* A name is matched without regard to case: `iso-8859-N` for parts 1 to
  16, `cp` or `windows-` followed by a code page, the eight UTF names,
  a table of canonical names, then ICU's alias table.
* Sixteen encodings convert to the small `NSStringEncoding` values,
  selected on the low twelve bits; of the Unicode forms only UTF-16 and
  UTF-8 do. Every other value is returned with bit 31 set.

The sources depend on CF dictionaries, locks and ICU, and APSL code is
not copied into this GPL project. MacCompat implements the conversion
rule and an independently chosen list of names in
`compat/corefoundation/cf_string_encoding.cpp`, with numeric values checked
against the Apache-licensed headers. No source or header was imported.
The vendored GNUstep Base uses the same bit-31 numbering for its
extended `NSStringEncoding` values, so converted results pass straight
to `NSString`.

### CoreGraphics input idle time

At the [`darling-cocotron` pin](https://github.com/darlinghq/darling-cocotron/blob/fea5f3222081461c7af4520ec1304a4f7a5ccf88/CoreGraphics/CGEventSource.m),
`CGEventSource.m` (Lubos Dolezel, 2020, GPL-3.0-or-later) obtains
the last-event timestamp from `_CGEventStateLastEventTime` and converts
it to seconds. Its private source state can distinguish event types.
The HID and combined-session paths return zero if no event is tracked;
the implementation notes that window-system input is not fed into
the tables. `CGEventTypes.h` declares an `int32_t` source state, a
`uint32_t` event type, and the all-input sentinel `0xFFFFFFFF`.

Sparkle passes only HID system state (`1`) and the all-input sentinel.
MacCompat uses X11's own session idle counter through libXss for that
pair and returns zero where the counter is unavailable. The Darwin
event tables, Cocotron code, and headers were not imported.

## Initializer discovery

The pinned Apple APSL 2.0 `dyld3/MachOAnalyzer.cpp` implementation
(`forEachInitializer`, `forEachInitializerPointerSection`) checks section
extents, alignment and executable targets. It visits `LC_ROUTINES` first,
then pointer tables, then offset tables. The pinned `ClosureBuilder.cpp`
records initializer offsets for later use. MacCompat uses its already-bound
image graph, validates the two modern section formats with byte reads, and
preserves dependency-first order. `LC_ROUTINES` is reported as unsupported.
No startup code or upstream source was imported.

## Intel fixture initializer invocation

Darling's pin uses the five-argument initializer signature in
[`src/ImageLoader.h`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/src/ImageLoader.h)
and calls it from
[`dyld3/AllImages.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/AllImages.cpp)
(`runAllInitializersInImage`). Both are Apple-origin APSL 2.0. The
Intel C ABI passes these integer and pointer arguments like the Linux
x86-64 C ABI. The fixture test uses synthetic argument vectors and an
opaque, null `ProgramVars` pointer; it neither copies Darling code nor
implements Darwin process variables, libSystem, or notification hooks.

The standalone launcher uses the same five-argument Intel call shape with
the guest argument vector after registering Objective-C and installing the
providers. It consumes the complete plan or rejects the graph before calling
any target. No dyld callbacks, upstream initialization code or licensing
dependencies were introduced.

## Intel `LC_MAIN` startup

At the same dyld pin, `dyld3/MachOAnalyzer.cpp` (`getEntry`) treats
`LC_MAIN.entryoff` as an offset from the preferred image base and
distinguishes it from `LC_UNIXTHREAD`. [`src/dyld2.cpp`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/src/dyld2.cpp)
resolves `main` and selects libdyld's start glue.
[`src/dyldStartup.S`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/src/dyldStartup.S)
passes `argc`, `argv`, `envp` and the Apple vector in Intel integer argument
registers, and [`src/start_glue.S`](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/src/start_glue.S)
passes the returned integer to `exit`. These are Apple-origin APSL 2.0
files. The parent `mldr/loader.c` forwards startup to the Mach-O dynamic
linker and uses the stack-size field; it does not directly invoke `LC_MAIN`.
MacCompat reuses neither bootstrap nor exit glue. The fixture child makes
the matching x86-64 C call on its host stack and observes the return value.

## Intel Darwin `getpid`

Darling's XNU pin is `49d79c28140d7621df1ee3926d58a8ea78372c26`.
[`libsyscall/custom/__getpid.S`](https://github.com/darlinghq/darling-xnu/blob/49d79c28140d7621df1ee3926d58a8ea78372c26/libsyscall/custom/__getpid.S)
is Apple APSL 2.0. Its Intel implementation returns the PID in `%eax`,
caches the value and invokes the Darwin syscall when the cache is empty.
[`getpid.c` in Darling's kernel emulation](https://github.com/darlinghq/darling-xnu/blob/49d79c28140d7621df1ee3926d58a8ea78372c26/darling/src/libsystem_kernel/emulation/src/xnu_syscall/bsd/impl/unistd/getpid.c)
dispatches Linux `getpid` through Darling's syscall layer; the file has no
local license notice. XNU's `bsd/sys/_types.h` defines a signed 32-bit
Darwin `pid_t`. MacCompat uses that return type and the host libc's
`getpid()` each call. It imports neither the Apple cache/assembly nor the
Darling syscall and errno-conversion machinery.

For the GUI libSystem variant, `macho-run` installs this same adapter into
the `_getpid` shim linked with `/usr/lib/libSystem.B.dylib` as its install
name. No additional upstream code, PID cache or libSystem re-exports
were introduced.

## Darwin `write` and errno

At the same XNU pin,
[`write.c`](https://github.com/darlinghq/darling-xnu/blob/49d79c28140d7621df1ee3926d58a8ea78372c26/darling/src/libsystem_kernel/emulation/src/xnu_syscall/bsd/impl/unistd/write.c)
dispatches Linux writes and translates negative errors using
[`conversion/errno.c`](https://github.com/darlinghq/darling-xnu/blob/49d79c28140d7621df1ee3926d58a8ea78372c26/darling/src/libsystem_kernel/emulation/src/conversion/errno.c).
These emulation files have no file-local license notices.
[`libsyscall/custom/errno.c`](https://github.com/darlinghq/darling-xnu/blob/49d79c28140d7621df1ee3926d58a8ea78372c26/libsyscall/custom/errno.c)
is Apple APSL 2.0; its `cerror_nocancel` writes Darwin errno and returns `-1`,
and `__error` exposes the calling thread's slot. Darwin error numbers were
checked against the same pin's `bsd/sys/errno.h`.

MacCompat implements the limited write behavior with the host Linux syscall,
an independent thread-local slot, and explicit error mapping. No source
was imported. The adapter does not implement Darling's cancellation, BPF,
or socket `SO_NOSIGPIPE` handling.

## Objective-C registration and dispatch

### Autorelease pool boundaries

At the objc4 pin `e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e`, Apple-origin
[`runtime/NSObject.mm`](https://github.com/darlinghq/darling-objc4/blob/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e/runtime/NSObject.mm)
carries an APSL 2.0 notice. `AutoreleasePoolPage::push` inserts a boundary;
`releaseUntil` removes entries from the end and revisits the current page
after each `objc_release`, since a release method can enqueue another object.
MacCompat uses this order with its own bounded storage and typed `release`
lookup. It does not import objc4's page allocator, object representation,
retain-count machinery or source code.

### Default retain and final release

In the same APSL 2.0 `runtime/NSObject.mm`, the `objc_retain` and `objc_release`
entry points handle nil and direct other receivers to the object operations.
[`runtime/objc-object.h`](https://github.com/darlinghq/darling-objc4/blob/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e/runtime/objc-object.h)
(Apple APSL 2.0) distinguishes custom retain/release dispatch from the root
count and marks the object deallocating before the last-release callback.
MacCompat implements the default count in the existing serial object registry.
It does not import objc4's ISA bits, side tables, atomics, Swift dispatch,
tagged-pointer scheme, or weak-reference machinery.

For `objc_storeStrong`, the same `runtime/NSObject.mm` compares the old
and new identity, retains the replacement, publishes it, then releases the
displaced object. MacCompat implements that sequence using the existing
ownership exports in the Mach-O libobjc provider. No extra host entry,
runtime layout, or upstream source was imported.

### Zeroing weak slots

At the same [objc4 pin](https://github.com/darlinghq/darling-objc4/tree/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e),
`runtime/NSObject.mm` implements `objc_storeWeak` by unregistering the old
referent, registering the new one and updating the location. `objc_initWeak`
does not read the old storage, `objc_destroyWeak` unregisters without a store,
and `objc_loadWeakRetained` cannot acquire a deallocating object.
[`runtime/objc-weak.mm`](https://github.com/darlinghq/darling-objc4/blob/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e/runtime/objc-weak.mm)
tracks referrer addresses and clears the slots still attached at deallocation.
Both files carry Apple APSL 2.0 notices. MacCompat uses the existing serial
registry and a bounded table of weak slots; no source, concurrent side-table
locking, or custom weak-reference hooks were imported.

At the same pin, `objc_copyWeak` takes a temporary retained weak load while
initializing the destination; `objc_moveWeak` transfers an existing referrer
and zeroes the source. MacCompat composes its existing ownership operations
for copy and changes the slot address in the existing registration for move.
A move therefore works at the table limit and need not retain or resurrect
a referent during `dealloc`. No upstream implementation was copied.

Darling pins [`darling-objc4`](https://github.com/darlinghq/darling-objc4/tree/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e)
at `e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e`. The inspected
`runtime/objc-runtime-new.mm`, `runtime/objc-sel.mm` and
`runtime/Messengers.subproj/objc-msg-x86_64.S` carry Apple APSL 2.0
notices. The class-pair code registers a constructed class with the
named-class table; `sel_registerName` interns name identity; the Intel
messenger reads the receiver's class, finds an implementation, and
preserves the original receiver and selector arguments. The header and
the Intel Clang target agree on signed-char `BOOL`.

Darling builds a Mach-O `libobjc` against Mach, Darwin libSystem
components, libdispatch and the C++ ABI libraries. Reusing that runtime
directly would require those dependencies and its image-notification
contracts. MacCompat implements a smaller serial root-class and word
dispatch subset for an SDK-free fixture. No upstream runtime code was
copied; this is not the object layout or full messenger of `objc4`.

### Darwin-layout runtime

The [Darwin-layout runtime](host-frameworks.md) installs compiled class
records as the class objects, which the fixture registry below never did.
It uses the layouts recorded in this section from the APSL 2.0 `objc4` pin
(`objc-runtime-new.h`: class, read-only class data, method, ivar, protocol
and category records; `Messengers.subproj/objc-msg-x86_64.S`: which
registers a messenger must preserve and the nil-receiver returns) and
checks them against clang 21's output in a compiled fixture. The lookup,
side-table ownership, pools and assembly are written independently; no
upstream code was copied. Reusing `objc4` itself remains possible only as a
separately loaded guest library on top of a much wider libSystem.

Licence policy changed on 2026-12-05: the owner permits any open-source
licence whose terms are followed. Candidates and their fit are listed in
[host-frameworks.md](host-frameworks.md#sources-and-licences).

## Objective-C image registration

At the same APSL 2.0 `objc4` pin, `runtime/objc-runtime-new.mm`
(`map_images`, `_read_images`, `readClass`) interns and rewrites
selector references, discovers class-list entries, and realizes classes
as needed. `runtime/objc-runtime-new.h` specifies the 64-bit class,
read-only class data and traditional three-pointer method record.
MacCompat reads those bounded layouts after chained binding, then
registers an opaque project-owned class and rewrites selector references
for the existing word messenger. It does not install Darwin class objects
or run `objc4`'s realization, cache, or dyld notification machinery.
No upstream code was copied.

### Relative Objective-C method records

At the same `objc4` pin, the Apple APSL 2.0 `runtime/objc-runtime-new.h`
defines `method_t::small` as three field-relative, signed 32-bit
displacements. In ordinary images the selector displacement locates a
selector-reference slot; the type and implementation fields point directly
at their targets. Shared-cache direct selectors use a different convention.
MacCompat decodes the ordinary-image format with checked integer arithmetic
and mapped-section bounds before dereferencing any target. No upstream code
was copied.

### Class-message lookup

At the same APSL 2.0 `objc4` pin, `objc_initializeClassPair_internal`
links the class's `isa` to its metaclass, the root metaclass's `isa` to
itself, and its superclass to the root class. The Intel `_objc_msgSend`
starts lookup with the receiver's `isa`; for a class receiver that means
the metaclass's methods. MacCompat validates those root links and loads
the two lists into separate dispatch tables on its opaque class handle.
It also patches the local class-reference slot used by a named class send.
It does not expose the Darwin metaclass object or import upstream code.

### Superclass realization and lookup

At the same Apple APSL 2.0 pin, `runtime/objc-runtime-new.mm`'s
`realizeClassWithoutSwift` realizes the superclass and metaclass before
connecting the class. `lookUpImpOrForward` searches the current method list
before advancing to the superclass, retaining the original receiver for the
call. MacCompat validates the two local class pairs before publishing either,
then walks its own instance or class method tables up the superclass chain.
It does not import upstream code or implement method caches, initialization
hooks, or forwarding.

## CoreFoundation string creation and lifetime

Darling pins [`darling-corefoundation`](https://github.com/darlinghq/darling-corefoundation/tree/5e72ecad5758ed2cd78338312e0e88760fb31e27)
at `5e72ecad5758ed2cd78338312e0e88760fb31e27`. Its `CFString.c` routes
`CFStringCreateWithCString` through the immutable creation funnel, and
`CFStringGetLength` supports both native strings and Objective-C dispatch.
`CFRuntime.c` implements `CFRelease`, including reference-count handling
and object finalization. Both implementation files carry Apple APSL 2.0
notices; the repository's fallback license for files without their own
terms is MPL 2.0.

The exposed headers point into Darling's
[`swift-corelibs-foundation` pin](https://github.com/darlinghq/darling-swift-corelibs-foundation/tree/bec43f6507ca3f8373b51e97b1cfb80b58ce8845),
`bec43f6507ca3f8373b51e97b1cfb80b58ce8845`. The resolved `CFBase.h` and
`CFString.h` have Apache 2.0 with Runtime Library Exception notices. They
provide the Intel LP64 type declarations, UTF-8 encoding value, and length
contract used for this fixture.

The full Darling framework links against Darwin `objc`, `system`, and
`icucore`, with CoreFoundation runtime initialization and Unicode resources.
MacCompat implements an independent UTF-8/default-allocator string subset
using owned UTF-16 storage. No upstream source, headers, or Unicode resources
were imported.

## CoreFoundation run-loop sources

At the same CoreFoundation pin, Apple-origin APSL 2.0
[`CFRunLoop.c`](https://github.com/darlinghq/darling-corefoundation/blob/5e72ecad5758ed2cd78338312e0e88760fb31e27/CFRunLoop.c)
retains scheduled sources, marks a version-0 source signaled, clears the
signal before calling `perform(info)`, and sets the active loop's stop flag
in `CFRunLoopStop`. The resolved
[`CFRunLoop.h`](https://github.com/darlinghq/darling-swift-corelibs-foundation/blob/bec43f6507ca3f8373b51e97b1cfb80b58ce8845/CoreFoundation/RunLoop.subproj/CFRunLoop.h)
has Apache 2.0 with Runtime Library Exception notices; it documents the
source context layout and run result codes.

Darling's implementation depends on Mach ports, CF runtime collections,
timers and runtime thread integration. MacCompat uses an independent,
same-thread implementation for one default-mode source. No Darling
or Apple code was imported.

## AppKit window close path

Darling pins [`darling-cocotron`](https://github.com/darlinghq/darling-cocotron/tree/fea5f3222081461c7af4520ec1304a4f7a5ccf88)
at `fea5f3222081461c7af4520ec1304a4f7a5ccf88`. `AppKit/X11.backend/X11Window.m`
receives `kCGSToplevelEventCloseRequested` from the CoreGraphics window
boundary and schedules `platformWindowWillClose:` on its run loop.
`AppKit/NSWindow.m` forwards that request to `performClose:`, which checks
delegate and document policy before closing. `AppKit/NSApplication.m`
contains the dispatch loop. The inspected files carry MIT license notices.

These paths require the Cocotron Objective-C runtime, AppKit and CoreGraphics
window server interfaces. The first MacCompat fixture reuses the boundary
between a close request and the decision to destroy the window, with the
existing vendored SDL 3.4.22 Linux backend. No Cocotron source was imported;
this interface does not implement `NSWindow` or `NSApplication`.

At the same pin, `CoreGraphics/X11.backend/CGSConnectionX11.m` handles
the X11 `WM_DELETE_WINDOW` client message and calls
`windowSystemDidRequestClose` in `CGSWindowX11.m`. Both CoreGraphics files
carry GPL-3.0-or-later notices. This identifies the native event that reaches
the MIT-licensed AppKit path above. The fixture sends the same X11 protocol
message through a separate connection. SDL's existing X11 backend translates
it to a window close request; there is no imported Darling code or replacement
CoreGraphics window server.

### Software window backing and presentation

At the same Cocotron pin, `CoreGraphics/CGBitmapContext.m` delegates
bitmap contexts to Onyx2D, and `AppKit/NSWindow.m` forwards `flushWindow`
to the platform window. `AppKit/X11.backend/X11Window.m` flushes the
Onyx2D context and passes the backing bytes and row stride to
`CoreGraphics/X11.backend/CGSWindowX11.m`, which clips the damage and
presents with `XPutImage`. The inspected AppKit and bitmap context files
carry MIT notices; `CGSWindowX11.m` is GPL-3.0-or-later.

MacCompat reuses the separation between pixel generation and presentation,
using a fixture-owned pixel buffer and SDL's existing software window
surface. Importing the Darling implementation would require Onyx2D,
CoreGraphics and the Cocotron window server. No upstream code was copied.

### X11 keyboard events

At the same Cocotron pin, `CoreGraphics/X11.backend/CGSConnectionX11.m`
(GPL-3.0-or-later) hands window `KeyPress` and `KeyRelease` events to
`CGSX11Keyboard.m` (MIT notice). The keyboard code builds CGEvents with
key codes, modifiers, repeat state, text and the native window ID.
`AppKit/X11.backend/X11Display.m` uses that CoreGraphics stream rather than
decoding keys again, and `AppKit/NSWindow.m` sends `NSKeyDown` to the
first responder. MacCompat keeps native decoding behind SDL and exposes
only a project-owned Space-down event for the fixture. It imports none
of the Darling keyboard, responder or text-input implementation.

### `NSWindow` visibility and close

At the same MIT-licensed Cocotron `AppKit/NSWindow.m` pin, `orderFront:`
orders the window above other windows, and `isVisible` reports the visible
state. `close` checks `_isClosed`, orders the window out, posts
`NSWindowWillCloseNotification`, and optionally autoreleases the object.
`performClose:` adds delegate and document checks before closing.

MacCompat's host-owned `NSWindow` subset preserves the distinction between
visibility, a native close request, an explicit `close` message, and object
lifetime. It has no window ordering among multiple windows, notifications,
delegate checks, or close-time autorelease. It reuses the existing project
window backend and imports no Cocotron code.

### `NSWindow` content-rect initializer

At the same Cocotron pin, the MIT-licensed `AppKit/include/AppKit/NSWindow.h`
declares `initWithContentRect:styleMask:backing:defer:` with `NSRect`,
`NSWindowStyleMask`, `NSBackingStoreType`, and `BOOL`.
`AppKit/NSWindow.m` initializes `NSApplication`, records the style, backing
and defer arguments, computes and constrains the frame, and creates the
default view hierarchy. MacCompat uses the declaration and initializer
sequence as references. Porting the body would require application, screen,
responder, menu and view implementations. The subset passes the supported
content dimensions to the existing window backend when shown. Neither
Cocotron nor `objc4` code was imported.

### `NSApplication` close dispatch

At the same Cocotron pin, the MIT-licensed `AppKit/NSApplication.m`
creates the singleton in `sharedApplication`, calls `finishLaunching` in
`run`, and fetches and dispatches events until `stop:` clears `_running`.
`AppKit/X11.backend/X11Window.m` schedules close handling on the run loop;
`AppKit/NSWindow.m` then calls `performClose:`, which consults
`windowShouldClose:` before applying document and modal policy.

MacCompat reuses its project-owned window wait and implements the singleton,
dispatch and delegate veto independently. Directly porting the loop would
require Cocotron's Foundation run loop, date and autorelease types, event
queue, launch and termination handling, and window update machinery.
No upstream code was imported.

### AppKit first-responder keyboard dispatch

At the Cocotron pin above, MIT-licensed `AppKit/NSApplication.m` forwards
ordinary key events to the event's window via `sendEvent:`.
`AppKit/NSWindow.m` dispatches `NSKeyDown` to its first responder's
`keyDown:`. Its `makeFirstResponder:` also negotiates focus changes and
updates text input. The MIT-licensed `AppKit/include/AppKit/NSEvent.h`
declares key-down type 10 and an unsigned-short `keyCode`. Space's virtual
key code 49 was cross-checked against `third_party/SDL/src/events/scancodes_darwin.h`.

MacCompat reuses its existing backend key translation and implements only
Space dispatch to a borrowed first responder and two event accessors.
Direct reuse would require Cocotron's event objects, view hierarchy, focus
and text-input machinery. No upstream implementation was imported.

### Content-view invalidation and drawing

At the same Cocotron pin, MIT-licensed `AppKit/NSView.m` implements
`setNeedsDisplay:` as whole-view invalidation or cancellation. Its display
pass uses the invalid region and calls `drawRect:` with a graphics context.
`AppKit/NSWindow.m` retains its content view, displays visible dirty windows
and flushes the result; `AppKit/NSApplication.m` updates windows from `run`.

MacCompat uses that ordering with one guest-owned content view and a full
client rect. The Cocotron draw path depends on the view hierarchy,
coordinate conversion, layer and graphics-context machinery. The subset
uses the existing project window presenter for fixture pixels. No upstream
implementation was imported.

### Scoped graphics context and rectangle fills

At the same Cocotron pin, MIT-licensed `AppKit/NSGraphicsContext.m` keeps
the current context in a thread dictionary and exposes its drawing port
through `CGContext`. `AppKit/NSView.m` installs the context when locking
focus and restores it when unlocking. The MIT-licensed
`CoreGraphics/CGContext.m` forwards RGB state and rectangle fills to
`Onyx2D/O2Context.m` (MIT), which constructs a color in device RGB and
builds and fills a path through the Onyx2D graphics state.

MacCompat uses the same scope and call boundary with an existing window
surface and a narrow opaque-rectangle implementation. Reusing the fill
implementation directly would require Onyx2D's color, path, graphics
state, rasterizer and Objective-C dependencies. No upstream code was copied.

For graphics state, `CoreGraphics/CGContext.m` delegates `CGContextSaveGState`
and `CGContextRestoreGState` to Onyx2D. Both this file and `Onyx2D/O2Context.m`
at the same Cocotron pin have MIT notices. `O2ContextSaveGState` copies the
current state onto a stack; restore selects the previous state, marks cached
color/font state dirty, and reapplies clipping. MacCompat saves and restores
the state its renderer supports (fill RGBA, device-space clip and translation) within the active draw.
It does not import Onyx2D's state objects or implement their other fields.

For `CGContextClipToRect`, the same `CGContext.m` forwards the context and
by-value rectangle. `O2Context.m` adds a rectangle to a path and applies
the clip to the current state. `Onyx2D/O2ClipState.m` intersects a previous
rectangular clip with the new one (`O2RectIntersection`); it has no file-local
license notice (repository MIT license). MacCompat intersects half-open
integer bounds directly in the renderer's current coordinate system, without
importing the path, transform, or mask machinery.

For `CGContextTranslateCTM`, the same MIT-licensed `CGContext.m` forwards
two `CGFloat` offsets to `O2ContextTranslateCTM`. `O2Context.m` concatenates
a translation matrix into the graphics state; `O2ContextClip` applies the
device-space transform when installing the clip. MacCompat needs only the
two accumulated offsets for this subset. Subsequent operations transform
their own geometry without moving the installed clip. No Onyx2D matrix
or path implementation was imported.

For `CGContextScaleCTM`, `CGContext.m` forwards to `O2ContextScaleCTM`, which
passes `O2AffineTransformMakeScale` to `O2ContextConcatCTM`. In
`Onyx2D/O2GraphicsState.m`, `O2GStateConcatCTM` computes
`O2AffineTransformConcat(transform, current)`, so the new transform applies
to user points before the existing one (`Onyx2D/O2AffineTransform.m`). All
three files carry MIT notices at the same pin. MacCompat keeps two scale
factors beside the two offsets, which gives the same result for integral
scale and translation: a scale leaves the offset alone and a later
translation is multiplied by the scale. The six-component matrix,
rotation and inversion were not imported.

For normal source-over, the same Onyx2D pin's `O2Paint_color.m` premultiplies
the source; `O2Context_builtin.m` selects the blend path. These files have
Khronos permissive notices. `O2argb8u.m` and `include/Onyx2D/O2argb8u.h`
have no file-local notice (repository MIT license). MacCompat's straight-RGB
source and opaque destination use a weighted byte sum with round-to-nearest
instead of importing Onyx2D's packed, premultiplied spans.

### Standalone GUI image and system install names

The parent pin's GPL `src/startup/mldr/loader.c` prefixes a configured
root when resolving `LC_LOAD_DYLINKER` and transfers control to dyld.
The pinned Apple-origin APSL 2.0 dyld start routines are described under
[Intel `LC_MAIN` startup](#intel-lc_main-startup). MacCompat uses its
existing graph binder and an explicit rooted dependency mode; it does
not port the loader or run dyld. Rooting dylib install names in MacCompat
is a bounded test policy, distinct from Darling's interpreter handling.

MIT-licensed `AppKit/NSApplication.m` at the Cocotron pin declares `NSApp`
and assigns it during singleton initialization. The test publishes the
host-managed singleton into an AppKit-named Mach-O provider before calling
the guest's `main`. The CoreGraphics and Objective-C providers forward the
existing subset. No Darling or Apple code was imported.

### Imported AppKit class references

For Intel super sends the pinned objc4 `runtime/Messengers.subproj/objc-msg-x86_64.S`
loads both words of `objc_super`, follows the lexical class's superclass
for lookup, and passes the original receiver to the chosen IMP.
`runtime/objc-runtime-new.mm` includes `__objc_superrefs` in its remapping
pass. Both carry Apple APSL 2.0 notices. The project uses its existing
bounded class tables and an independent Mach-O tail-call shim rather than
importing objc4's cache layout, miss path, or assembly.

In the same file, `_objc_msgSendSuper2_stret` extracts the lexical class and
real receiver from **the second argument**, leaving the caller's result
buffer as the first. MacCompat uses the same observable Intel convention
without importing the APSL implementation. Cocotron `AppKit/NSView.m`
(MIT) returns stored geometry from `bounds`; the supported single attached
view uses its existing zero-origin client bounds.

The same pinned APSL 2.0 messenger's `_objc_msgSend_stret` instead looks up
the receiver's class directly. Its `ZeroReturnSTRET` puts the result-buffer
address in `%rax` without clearing memory. MacCompat uses the existing host
lookup and the same independent argument-preservation path as its super sends;
no additional upstream implementation was copied.

At the pinned `darling-objc4` revision above, Apple-origin APSL 2.0
`runtime/objc-runtime-new.mm` enumerates class-reference slots during image
registration and uses `remapClassRef` to replace a remapped class with its
live identity. MacCompat uses its existing registration pass and a snapshot
from its own binder to identify authorized `NSApplication` and `NSWindow`
references. It does not import the upstream runtime's remapping table or
implement weak class imports, superclass remapping or class realization.

For the subsequent compiled subclass, pinned objc4's `objc-runtime-new.mm`
and `objc-runtime-new.h` (Apple APSL 2.0) distinguish the inherited superclass
from the metaclass root and superclass. MacCompat validates those roles with
its own strong, zero-addend bind records for `__objc_data`; it neither
dereferences provider markers as Darwin structures nor imports objc4's
realization, remapping table or messenger. Only the tested root-shaped
provider and two-method guest subclass are covered.

### Standalone launcher

The `mldr/loader.c` and dyld entry paths documented above were rechecked for
the CLI boundary. Darling resolves and starts the guest dynamic linker; its
Intel dyld start glue arranges the argument vectors and propagates `main`'s
return. `macho-run` reuses MacCompat's validated binding, Objective-C class
registration and direct entry call instead of importing a Darwin process
bootstrap. The standalone path introduces no upstream code or dependencies.

### Bundle principal class and `NSApplicationMain`

The pinned Cocotron `AppKit/include/AppKit/NSApplication.h` and
`AppKit/NSApplication.m` carry Christopher J. W. Lloyd's MIT notice. The
implementation obtains the main bundle's principal class, sends it
`sharedApplication`, optionally loads a storyboard or nib, then sends `run`
to `NSApp`. `run` sends `finishLaunching` before fetching events. Darling's
Foundation pin `fda45432816b6eb92c868c4ac64f169339a38490` implements
`-[NSBundle principalClass]` in `src/NSBundle.m` via `NSPrincipalClass`
and `NSClassFromString` (Apportable copyright; project LGPL 2.1).

The subset uses the existing class registry and a bounded XML metadata
reader; it does not copy Foundation or Cocotron code or load UI resources.
Cocotron returns zero after `run`; the configured Mach-O provider instead
terminates the launcher process, matching Apple's documented non-return
contract.

### NIBArchive decoding

At [Cocotron commit `5ef6d3ba`](https://github.com/darlinghq/darling-cocotron/tree/5ef6d3ba4e6b67933c315d70d0f7c2788ac8caa0),
`AppKit/nib.subproj/NSNib.m` carries Christopher J. W. Lloyd's MIT notice.
It reads `IB.objectdata` with the separate UIFoundation `UINibDecoder`
and passes the resulting graph to Cocotron's own `NSIBObjectData`. Its
versioned-directory selector uses the highest deployment target that
does not exceed the emulated macOS version. The accompanying fixture
README documents hand-written sources compiled with `ibtool`.

MacCompat already uses the GNUstep object model and has a tested archive
parser. It provides parsed records to a GNUstep `NSKeyedUnarchiver`
subclass and lets GNUstep's `NSIBObjectData` instantiate objects, wire
connections and show visible windows. No Darling source or fixture was
imported for this change. GNUstep's versions and local fixes are in
[the dependency record](../../third_party/README.md).
