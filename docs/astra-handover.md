# Astra engineering handover

This is a working handover, kept current while development continues. The
[defect ledger](../DEFECTS.md) is the authoritative list of limits.
`AGENTS.md` governs the project; `docs/handover.md` records the earlier
inspector and build-system history.

## Where to resume

`macho-run EXECUTABLE [ARG ...]` (`src/tools/macho_run/main.cpp`) is the one
launcher. It binds an Intel executable and the Mach-O libraries inside its
application against host-implemented system images, then runs it in the
launcher's own process on the Linux stack. Guest code is trusted.

```sh
cmake --preset asan -B build/asan-guest-fixture -DLOGIC_TEST_GUEST_INITIALIZERS=ON
cmake --build build/asan-guest-fixture
ASAN_OPTIONS=exitcode=86:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:exitcode=86 \
    xvfb-run -a -s '-screen 0 1024x768x24' ctest --test-dir build/asan-guest-fixture
```

Without `xvfb-run` the AppKit tests connect to whatever `DISPLAY` names.
Without a display they are skipped.

## Architecture

| Component | What it does | Boundary |
|---|---|---|
| `src/loader/`, `include/logic_compat/macho/` | Intel slice selection, bounded dependency graphs, protected mappings with rollback, chained and dyld-info fixups (lazy binds applied eagerly), exports, initializer and entry-point validation, host images | Stable filesystem assumed. No shared cache, weak-bind coalescing, re-exports, environment search rules or cycles |
| `src/runtime/` | `host_images()`: the system libraries a guest sees. `run_main`: Objective-C registration and initializers dependencies first, then `LC_MAIN`. Guest home directory and process arguments for Foundation | No dyld API for guests, no threads, empty environment |
| `src/objc/` | Validation and staging of compiled Objective-C metadata; conversion into libobjc2 classes; Darwin-contract messengers | No exceptions through guest frames, no Swift |
| `src/darwin/` | `getpid`, `write` and a Darwin `errno` | Everything else of libSystem is a [short table](research/host-frameworks.md#libsystem) |
| `src/appkit/` | `NSApplicationMain`, the NIBArchive parser and loader, and Objective-C glue in `gnustep/` (compiled by clang) that contains GNUstep's daemons and state, maps key codes and implements CoreGraphics calls on GNUstep's drawing operators | Seven CoreGraphics functions; nib menus, windows and views are not created |
| `third_party/` | libobjc2, GNUstep make, base, gui and back, built offline by clang as external projects; GoogleTest, spdlog; SDL (unused) | Provenance and licences in `third_party/README.md` |

Foundation and AppKit are GNUstep's. Do not hand-write Foundation or AppKit
classes; put behavior differences in categories under `src/appkit/gnustep/`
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
  window's destruction.
* `appkit.nib-application`: a bundle with a NIBArchive main nib, outlet
  connection, principal-class selection and `Info.plist` errors.
* `objc.fixture`: a compiled ARC program covering dispatch of every Intel
  messenger form, nil receivers, ownership, Foundation collections, blocks,
  weak references and associated objects; 18 metadata corruptions rejected.
* `launch.fixture`: initializer order and arguments, exit status and the
  libSystem table for a C program with a dylib.
* `macho-inspector.dyld-info-oracle`: decoded fixups of seven freshly linked
  images against `llvm-objdump`.
* The unmodified [KeepingYouAwake Launcher](research/independent-gui-app.md)
  exits 0. It is a background helper; no unmodified application with a
  window has been run.
* Logic Pro 10.8 build 5895 has only been inspected. Its Intel main has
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
(`tests/tsan-gnustep.supp`). There is no known failing test.

## Engineering priorities

1. Create menus, windows and views from NIBArchive nibs through GNUstep's
   unarchiving, then run an independent application that shows a window.
2. Widen libSystem and CoreGraphics from what such applications import, one
   verified function at a time. Do not pass unknown symbols through to
   glibc: constants and layouts differ.
3. Unwinding and exceptions through guest frames.
4. Guest threads, then libdispatch.
5. A dyld API surface for guests (`dlopen`, `dlsym`, image callbacks), and
   loading frameworks from an application's own bundle at run time.
6. Swift runtime and SwiftUI, Metal, Core Audio and Audio Units are all
   required by Logic and all untouched.

Per-file Darling pins, notices and decisions are in
[darling-reuse.md](research/darling-reuse.md). No proprietary application
bytes are stored in the repository.
