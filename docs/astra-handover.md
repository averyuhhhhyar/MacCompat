# Astra engineering handover

This is a working handover, kept current while development continues. The
[defect ledger](../DEFECTS.md) is the authoritative list of limits.
`AGENTS.md` governs the project; `docs/handover.md` records the earlier
inspector and build-system history.
The [monorepo architecture](architecture.md) lists current paths,
module targets, and build boundaries.

## Intel application checkpoint · 2026-12-06

The integration worktree combines these three revisions on `26007ce`:

| Branch | Exact revision |
|---|---|
| `maccompat/loader-retention` | `587f55cc1861e6524a7ca9265d35b544daa0fb95` |
| `maccompat/appkit-icon` | `b6025f0bb4df9f2b429427e10895e4384b4637df` |
| `maccompat/swiftui-contract` | `1d29e0bc66e08ebe9ea6df01b1be7c87ea0d67f1` |

GCC 15.2 under Xvfb passed **44/44 CTests, no skips**, in Debug (47.87 s),
ASan+UBSan (67.06 s) and TSan (118.89 s). In every profile the 157,332,976-byte
compiled loader fixture returned 73 after its initializers; the two SwiftUI
register controls returned 0 and 22 in each fixup format. On the same Debug
launcher the unmodified KeepingYouAwake login helper reached `LC_MAIN`,
loaded `MainMenu.nib` and exited 0; KeyCastr stopped at Sparkle's CoreFoundation
`NSInputStream` bind (exit 1); Logic stopped at SwiftUI (exit 1). Neither
windowed app reached `LC_MAIN`.

When this matrix ran, reviews of all three input branches were **review
blocked**: the reviewer rejected its API key. The later exact-SHA review of
the retained integration commit `4ce3fdcb9a21ec1661768e1ec820477cba8c98a8`
returned findings on ICNS decoding and resource opening, loader metadata
accounting and the pinned-source probe. The matrix above predates their fixes.

The later checkpoint `ccee164b55c1d0140f473abe1f59cf6badec7717` passed
**45/45 CTests, no skips** in GCC Debug (45.91 s), ASan+UBSan (67.32 s)
and TSan (105.85 s). The compiled large graph still returned 73 and both
SwiftUI controls still passed in each profile. This includes the Hello App,
mixed ARC/MRC regression, `pow`, and the CoreFoundation and classification
changes for KeyCastr. It still uses the original loader and icon inputs
listed above; their follow-up reviews are a separate checkpoint.

The retained integration branch also applies the final reviewed loader
`a47779a43b5d95051bb6abb68794921eb0e374c7`, AppKit icon
`c3a3b3d9f5f04afd13d26b6386954acdabb880f4`, and SwiftUI probe
`75414f955cdcc4c1d9f0248d024118d986ecff58` revisions. Their source
changes were compared against the exact branch trees. Loader reads are
descriptor-anchored; tries can borrow a retained slice within the existing
budget. AppKit bounds PNG and legacy RGB representations under one budget
and keeps their scale. JPEG 2000 is unsupported in guest application icons.
The later icon follow-up `1751676db257f49ab57bc0bbc258279f5f7de245`
retains the registered bundle directory for metadata and icon reads.
It preserves relative links within the relevant directory and uses the
default icon for absolute resource links.

At `f6813cc7a58a988276d532dfc207ade6427a59e3`, the reviewed-input build
passed **45/45 CTests, no skips** in GCC Debug (46.54 s), ASan+UBSan
(69.08 s) and TSan (108.62 s). The focused live-budget and lease tests
ran in each build without skips. The large guest still returned 73;
the SwiftUI register controls returned 0 and 22 in both fixup formats.
Ten repeat TSan runs of `libsystem.dispatch` passed. A clean network-
isolated core build passed 12/12. The unmodified KeyCastr and Logic
attempts still stopped before `LC_MAIN`.

At `000b8cea10b216c802899c4c380e7a4c726715be`, with the final bundle
authority fix and explicit autorelease fixture, GCC Debug, ASan+UBSan
and TSan again passed **45/45** (46.80 s, 71.02 s and 109.21 s).
The large guest and both SwiftUI ABI controls passed in each profile.
An additional build guard requires ARC for the CoreFoundation metadata
reader, which returns an owned dictionary across its own autorelease pool.

