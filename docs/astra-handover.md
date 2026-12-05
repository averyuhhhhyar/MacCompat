# Astra engineering handover

## Where to resume

The working GUI entry point is `src/tools/macho_run/main.cpp`. Run ColorWindow
first using the [standalone build and Xvfb recipe](research/loader-baseline.md#standalone-launcher).
The app and compatibility root are separate inputs. The root contains
project-built Mach-O providers, not Apple's libraries. The launcher runs
trusted Intel guest code in its own process on the Linux stack.

`3f71c02` is the last checkpoint before initializer execution. Subsequent
work added executable-relative path resolution (`38c2aea`), launcher
initializer execution (`e179a18`), binder records for imported Objective-C
inheritance fields (`790c24a`), and alpha blending onto opaque backing
(`09b2362`). Once the bind contract was integrated, `57e2c38` added the
compiled ivar-free `ColorView : NSView`. The initializer and graphics paths can be tested independently.
`AGENTS.md` governs the project; `docs/handover.md` records the earlier
inspector and build-system history.

## Architecture and boundaries

| Component | Proven behavior | Important boundary |
|---|---|---|
| `src/loader/`, `include/logic_compat/macho/` | Intel slice selection, bounded graph discovery, protected mappings with rollback, chained and dyld-info fixups (lazy binds applied eagerly) and ordinary exports. Initializers are planned dependency-first; pointers precede offsets within an image. | Stable filesystem assumed. No shared cache, weak-bind coalescing, general re-exports, environment search rules or cycles. Metadata validation is not a sandbox or proof of a function's ABI. |
| Launcher and providers | Validates the entire initializer plan and entry, installs writable provider exports and registers Objective-C before executing guest code. Propagates `main`'s status. | Three mandatory direct leaf providers and optional libSystem for `getpid`. No Darwin dyld, bootstrap stack, libSystem process globals, initializer `ProgramVars`, general exit handling or `+load`. |
| `src/objc/darwin/`, `src/runtime/` | [Darwin-layout Objective-C runtime and host images](research/host-frameworks.md): compiled class records are the class objects, system images are tables of host addresses, and `runtime::run_main` starts an executable on them. A clang-compiled ARC program passes under ASan+UBSan in both fixup encodings. | Mutex per send, no weak references, forwarding, exceptions or Swift. libSystem, Foundation and AppKit host images are nearly empty. This is the path for real applications. |
| `src/objc/` (fixture registry) | Bounded serial registry and typed IMPs; validated compiler metadata, default retain counts, a typed final `dealloc` and explicit thread-local pools. The provider supports [strong assignment](research/loader-baseline.md#strong-slot-assignment) and [zeroing weak slots, copy and move](research/loader-baseline.md#zeroing-weak-slots). | Opaque host identities are not Darwin class layouts. No general metaclass object model, forwarding, concurrent ownership operations, full ARC or complete Intel messenger. |
| `src/darwin/`, `src/corefoundation/` | Host-backed `getpid`, bounded `write`/errno translation, UTF-8 strings and a same-thread, default-mode run-loop source. | Fixture adapters. No general process/thread bootstrap, Mach ports, IPC, Foundation objects, run-loop modes or GUI run-loop integration. |
| `src/appkit/`, `src/coregraphics/`, `src/platform/linux/` | Single-window allocation/show/close, application run/stop, Space dispatch, content invalidation, deferred `drawRect:`, scoped graphics context, integral fills and source-over on opaque backing. | Borrowed objects, no general responder/view hierarchy, lifecycle notifications, text/IME, compositing or full graphics state. SDL provides Linux video/input only. |

## Compatibility evidence

* An out-of-process X11 observer discovers ColorWindow by launcher PID,
  reads every pixel before and after Space, requests close, and verifies
  `DestroyNotify`. The launcher and observer both exit 0. The test exercises
  an empty plan and a provider-initialized color copied by an executable
  initializer. A late malformed target is rejected before an earlier trapping
  provider initializer executes.
* Logic Pro 10.8 build 5895 has **only** been inspected. Its Intel main has
  5,773 chained import records across 77 provider labels, including
  `_NSApplicationMain`, super/structure-return messengers, SwiftUI and
  CoreGraphics state and drawing imports. MAApplication's Intel slice has
  704 records across 15 labels. These are binding requirements, not an
  observed startup sequence. See the [counts, sample selection and reproduction](research/loader-baseline.md#logic-pro-108-static-observations).
* [`LC_DYLD_INFO` opcodes](research/loader-baseline.md#dyld-info-rebase-and-bind-opcodes)
  were cross-checked against `llvm-objdump` on 24 independently built Intel
  images. A ColorWindow linked with `-no_fixup_chains` passes the same X11
  oracle through 15 lazy stubs.
* Per-file Darling pins, notices and decisions are in
  [darling-reuse.md](research/darling-reuse.md). The loader/runtime sources
  consulted include Apple-origin APSL 2.0 dyld and objc4, Darling's GPL mldr,
  and Cocotron/Onyx2D components with MIT or Khronos notices. These paths use
  independently written subsets and vendored SDL, not copied framework code.
  No proprietary application bytes are test inputs in the repository.

## Verification and known failures

Use GCC and the isolated Ninja presets, not the unqualified compiler on PATH.
`scripts/check` runs the normal dev and ASan suites. The GUI acceptance suite
requires `LOGIC_BUILD_SDL=ON`, `LOGIC_TEST_GUEST_INITIALIZERS=ON`, a local
Intel Mach-O linker and Xvfb. Keep `SDL_X11_SHARED=OFF` for verified leak
checking; the dynamically unloaded X11 configuration has a known
LeakSanitizer failure. A dummy-driver pass does not verify X11. Tests are
in `tests/unit/`, `tests/integration/`, and SDK-free sources in `tests/fixtures/`.
The metadata fuzz smoke run covers chained fixups and export lookup, not
guest execution or concurrent filesystem traversal.

On the combined `57e2c38` tree the `BUILD_TESTING=OFF` launcher passed both
ColorWindow variants directly on Xvfb with `ASAN_OPTIONS=exitcode=86:detect_leaks=1`
and `UBSAN_OPTIONS=halt_on_error=1:exitcode=86`; the malformed plan produced
the expected status 1. The full GUI CTest suite passed 6/6 in 5.31 s.
The metadata fuzzer completed 20,000 seeded runs without a finding on the
integrated loader; this is not coverage of Objective-C realization.
The final non-GUI dev, ASan+UBSan and TSan suites each passed 4/4;
the release guest-fixture suite passed 5/5. No known failing test in these
configurations remains. TSan did not exercise guest GUI code.

## Engineering priorities

The subsequent no-nib [bundle entry milestone](research/loader-baseline.md#intel-bundle-entry)
verified the `_NSApplicationMain` import, principal subclass selection,
`finishLaunching` and process exit on Xvfb. Logic's `CLgApplication` metadata
and its other provider requirements remain outside this tested subset.

1. Preserve the external GUI oracle whenever changing startup, class
   registration, event delivery or presentation. Exercise bad metadata as
   well as successful class sends; retain the first-frame constructor test.
2. Identify the minimum application bootstrap and process/lifetime contracts
   on a legally available Intel macOS installation. `_NSApplicationMain`
   and a principal class in the plist do not alone identify when or how
   Logic reaches AppKit. Do not substitute a success-returning stub.
3. Superclass lookup is now [tested for normal Intel super sends](research/loader-baseline.md#intel-objc_msgsendsuper2).
   The [32-byte CGRect super return](research/loader-baseline.md#intel-structure-return-super-send)
   also preserves the original receiver, and [ordinary CGRect dispatch](research/loader-baseline.md#ordinary-intel-structure-return-dispatch)
   selects a compiled subclass override. Add fixtures for other required ABI
   signatures and ownership across a callback or autorelease
   boundary. Stage metadata and validate every reference before publishing
   new classes. Do not confuse an exported provider address with a live
   Darwin metaclass.
4. [Integral translations](research/loader-baseline.md#integral-ctm-translation),
   [integral axis scales](research/loader-baseline.md#integral-ctm-scaling)
   and device-space rectangular clips now pass pixel readback. The transform
   is two scale factors and two offsets, not a matrix: use a separate pixel
   test for rotation, fractional factors or `CGContextConcatCTM` before
   advancing to image drawing. Trace an independent GUI application's actual
   import and call sequence before expanding provider coverage. Audio, MIDI,
   Audio Units and Logic-specific work remain downstream.

5. The [independent application trace](research/independent-gui-app.md)
   gives the next startup target: an unmodified MIT-licensed Intel login-item
   helper with twelve imports and a ten-message delegate method. Its `main`
   runs and stops in `NSApplicationMain`. Remaining gaps: Foundation
   behavior, nib loading, `NSWorkspace` and `terminate:`.
6. Foundation and AppKit are the [vendored GNUstep base and gui on libobjc2](research/framework-strategy.md),
   built offline by default and reached through `src/objc/gnu/adapter.cpp`
   and host images backed by the native libraries. `macho-run-gnustep` is
   the launcher to continue with: a compiled AppKit program opens a window,
   draws with CoreGraphics, takes a key press and closes under the external
   X11 observer, and the independent launcher runs to exit. Windows and
   drawing on this path are GNUstep back's X11 and cairo, not SDL or the
   project renderer. Next steps are listed in that document; the first is
   to move the remaining unique tests off `macho-run` and delete the older
   runtimes. Do not hand-write Foundation or AppKit classes.
7. Port the ColorWindow fixtures and `src/appkit/` to the Darwin-layout
   runtime, then delete the fixture registry and its Mach-O thunk providers.

The [defect ledger](../DEFECTS.md) is the authoritative inventory of remaining
limits. No end-to-end Logic or production music workflow has been verified.