The [Hello App example](../README.md#try-hello-app-on-your-desktop) reached
`LC_MAIN` with the original launcher, but GNUstep then displayed an exception
for the missing `-[NSApplication setActivationPolicy:]`. The Regular request
now accepts the ordinary windowed backend; other policies return `NO`.
The sample displayed a 300×150 window on XWayland. The automated test uses its
own Xvfb display: it clicks `NSButton`, opens and dismisses the alert twice,
then closes the last window. Both alert responses are 1000. The mixed
MRC/ARC fixture checks that discarding a borrowed return leaves its lifetime
intact. Another fixture keeps the alert's kind of text-storage network alive
while its owning view is destroyed and checks the layout manager's detach
notification. The backend has logged `RenderBadPicture` on alert dismissal
even where input, the modal response and exit succeeded.

The [GNUstep Calculator comparison](research/independent-gui-app.md#gnustep-calculator-reference)
rendered `5` after four independent clicks on the native Linux build and
the Intel Mach-O build. The latter needed libSystem `_pow`; decimal input
executed that export and rendered `5.5000000`. The Hello App and Calculator
are source-built guests. The KeepingYouAwake login helper is the unmodified
macOS release binary that ran to completion.

The [MASwiftUtilities audit](research/logic-swiftui-contract.md) maps all 88
strong SwiftUI imports to their ABI roles and records the Darling submodule
and OpenSwiftUI source pins. The private Intel caller at `0xd2e6` uses
`UnitPoint.center` as a two-register return. A standalone pinned-source ELF
probe returned `(0.5, 0.5)`. An Intel Swift guest now imports `SwiftUI`,
calls the registered getter, checks both coordinates and returns 73. A wrong
first or second coordinate returns 21 or 22 in both fixup encodings. A missing
`PreviewProvider` declaration and missing `Material.ultraThick` getter in
the staged source are concrete gaps even before integrating a Darwin Swift
runtime. Real Logic still stops in dependency discovery before any guest code.

## Where to resume

The immediate GUI target is the [unchanged SwiftUI HelloWorldApp](../tests/fixtures/hello-app/SwiftUI.md).
Use the already running Objective-C version as a behavioral comparison;
the acceptance run must execute the Swift app's `WindowGroup`, button action,
`@State` binding and alert dismissal. The [Swift string runtime probe](research/swift-core-libcxx.md)
isolates the Darwin loader and runtime prerequisites from those GUI behaviors.

`macho-run EXECUTABLE [ARG ...]` (`tools/macho-run/main.cpp`) is the one
launcher. It binds an Intel executable and the Mach-O libraries inside its
application against host-implemented system images, then runs it in the
launcher's own process on the Linux stack. Guest code is trusted.

```sh
cmake --preset asan -B build/asan-guest-fixture -DLOGIC_TEST_GUEST_INITIALIZERS=ON
cmake --build build/asan-guest-fixture
scratch=$(mktemp -d /tmp/mc.XXXXXX)
ASAN_OPTIONS=exitcode=86:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:exitcode=86 \
    env -u TEMP -u TMP TMPDIR="$scratch" LOGIC_TEST_LAYOUT_Y=y \
    xvfb-run -a -s '-screen 0 1024x768x24 -noreset' \
    ctest --test-dir build/asan-guest-fixture --output-on-failure
```

Without `xvfb-run` the AppKit tests connect to whatever `DISPLAY` names.
Without a display they are skipped.
Use the same short-scratch recipe for the Release and TSan presets and
separate build directories. GNUstep Base 1.32 builds service-port socket
paths below its temporary directory. In the prior failing Release run,
the logged path ending in `NSMessagePort/ports/` was exactly 107 bytes:
the socket filename had been truncated. Both affected AppKit tests
passed with a short path. GNUstep checks `TEMP` and `TMP` before `TMPDIR`.
On hosts where `/tmp` is quota-constrained, use a short symlink to a
private on-disk directory for test `TMPDIR`. The first parallel matrix
on this host hit the quota, leaving truncated TSan fixture files and
failed X connections:

```sh
disk_scratch=$(mktemp -d "$PWD/build/gui-scratch.XXXXXX")
short_scratch=$(mktemp -d /tmp/mc.XXXXXX)
ln -s "$disk_scratch" "$short_scratch/rt"
```

Pass `TMPDIR="$short_scratch/rt"` to the CTest invocation above. Keep
compiler temporaries directly on disk; they don't need a short path.

For focused verification, use the same CTest invocation with
`-R '^(darwin-io\.unit|macho-inspector\.unit|launch\.fixture|coredata\.descriptors)$'`.
Both `launch.fixture` and `coredata.descriptors` link and run chained
and legacy-fixup guests. The offline recipe below replaces `/tmp` with a
fresh tmpfs. Run it from a checkout outside `/tmp`, with the toolchain and
fixture tools on `PATH` outside `/tmp` too. If using an extracted development
prefix, export its absolute path outside `/tmp` as `LOGIC_GNUSTEP_DEV_PREFIX`;
installed system headers need no override:

```sh
mkdir -p build
work=$(mktemp -d "$PWD/build/offline.XXXXXX")
mkdir "$work/source" "$work/out"
git archive HEAD | tar -x -C "$work/source"
bwrap --unshare-net --ro-bind / / --proc /proc --dev /dev --tmpfs /tmp \
    --bind "$work/out" "$work/out" \
    --setenv TMPDIR /tmp --setenv CCACHE_DISABLE 1 --setenv LOGIC_TEST_LAYOUT_Y y \
    --unsetenv TEMP --unsetenv TMP --chdir "$work/source" \
    sh -eu -c '
        cmake --preset dev -B "$1" -DLOGIC_TEST_GUEST_INITIALIZERS=ON \
            -DLOGIC_GNUSTEP_DEV_PREFIX="$2"
        cmake --build "$1" -j4
        xvfb-run -a -s "-screen 0 1024x768x24 -noreset" \
            ctest --test-dir "$1" --output-on-failure
    ' sh "$work/out" "${LOGIC_GNUSTEP_DEV_PREFIX:-}"
```

For an unmodified-app check, use a fresh short scratch directory and
the Release launcher. Keep the `.app` and its original bundled
frameworks together outside Git:

```sh
scratch=$(mktemp -d /tmp/mc.XXXXXX)
env -u GNUSTEP_HOME -u TEMP -u TMP TMPDIR="$scratch" \
    LOGIC_COMPAT_HOME="$scratch/home" \
    timeout -k 2 25 xvfb-run -a -s '-screen 0 1024x768x24 -noreset' \
    build/release-guest-fixture/bin/macho-run "$app_executable" \
    </dev/null >"$scratch/app.log" 2>&1
```

## Architecture

| Component | What it does | Boundary |
|---|---|---|
| `libs/macho/` | Intel slice selection, bounded dependency graphs, protected mappings with rollback, chained and dyld-info fixups (lazy binds applied eagerly), exports, initializer and entry-point validation, host images | Stable filesystem assumed. No shared cache, weak-bind coalescing, re-exports, environment search rules or cycles |
| `compat/runtime/` | `host_images()`: the system libraries a guest sees. `run_main`: Objective-C registration and initializers dependencies first, then `LC_MAIN`. Guest home directory and process arguments for Foundation. Main-queue dispatch, once and timers through the native Linux port | `dlsym` is restricted to `RTLD_DEFAULT` in the active graph. No guest pthread ABI or guest environment |
| `compat/objc/` | Validation and staging of compiled Objective-C metadata; conversion into libobjc2 classes; Darwin-contract messengers | No exceptions through guest frames, no Swift |
| `compat/darwin/` | Host credentials, descriptors, stdio, user attributes, temporary paths, Mach ticks and a Darwin `errno` | Other libSystem services and subset limits are in the [explicit export table](research/host-frameworks.md#libsystem) |
| `compat/appkit/` | `NSApplicationMain`, NIBArchive decoding, and GNUstep glue for containment, key codes, CoreGraphics, and QuartzCore path overlays | Limited path and opacity animation support; no secure nib coding or localized strings-table lookup; complex layout and binding are unverified |
| `third_party/` | libobjc2, libdispatch, GNUstep make, base, gui and back, built offline by Clang as external projects; spdlog; SDL (unused) | Provenance and licences in `third_party/README.md` |

Foundation and AppKit are GNUstep's. Do not hand-write Foundation or AppKit
classes; put behavior differences in categories under `compat/appkit/gnustep/`
or in the adapter. The reasoning and the measures taken to contain GNUstep
are in the [framework strategy](research/framework-strategy.md).

Two decisions depart from `AGENTS.md` and await the owner's confirmation:
windows and events use GNUstep back's X11 server instead of SDL, and drawing
uses cairo instead of a project renderer. The project's earlier SDL backend,
renderer, Objective-C runtimes and their fixtures were deleted after
`7314f99`.

## Compatibility evidence

* `appkit.window`: a compiled AppKit program opens a window, draws with
  CoreGraphics, repaints after a key press and terminates on close. A
  separate X11 client checks all 64,000 pixels before and after and the
  window's destruction. The window can be constructed by guest code or
  loaded from a nib through the Cocoa umbrella, where the repaint goes
  through a decoded menu action. The nib also contains a Quartz `QCView`;
  its layout and outlet are tested, and composition playback reports
  failure explicitly. Unsupported framework imports are rejected
  before guest execution.
  The code-built window also verifies a QuartzCore shape's fill, stroke,
  and intermediate opacity frame during its fade.
* `appkit.nib-application`: a bundle with a NIBArchive main nib, outlet
  connection, principal-class selection and `Info.plist` errors.
* `appkit.imageio`: selects an icon representation by its pixel size and
  writes a PNG using CoreServices' `kUTTypePNG`, independently checked
  by the fixture. The same program also exported a 32×32 frame from
  Sloth's unmodified icon.
* `appkit.webkit`: modern and legacy WebKit release-notes entry points
  show in-memory HTML and plain text in an AppKit window under Xvfb;
  tests check deferred callbacks, cancellation and the block-all rule.
* `foundation.urlsession`: GNUstep's libcurl-backed download delegates
  deliver loopback response files on the main queue in both fixup formats.
  Tests also cover redirects, transport errors, cancellation and invalidation.
* `libsystem.dispatch`: verifies main-thread FIFO, nested run-loop behavior,
  worker-thread submission, delayed work, once and timer delivery and
  cancellation from an SDK-free ARC guest, in both fixup encodings.
* `corefoundation.classes`: binds thirteen Foundation classes through
  CoreFoundation, checks their identity, reads empty array/dictionary slots
  before `main`, and verifies bundle-key and boolean values in both formats.
* `corefoundation.preferences`: verifies the current-user/any-host
  named-domain subset in both fixup formats, with separate processes
  checking writes, deletion, concurrent writer merge and retry after
  synchronization failure under a scratch guest home.
* `corefoundation.bundle-info`: `CFBundleCopyInfoDictionaryInDirectory`
  rereads XML and binary plists after a bundle is replaced, returns
  owned dictionaries, follows the bundle and framework layouts, and
  yields empty dictionaries or null for the failure cases, in both
  fixup formats.
* `cf-string-encoding.unit` and `corefoundation.classes`: charset names
  convert to CF and then NSString encodings, and a guest decodes
  UTF-8, Latin-1, Windows-1252, Latin-9 and ASCII bytes the way
  Sparkle decodes plain-text release notes.
* `coreservices.uti`: verifies the three legacy application, bundle and
  PNG string slots and CF ownership in both Mach-O fixup formats,
  including with AppKit disabled.
* `appkit.input-idle`: queries elapsed X11 input idle time through
  CoreGraphics and checks the zero result for unsupported inputs, no
  display, and a disabled extension, in both Mach-O fixup formats.
* `security.fixture`: verifies explicit authorization, key import,
  code-signing and transform failures for the Intel Sparkle imports in
  both fixup formats, including the retained error outputs.
* `service-management.fixture`: verifies that job submission and removal
  fail in both launchd domains, with retained errors readable through
  `CFErrorGetCode`, in both fixup formats.
* `appkit.carbon-layout`: `KCVisualizer`'s five Carbon imports read an XKB
  keyboard-layout snapshot as Intel `uchr` data, then CoreServices
  `UCKeyTranslate` translates the live buffer. Tests cover ownership,
  absent display, foreign and released pointers, and modifier tables.
  US and German Xvfb maps give different characters for the same virtual key.
* `objc.fixture`: a compiled ARC program covering dispatch of every Intel
  messenger form, nil receivers, ownership, Foundation collections, blocks,
  weak references and associated objects; 18 metadata corruptions rejected.
* `launch.fixture`: initializer order and arguments, exit status and the
  libSystem table for a C program with a dylib. The launcher also loads
  versioned frameworks from `Contents/Frameworks` via `@executable_path`
  and `@rpath`, and rejects symlinks that leave `Contents`. It admits a
  load-only libcompression dependency and rejects strong or weak imports
  targeting it in both fixup formats. Its IOKit guest checks the
  missing-power-service error and unchanged output slot in both formats.
  Its SystemConfiguration guest verifies a null console-user result and
  unchanged UID/GID slots, including when the host environment names a user.
  The weak-library guest verifies a present provider's initialized value,
  a null weak import when the provider is absent, a later required import,
  and rejection of a missing required load in both fixup formats.
  Its ApplicationServices guest checks owned process names for itself and
  another live process, bundle-name precedence, and invalid/missing PIDs.
  The Foundation guest reads `NSZeroRect` through the GOT and its height
  through a separate bind with a byte-24 addend.
  Its stack-protected guest verifies guard initialization before
  constructors and the terminating handler in both fixup formats.
* `macho-inspector.dyld-info-oracle`: decoded fixups of seven freshly linked
  images against `llvm-objdump`.
* The unmodified [KeepingYouAwake Launcher](research/independent-gui-app.md)
  exits 0. It is a background helper; neither Sloth nor KeyCastr has
  reached `LC_MAIN`.
* Logic Pro 10.8 build 5895 reaches dependency discovery, not guest code. Its Intel main has
  5,773 chained import records across 77 providers, including SwiftUI and
  Metal. See the [counts and checklist](research/loader-baseline.md#logic-pro-108-static-observations).

The guest programs are linked in both fixup encodings. The window and
launch tests have each been shown to fail under three injected faults,
listed in the documents linked above. Nothing has been compared with a
native macOS system.

## Verification

Use GCC through the presets. `scripts/check` runs the dev and ASan suites.
Guest-program tests need `LOGIC_TEST_GUEST_INITIALIZERS=ON`, `clang-21`,
`ld64.lld-21` and, for AppKit, an X display. Two upstream findings are
suppressed by name: fontconfig patterns held by gnustep-back at exit
(`tests/lsan-gnustep-back.supp`) and lock-order reports inside libobjc2
(`tests/tsan-gnustep.supp`). The archive parser completed 250,000
ASan+UBSan fuzz iterations seeded with the helper's actual nib. The two
AppKit tests also passed with the Objective-C glue rebuilt separately
with Clang ASan+UBSan instrumentation. A network-isolated dev build
without ccache took 36.55 s at four jobs; the no-op build took under
0.01 s and all 13 tests passed under Xvfb in 17.42 s.

At the Security checkpoint, the ASan+UBSan (with leak detection), TSan
and Release suites each passed 17/17 under Xvfb. The clean network-isolated
dev build took 37.47 s at four jobs without ccache; its no-op rebuild took
under 0.01 s and its 17/17 tests took 22.69 s. The incremental ASan build
took 3.57 s. With GUI support disabled, `objc.fixture`, `launch.fixture`
and `security.fixture` passed without `DISPLAY`.

At the ServiceManagement checkpoint, ASan+UBSan with leak detection, TSan
and Release each passed 18/18 under Xvfb. A clean network-isolated dev
build took 37.42 s at four jobs without ccache; the no-op rebuild took
under 0.01 s and its 18/18 tests took 23.08 s. The four runtime fixtures
(`objc`, `launch`, `security`, and `service-management`) also passed with
GUI support disabled. The incremental ASan build took 3.63 s at four jobs.
The new fixture, including fresh Release process startup, took a median
11.0 ms over 16 runs without a display.

At the SystemConfiguration checkpoint, the extended `launch.fixture`
passed without GUI support, and ASan+UBSan with leak detection, TSan,
and Release each passed 18/18 under Xvfb. A clean network-isolated dev
build took 37.72 s at four jobs without ccache; its no-op rebuild took
under 0.01 s and its 18/18 tests took 23.38 s. The ASan incremental
build took 3.49 s. The console-user guest took a median 10.7 ms over
16 fresh Release launches without a display.

At the missing-weak-library checkpoint, ASan+UBSan with leak detection,
TSan, and Release each passed 18/18 under Xvfb. A clean network-isolated dev
build took 42.15 s at four jobs without ccache, its no-op rebuild took
under 0.01 s, and its 18/18 tests took 23.38 s. The loader unit tests
and `launch.fixture` also passed with GUI support disabled. The whole-image
metadata fuzzer ran 20,000 ASan+UBSan iterations seeded with the linked
fixtures. The incremental ASan build took 14.53 s at four jobs. Across
20 fresh Release launches per case, the guest fixture took a median
11.0 ms with the provider present and 10.8 ms without it.

At the WebKit checkpoint, ASan+UBSan with leak detection, TSan, Release,
and a fresh network-isolated dev build each passed 20/20 under Xvfb.
The clean build took 36.15 s at four jobs with ccache disabled; the no-op
rebuild took under 0.01 s and its tests took 24.62 s. The new WebKit guest
also passed with the Objective-C glue separately rebuilt under Clang
ASan+UBSan. The release-notes extractor completed 100,000 fuzz iterations
under ASan+UBSan without a finding. The no-GUI build passed `objc.fixture`
and `launch.fixture`.

At the ApplicationServices checkpoint, ASan+UBSan with leak detection,
TSan, Release, and a clean network-isolated dev build each passed 20/20
under Xvfb. The clean build took 37.71 s at four jobs without ccache, the
no-op build took 0.01 s, and the tests took 24.58 s. The no-GUI build passed
`objc.fixture` and `launch.fixture`. The incremental ASan build took
3.62 s. The process-name guest ran in a median 10.9 ms over 16 fresh
Release launches. The bounded plist parser, seeded with bundle-name
fixtures, completed 100,000 out-of-tree ASan+UBSan fuzz iterations.

At the `NSZeroRect` checkpoint, ASan+UBSan with leak detection, TSan,
Release, and a clean network-isolated dev build each passed 20/20 under
Xvfb. The clean build took 38.10 s at four jobs without ccache, its
no-op rebuild took under 0.01 s, and its tests took 24.85 s. The no-GUI
build passed `objc.fixture` and `launch.fixture`. The ASan incremental
build took 3.23 s, and the rectangle fixture took a median 10.9 ms over
16 fresh Release launches.

At the URLSession checkpoint, ASan+UBSan with leak detection, TSan,
Release, and the clean network-isolated dev build passed 21/21 tests. The
network-isolated build took 37.66 s without ccache; its no-op build took
0.01 s and its tests (including the private loopback server) took
26.59 s. The Release incremental build took 12.61 s. The loopback
guest also passed against GNUstep with all four patched files separately
rebuilt under Clang ASan+UBSan. With AppKit disabled, the URLSession,
Objective-C and launch fixtures passed; with URLSession also disabled,
the Objective-C and launch fixtures still passed. The out-of-tree HTTPS
probe rejected an untrusted certificate and accepted the fixture CA
when explicitly configured. TSan also passed three consecutive focused
loopback runs with libobjc2's ARC atomics instrumented and no new
suppressions.

At the stack-protector checkpoint, ASan+UBSan with leak detection, TSan,
Release, and the clean network-isolated dev build passed 21/21 tests
under Xvfb. The offline build took 45.51 s at four jobs without ccache,
its no-op build took under 0.01 s, and its tests took 27.10 s.
The Release incremental build took 5.51 s. The stack-protected guest
took a median 13.4 ms over 16 fresh Release launches. The no-GUI build
passed `objc.fixture`, `launch.fixture` and `foundation.urlsession`.

At the libdispatch checkpoint, ASan+UBSan (including leak detection),
TSan and Release each passed 22/22 under Xvfb. TSan passed eight
consecutive focused dispatch runs. Upstream `dispatch_apply`,
`dispatch_after`, `dispatch_timer`, and `dispatch_timer_set_time`
passed in a standalone native build. The Mach-O metadata fuzzer ran
20,000 ASan+UBSan iterations seeded with the linked guest. The no-GUI
build passed `objc.fixture`, `launch.fixture`, `foundation.urlsession`
and `libsystem.dispatch`. The Release incremental build took 2.69 s.
The fresh network-isolated GCC build passed all 22 tests under Xvfb:
38.00 s to build at four jobs without ccache, no work on a no-op
rebuild, and 27.91 s to test.

At the CoreFoundation checkpoint, ASan+UBSan with leak detection, TSan
and Release each passed 23/23 under Xvfb. The clean network-isolated build
took 43.61 s at four jobs without ccache, had no work on a no-op
rebuild, and passed 23/23 under Xvfb in 28.41 s. The Release
incremental build took 4.41 s. The CoreFoundation guest ran in a
median 14.7 ms over 16 fresh Release launches. The five headless
fixtures (`objc`, `launch`, `foundation.urlsession`, `libsystem.dispatch`,
and `corefoundation.classes`) passed without AppKit or a display.

At the named-domain CFPreferences checkpoint, Release, TSan and
ASan+UBSan with leak detection each passed 24/24 under Xvfb. The clean
network-isolated GCC build took 42.89 s at four jobs without ccache,
had no work on a no-op rebuild, and passed 24/24 in 29.75 s. The no-GUI build passed
the six focused runtime fixtures. The ASan incremental build took
6.49 s. The median of 16 fresh Release launches checking saved
values was 14.9 ms. An additional probe wrote in one fixup format and
read and deleted in the other; all five CFPreferences imports bound
to CoreFoundation in both.

At the legacy CoreServices UTI checkpoint, Release, TSan and ASan+UBSan
with leak detection each passed 25/25 under Xvfb. A clean network-isolated
GCC build without ccache took 42.17 s at four jobs and passed 25/25
in 30.16 s; its no-op rebuild did no work. The focused UTI and
CoreFoundation fixtures passed without AppKit. The Release incremental
build took 1.85 s, including 1.82 s to compile `gnustep_images.cpp`
and 10 ms to link `macho-run`. The median of 16 fresh Release launches
of the UTI fixture was 14.7 ms.

At the CFBundle info checkpoint, Release, TSan and ASan+UBSan with leak
detection each passed 26/26 under Xvfb before a final change to the
missing-directory result; after it the three CoreFoundation fixtures
passed again in all three trees. A clean network-isolated GCC build
without ccache took 42.48 s at four jobs, did no work on a no-op
rebuild, and passed 26/26 in 30.79 s. Incremental builds that
recompiled the patched GNUstep Base file took 10.90 s (Release),
18.67 s (ASan) and 11.43 s (TSan). An out-of-tree libFuzzer harness
(ASan+UBSan, leak detection) wrote each input as a bundle's
`Info.plist` and called the reader. Its first runs found two defects:
GNUstep's own binary format allocating 8 GiB from a length field, now
kept away from the decoder, and a raised exception with leaked tag
state in GNUstep's XML reader, fixed in the vendored file. It then
completed 300,000 and 100,000 runs without a finding. Only the harness
and reader are coverage-instrumented, so GNUstep's decoders were
mutated blindly.

At the CFString encoding checkpoint, Release, ASan+UBSan with leak
detection, TSan and a clean network-isolated GCC build each passed
27/27 under Xvfb. The offline build took 38.73 s at four jobs without
ccache and did no work on a no-op rebuild. Incremental builds took
1.99 s (Release), 5.17 s (ASan) and 2.11 s (TSan).

`scripts/missing-imports.py` lists every import an application's
images bind that the host images lack, from `macho-inspect --fixups`
and the generated text stubs. Use it instead of launching once per
missing symbol.

At the CoreGraphics idle-time checkpoint, Release, TSan and ASan+UBSan
with leak detection each passed 28/28 using libXss. The clean network-isolated
GCC build without libXss also passed 28/28; it took 41.58 s at four jobs,
had no work on a no-op rebuild, and took 31.11 s to test. A Release
incremental build of the idle adapter took 32 ms to compile the file
and 14 ms to link `macho-run`. The median of 64 native queries on
private Xvfb, including the display connection, was 0.060 ms.

The libSystem assertion checkpoint verifies the complete `__assert_rtn`
diagnostic and `SIGABRT` for named, null and legacy function arguments
in both fixup formats. `launch.fixture` also passed without AppKit.
The Release incremental build took 1.96 s; Ninja recorded 25 ms to
compile the assertion adapter and 11 ms to link `macho-run`.
Release, TSan, ASan+UBSan with leak detection, and the clean
network-isolated GCC build each passed 28/28. The clean build took
40.55 s at four jobs without ccache and did no work on a no-op rebuild.

The `__bzero` checkpoint verifies exact byte clearing and the Intel RAX
result for four lengths and `(NULL, 0)` in both fixup formats, also
without AppKit. `macho-inspect --fixups` confirmed the `___bzero` bind
with addend zero in both guests. The Release incremental build took
2.42 s, including 2,372 ms for `gnustep_images.cpp` and 19 ms to link
`macho-run`. The clean network-isolated GCC build took 40.29 s at four
jobs without ccache, did no work on a no-op rebuild, and passed 28/28
in 36.03 s. Release, ASan+UBSan with leak detection, and TSan also
passed 28/28 each.

The unified logging fixture verifies all four Sparkle imports in both
fixup formats, also without AppKit. It checks ARC lifetime, handle
interning, compiler-packed public strings, severity filtering and
silence for unsupported or private records. The Release incremental
build took 2.03 s, including 950 ms for `os_log_image.cpp` and 12 ms
to link `macho-run`. A single-threaded Release Mach-O query probe
measured about 8 ns per `os_log_type_enabled` call with one handle
(median of nine paired four-million-call and no-loop launches).
An out-of-tree ASan+UBSan guest checked 1,035 malformed records in each
fixup format, including every single-byte change to the record header.
Release, ASan+UBSan with leak detection, TSan, and the clean
network-isolated GCC build passed 29/29 each. The offline build took
42.53 s at four jobs without ccache, did no work on a no-op rebuild and
tested in 32.52 s.

The `arc4random_uniform` checkpoint verifies zero and unit bounds and
range through `UINT32_MAX` in both fixup formats. It also passed with
AppKit disabled. `macho-inspect --fixups` confirmed a zero-addend
libSystem bind in both guest executables; `readelf` confirmed the
launcher's direct `arc4random_uniform@GLIBC_2.36` reference. The
Release incremental build took 2.32 s; Ninja recorded 2,272 ms to
compile `gnustep_images.cpp` and 16 ms to link `macho-run`. Both the
native ELF and Release Mach-O probes measured about 17 ns per call
at `UINT32_MAX` (nine paired 200,000-call and no-loop launches each).
Release, ASan+UBSan with leak detection, TSan, and the clean
network-isolated GCC build passed 29/29 each. The offline build took
40.52 s at four jobs without ccache, did no work on a no-op rebuild
and tested in 33.37 s.

The `close` checkpoint verifies actual closure of an inherited
descriptor, the unchanged guest errno on success and `EBADF` on
repeated close in both fixup formats, also without AppKit. An
out-of-tree probe injected four syscall failures and confirmed one
attempt, preserved host errno and Darwin numbers, including Linux
`EDQUOT` 122 to Darwin 69. The Release incremental build took 2.81 s,
including 77 ms to compile `io.cpp` and 22 ms to link `macho-run`.
The invalid-descriptor native probe measured 36.4 ns per raw syscall
and 37.7 ns per adapter call (nine paired runs of 500,000 calls; paired
median delta 1.2 ns). Release, ASan+UBSan with leak detection, TSan
and the clean network-isolated GCC build passed 29/29 each. The
offline build took 40.97 s at four jobs without ccache, did no work
on a no-op rebuild and tested in 33.95 s.

The `dlsym(RTLD_DEFAULT)` checkpoint verifies function calls, data-slot
identity, executable precedence and misses through both fixup formats.
Lookup works inside a guest initializer. The loader tests check malformed
export tries, borrowed host-name lifetime and exclusion of unloaded
providers. Release Ninja recorded 2,596 ms for `macho_mapping.cpp`,
1,645 ms for `launch.cpp`, and 46 ms to link `macho-run`. A Release
Mach-O probe with only libSystem measured 50 ns per hit and 97 ns per
miss (median of nine paired million-call and no-loop launches each).
The focused loader and launch tests also passed without AppKit. The
ASan+UBSan metadata fuzzer completed 20,000 iterations seeded with the
linked guests and dylibs. The clean network-isolated GCC build took
41.35 s at four jobs without ccache, had no work on a no-op rebuild,
and passed 29/29 in 33.15 s. Release, ASan+UBSan with leak detection,
and TSan also passed 29/29 each.

The `fchown` checkpoint checks real regular-file and symlink metadata,
unchanged-ID sentinels, and Darwin errno in both fixup formats. The
fixture uses its effective UID and GID and verifies that the host
clears the scratch file's set-user-ID bit. An injected syscall probe
verified full-width IDs, host errno preservation, and translations for
`EPERM`, `EROFS`, `EOPNOTSUPP` and `EOVERFLOW`.
The Release incremental build took 1.90 s, including 49 ms to compile
`io.cpp` and 11 ms to link `macho-run`. A native invalid-descriptor
probe measured 79.9 ns per raw call and 81.5 ns per adapter call
(nine paired 250,000-call runs). Release, ASan+UBSan with leak
detection, and TSan each passed 29/29 before the fixture switched
from a supplementary group to the effective group; the revised
launcher fixture passed in all three profiles. The network-isolated
GCC build took 41.09 s with ccache disabled, had no work on a no-op
rebuild, and passed 29/29 with the revised fixture in 46.15 s.

The `fclose` checkpoint adds opaque `fopen` stream handles with
`fclose`, `fwrite` and `fileno`. Both fixture encodings verify output
flush and descriptor closure after success and `ENOSPC`; a unit case
checks the distinct Darwin `EAGAIN` value and preserved host errno.
The focused launcher and I/O tests also passed without AppKit.
Under Xvfb, the unmodified KeepingYouAwake Launcher still reached
`LC_MAIN` and exited 0.
The initial Release incremental build took 1.82 s. After the fixture
and test additions, Ninja recorded 122 ms for `io.cpp` and 10 ms to
link `macho-run`. Project integer aliases in `libs/utils/include/logic_compat/types.hpp`
are used in the updated descriptor and stream interfaces.
A native open/write/close probe using `/dev/null` measured median
times of 904 ns with libc close and 925 ns with the adapter. The
median paired difference was 6 ns over nine 20,000-iteration pairs.
Release, ASan+UBSan with leak detection, TSan, and the clean
network-isolated GCC build each passed 29/29. The offline build
took 41.87 s, did no work on a no-op rebuild, and tested in 40.49 s.

The stream-read checkpoint adds `fread`, `fseek`, `ftell` and `rewind`
to the existing opaque stdio bridge. The launcher fixture verifies
64-bit positioning, short reads at EOF and rewind in both fixup
formats. The nonblocking-pipe unit test distinguishes `EAGAIN`
and `ESPIPE` from EOF and checks errno preservation. The Release
incremental build took 1.86 s, including 127 ms for `io.cpp` and
13 ms to link `macho-run`. The focused tests also passed without
AppKit. The unmodified KeepingYouAwake Launcher still reached
`LC_MAIN` and exited 0 under Xvfb. Buffered one-byte reads from
`/dev/zero` took 3.6 ns through libc and 7.3 ns through the adapter
(nine paired runs of one million reads, median paired difference
3.7 ns).
Release, ASan+UBSan with leak detection, TSan, and the clean
network-isolated GCC build each passed 29/29. The offline build took
52.85 s, did no work on a no-op rebuild, and tested in 34.37 s.
Two Release GUI tests initially failed to bind GNUstep sockets under
a long `TMPDIR`; the full suite passed with a short scratch path.

The `geteuid` checkpoint verifies the host effective UID and unchanged
guest errno in both fixup formats. The fixture passed as UID 1000 and
as UID 0 in an isolated user namespace. The Release incremental build took
1.96 s, including 31 ms to compile `process.cpp` and 12 ms to link
`macho-run`. At that checkpoint Sloth advanced to `_getxattr`, and
KeyCastr still stopped at ShortcutRecorder's CoreData load.
The native effective-UID probe measured 34.6 ns through libc and 34.5 ns
through the adapter (nine paired runs of 500,000 calls; paired median
difference rounded to 0.0 ns).

The inspector's numeric-alias migration was verified independently with
identical GCC disassembly and relocations before and after. The focused
inspector tests passed in headless GCC dev and ASan+UBSan; each headless
suite passed 8/8. The integrated Mach-O metadata fuzzer completed 20,000
ASan+UBSan runs seeded with linked chained and dyld-info guests. The
remaining alias audit begins with dependency
resolution, exports, fixups, initializers, and mapping. Review foreign
and variadic ABI types individually.

The path-xattr and temporary-path checkpoints passed in both Mach-O
encodings and with AppKit disabled. The xattr fixture verifies binary
data, no-follow behavior and translated errors; the temporary-path
fixture verifies unique creation, permissions, preserved suffixes and
failure paths. The Release incremental builds took 1.85 s and 1.84 s.

The CoreData descriptor checkpoint passed in both fixup formats,
including with AppKit disabled. Its Release incremental build took
2.23 s. KeyCastr passed CoreData discovery, then stopped at
`_CFNotificationCenterAddObserver` in KCVisualizer. Keyboard-layout
notification delivery and removal need observable verification before
this binding can be counted as supported.

The Mach clock checkpoint passed with both fixup formats and a host
monotonic-clock oracle in an isolated adapter probe. The `open` fixture
verified the variadic creation mode, common flags, and `O_SYMLINK`
ownership without following the final link. The Release incremental
builds took 1.87 s and 1.80 s, respectively. The generated-stub audit at
this point reports 46 strong misses across Sloth and Sparkle, including
the `NSLayoutConstraint` false positive; 23 are libSystem misses
(20 Sloth and 3 Sparkle).
The tracked Mach adapters use internal names distinct from
`system.cpp` in the local Darwin draft; both source files and
both headers were compiled together without duplicate definitions.
The native monotonic-tick probe measured 15.9 ns for the direct
implementation and 16.3 ns for the adapter (nine paired runs of
500,000 reads; paired median difference 0.4 ns).
The dangling-link open/close probe took 350 ns using direct `O_PATH`
and 663 ns using the adapter's two-call fallback (nine paired runs
of 25,000 opens; paired median difference 312 ns).
The unmodified KeepingYouAwake Launcher still reaches `LC_MAIN` and
exits 0 under Xvfb in the integrated Release build. Neither Sloth nor
KeyCastr has reached guest startup. Logic's supplied DMG matches the
recorded checksum and remains unexecuted.

The final integrated code passed the full matrix with the short,
disk-backed test scratch path. The clean GCC build ran with ccache
disabled and an empty network routing table; its no-op rebuild did
no work. Build times for the first three rows are incremental.

| Profile | CTest | Build time | Test time |
|---|---:|---:|---:|
| Release | 30/30 | 2.96 s | 55.94 s |
| ASan+UBSan with leak detection | 30/30 | 6.23 s | 72.40 s |
| TSan | 30/30 | 3.32 s | 103.84 s |
| Clean network-isolated GCC dev | 30/30 | 44.18 s | 34.16 s |

The final `launch.fixture` and `coredata.descriptors` also passed with
AppKit disabled. The current Linux window, repaint, input and close
evidence remains from SDK-free guests.

`appkit.keyboard-observer` verifies KCVisualizer's exact distributed
observer calls against two real XKB map changes under private Xvfb.
Both fixture encodings receive callbacks on the main thread and read
the new Carbon layout. The second observer continues receiving callbacks
after the first is removed. Unmodified KeyCastr passes the three
notification binds and stops at `_sscanf` before `LC_MAIN`.
The initial Release incremental build took 2.76 s and the focused
two-format test took 0.30 s end-to-end, including both Xvfb startups.
The watcher object is compiled with the active sanitizer flags in
ASan+UBSan and TSan builds.
To repeat just this test, run
`ctest --test-dir build/release-guest-fixture -V -R '^appkit\.keyboard-observer$'`
with `xvfb-run` and `setxkbmap` on `PATH`. The fixture creates its own
displays and does not change the user's keyboard layout.
Release, ASan+UBSan with leak detection, and TSan each passed 31/31
before the final X11 registration synchronization change. After
that change the focused observer fixture passed again in all three
profiles (0.33 s, 1.34 s, and 2.07 s). The final clean network-isolated
GCC build took 41.95 s, did no work on a no-op rebuild, and passed
31/31 in 34.01 s. The launcher and descriptor fixtures still passed
with AppKit disabled.

The `sscanf` checkpoint verifies the observed Intel version scan,
matching failure, EOF and a call with stack-passed outputs in both
fixup formats. Release rebuilt in 1.82 s (179 ms to compile `io.cpp`,
10 ms to link `macho-run`). At that checkpoint unmodified KeyCastr stopped at
`_NSImageNameApplicationIcon` before `LC_MAIN`.
A native version-scan benchmark measured 52.3 ns through libc and
58.0 ns through the adapter (nine paired runs of 200,000 scans;
paired median difference 4.5 ns).
The focused launcher and I/O tests also passed without AppKit.
Under Xvfb, the unmodified KeepingYouAwake Launcher still reaches
`LC_MAIN` and exits 0.
Release, ASan+UBSan with leak detection, TSan, and a clean
network-isolated GCC build each passed 31/31. The offline build
took 42.45 s, did no work on a no-op rebuild, and tested in 36.93 s.

## Engineering priorities

1. Sloth and KeyCastr bind past Sparkle's `_statfs$INODE64` and stop at
   `_sysctlbyname` from libSystem. Identify the names and size/error contract
   at Sparkle's call sites before exporting it. Neither original application
   has reached its main entry or called the filesystem adapter.
   After an original app reaches `LC_MAIN`, use the fixture's X11 observer
   strategy to verify mapping, rendering, input, and close on the app.
2. Widen libSystem and CoreGraphics from what such applications import, one
   verified function at a time. Do not pass unknown symbols through to
   glibc: constants and layouts differ.
3. Unwinding and exceptions through guest frames. Sparkle imports
   `_objc_exception_throw` strongly. Its Intel image uses compact unwind
   for exception cleanup; its two `__eh_frame` FDEs carry no LSDA.
   [PC-to-image lookup and compact unwind decoding](research/guest-unwinding.md)
   now locate bounded version-1 records, exception-data offsets and personality
   slots. The compiled compact-only cleanup and catch now execute through
   `macho-run` with both fixup formats: one cleanup and status 73.
   Darling dyld's [unwind-section lookup](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/src/ImageLoaderMachO.cpp#L1826),
   Darling libunwind's [compact decoder](https://github.com/darlinghq/darling-libunwind/blob/f44643b390f3c8c2ddb52a8f7a1102017d374ff7/libunwind/src/UnwindCursor.hpp#L1961)
   and [objc4's personality](https://github.com/darlinghq/darling-objc4/blob/e1e7b161e3b5a56ed88d4f87d34f19c49bfbf01e/runtime/objc-exception.mm#L512)
   are references. Linux libobjc2's
   typed-catch data and rethrow signature differ from Darwin's.
4. Guest pthread ABI and dispatch behavior beyond the main queue.
5. Extend the guest dyld surface beyond `dlsym(RTLD_DEFAULT)`: `dlopen`,
   error state, image callbacks and loading bundled frameworks at run time.
6. `macho-run` finds the one-getter SwiftUI provider, then stops at Darwin
   `libswiftCore.dylib` in `MASwiftUtilities` before binding. The linked app
   slices exceed the former aggregate limit; the loader now budgets only
   simultaneously retained source bytes. The [dependency inventory](research/loader-baseline.md#logic-dependency-discovery-on-linux)
   distinguishes missing providers from missing symbols. SwiftUI view hosting,
   Metal, Core Audio and Audio Units remain unimplemented.

## Monorepo checkpoint

The [module map](architecture.md) describes independently buildable targets
and their public include paths. The full suite passed 42/42 in a clean,
network-isolated GCC Debug build and in Release, ASan+UBSan with leak
detection, and TSan builds. The GUI-enabled shared CMake graph had 65 targets
and no cycles. A clean `--target logic_appkit` build produced no guest
runtime, launcher, or libdispatch. The standalone AppKit export test also
passed in a shared-library build; it links to AppKit without a direct
dependency on the GNUstep support library. `LOGIC_GNUSTEP_GUI=OFF` passed 32/32;
its launcher has no GNUstep GUI or X11 dependency. The core-only build
passed 10/10 with X11 discovery disabled. `LOGIC_BUILD_X11=ON` with
`LOGIC_GNUSTEP=OFF` built and passed the X11 backend test without
building GNUstep or the launcher. The relocated Mach-O metadata
harness ran 20,000 ASan+UBSan iterations without a sanitizer finding
during the migration.

The application-icon experiment is parked on the local
`wip/app-icon-before-monorepo` branch (`36dc369`). Its fixture exposed the
GNUstep versus macOS bundle-resource layout difference; it was not
verified or merged with the migration. The uncommitted Darwin draft
files were relocated byte-for-byte to `compat/darwin/`.

Per-file Darling pins, notices and decisions are in
[darling-reuse.md](research/darling-reuse.md). No proprietary application
bytes are stored in the repository.

## Shared utilities and build iteration

The [utilities API](architecture.md#shared-utilities) has no target
dependencies. Mach-O and NIBArchive now share the same overflow-safe
range check. AppKit builds its Objective-C sources separately and
tracks their actual headers. The [build measurements](setup/verification.md#appkit-incremental-build-checkpoint)
record the improvement from eight files and 0.70 s to one file and
0.15 s after an ImageIO edit.

The first-party CMake policy range is 4.0–4.4.2, with 4.4.2 as the
standard. Clean network-isolated Debug passed 43/43 on 4.4.2. Release,
ASan+UBSan with leak detection, and TSan passed 43/43 on 4.2.3. The
CMake 4.0 core build passed 11/11, and utilities built and tested
without building any guest or platform module.
