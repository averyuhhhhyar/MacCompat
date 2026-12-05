# Foundation engineering handover · 2026-12-05

For the current integrated runtime, launcher, verification and remaining
ABI work, see the [Astra engineering handover](astra-handover.md).

This handover is for GPT-6.2 Sol and the next implementation phase. Read
[`AGENTS.md`](../AGENTS.md) first; its priorities and code/build contracts remain
authoritative. This change starts useful file inspection, **not** executable
loading or macOS compatibility behavior.

## Working functionality

- `logic_macho` reads a file into owned bytes, identifies little-endian 64-bit
  Mach-O and big-endian 32/64-bit universal containers, validates table/slice
  arithmetic, extents, alignment, overlap, CPU/subtype consistency, and selects
  Intel x86_64 (preferring generic x86_64 over x86_64h in a fat file).
- Parses the 64-bit x86_64 header, bounded/aligned load commands, 64-bit
  segments/sections, dylib load paths, `LC_SYMTAB`/64-bit nlist names,
  `LC_BUILD_VERSION`, legacy minimum macOS version, `LC_MAIN`, code-signature
  blob extent, and reports unknown required load command IDs. It validates
  relocations, section contents, symbol indices/string termination and
  signature extents. Code signatures are **not authenticated**.
- CLI `build/dev/bin/macho-inspect FILE` reports host platform, architecture,
  file type, universal slices, segment/section ranges, linked dylibs, deployment
  metadata, entry point, symbols count and code-signature metadata.
  `--symbols` collects/displays up to 1000 symbol names; `--help` prints usage.
  Invalid input returns failure and a diagnostic. Nothing is executed.
- Compile-time platform detection reports the build host OS/architecture.
- `logic_logging` configures the spdlog default logger on stderr and supports
  `LOGIC_COMPAT_LOG_LEVEL` (`trace`, `debug`, `info`, `warn`, `error`, `critical`,
  `off`); the default is `info`. Use `logic_compat::log_info("opened {}", path)`
  and the corresponding `log_trace/debug/warn/error/critical` functions for
  compile-time-checked literals. Use `LOGIC_COMPAT_TRACE/DEBUG` when disabled
  calls must not evaluate their arguments. Runtime-provided format strings must
  go through the explicitly named `log_runtime(level, format, args...)`.
  Sol should not need to include or call spdlog directly.
- GPL-3.0-or-later is in the root [`LICENSE`](../LICENSE). Existing vendor
  licenses and exact pins remain in [`third_party/README.md`](../third_party/README.md).
- Setup also provides GCC/CMake/Ninja presets, ccache/mold detection, warnings as
  errors, CTest, compile commands, formatter, hooks, CI and nine OpenCode
  engineering skills.

## Layout and architecture

- Public parser model/API: `libs/macho/include/logic_compat/macho/inspector.hpp`.
- Host detector: `platform/host/include/logic_compat/platform.hpp`.
- Project logging setup: `libs/logging/include/logic_compat/logging.hpp`,
  `libs/logging/logging.cpp`.
- Logging formatter choice, guarantees, measurements, and real-time restrictions:
  [`docs/research/logging-formatting.md`](research/logging-formatting.md).
- Byte-level parser and file reader: `libs/macho/macho_inspector.cpp`.
- CLI/report: `tools/macho-inspect/main.cpp`.
- Synthetic fixture builder and unit/boundary tests:
  `libs/macho/tests/macho_inspector_test.cpp`.
- CLI help, valid-image and stderr-error tests: `tools/macho-inspect/tests/cli_smoke.cpp`.
- `std::expected<Inspection, ParseError>` separates expected malformed/unsupported
  inputs and file errors from a report. On current GCC/libstdc++, the
  `__cpp_lib_expected` probe returned `202211L`.
- Parser uses project-owned byte readers, not packed host structs, so guest
  layout, host endianness and unaligned fat-table offsets don't become C++ UB.
- `--symbols` is opt-in and bounded to prevent an enormous stdout dump. Parsing
  still validates every nlist/string name, including symbols not collected.
- Full Darling investigation: [`docs/research/darling-reuse.md`](research/darling-reuse.md).
  Darling's mmap loader is the wrong abstraction; its GPL-3-or-later universal
  slice utility depends on private dyld types, Apple headers and Clang blocks.
  The source/test were inspected; no upstream code was copied.

## Files changed for the inspector phase

Paths in this list refer to the historical inspector checkpoint.

- Modified: `CMakeLists.txt`, `.clang-format`, `.clang-tidy`, `README.md`,
  `docs/setup/environment.md`, `docs/setup/verification.md`.
- Added: `LICENSE`, `include/logic_compat/platform.hpp`,
  `include/logic_compat/logging.hpp`, `src/logging/logging.cpp`,
  `include/logic_compat/macho/inspector.hpp`,
  `src/loader/macho_inspector.cpp`,
  `tests/unit/macho_inspector_test.cpp`,
  `tests/integration/cli_smoke.cpp`,
  `docs/research/darling-reuse.md`, `docs/handover.md`.
- Removed: the obsolete `tests/unit/inspector_smoke.cpp` placeholder test, replaced
  by parser tests and an end-to-end CLI smoke test.
- The local DMG is untouched and ignored. `AGENTS.md` has been restored to its original
  recorded hash.
- The setup and MCP/skill files were already untracked from the previous setup
  task; no secret literals are embedded. Git identity is configured globally as
  `ave <68245869+averyuhhhhyar@users.noreply.github.com>`.
- Local root commit: `8d02e15` (`Build Mach-O inspection foundation`).
  `origin` is `https://github.com/averyuhhhhyar/MacCompat.git`; GitHub repo creation
  succeeded and it is public. The push was rejected because the fine-grained token
  lacks `Contents: write`; the public repo is currently empty. GitHub MCP remains
  read-only. See the publish blocker below.

## Build and test

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev --output-on-failure

cmake --preset asan
cmake --build --preset asan
ctest --preset asan --output-on-failure

cmake --preset tsan
cmake --build --preset tsan
ctest --preset tsan --output-on-failure

scripts/format --check
scripts/check
```

The logging format checks are in `logging.compile-time-format-check`; they verify
that wrong argument types and invalid specifiers fail compilation, including
through the Release-disabled debug macro. `logging.unit` covers checked and
runtime formats and debug-macro argument evaluation. The opt-in benchmark
instructions and measured Debug/Release results are in the logging research note.
Ordinary logging and formatting must not be used in future real-time audio
callbacks.

Each preset remains a separate Ninja build using `/usr/bin/g++` (GCC 15.2).
GCC C++23 `std::expected` was compiled against the feature macro. Run
`build/dev/bin/macho-inspect --help`, then pass a lawfully obtained Intel macOS
Mach-O file. Add `--symbols` only when a symbol listing is needed.

Tests added: 14 parser unit cases, 1 platform unit case, and 3 CLI process tests. The
final dev, ASan+UBSan, TSan, release-debug and release runs each passed **2/2 CTest
tests**. The unit executable ran **15/15 GoogleTests**, and the CLI smoke executable
ran **3/3**. `scripts/check`, formatting check, clang-tidy, and both configured Git
hooks also passed. A fresh exported checkout built and passed CTest with the network
namespace isolated and ccache disabled. Kitware CMake 4.4.2 also configured, built
and passed CTest in a separate `/tmp` tree; installed `/usr/bin/cmake` remains 4.2.3.

## Known limits and technical debt

- The [loader baseline](research/loader-baseline.md) supersedes the initial
  synthetic-only baseline. An SDK-free linked fixture and three images from
  the user-supplied Logic DMG were compared with LLVM's Mach-O reader. Unit
  fixtures remain redistributable; the Logic files remain outside the repo.
- Little-endian 64-bit Intel x86_64 and x86_64h thin slices are accepted. 32-bit,
  big-endian and non-Intel slices are not parsed. Universal container entries for
  other CPU types are listed/validated structurally but only the Intel slice is
  inspected.
- The CLI reports chained-fixup and exports-trie extents; library APIs decode
  supported chained fixups and export terminals. No dynamic bind opcodes, relocation listing,
  disassembly, fat nested containers, code-signature verification or byte-swapped
  universal support. Relocation ranges are bounds-checked only.
- The whole file is read into RAM. There is no configurable size ceiling other
  than container/host vector and stream limits; very large files can exhaust RAM.
- Unknown non-required load commands are skipped by size. Unknown required
  commands are reported, not interpreted; this is inspection, not a dyld validator.
- Strict 8-byte command alignment and exact `sizeofcmds` consumption should be
  checked against real supported binaries before relaxing or expanding policy.
- The [segment mapper](research/loader-baseline.md#segment-mapping) prepares
  owned, protected raw images or applies the supported chained rebases on
  import-free images. The [explicit binder](research/loader-baseline.md#explicit-provider-binding)
  applies direct imports for one mapped provider. Neither transfers control.
  `inspect_chained_fixups` decodes imports and bind sites without resolving them.
  `lookup_export` reads modern export tries, including re-export and resolver
  metadata. It does not yet follow the dependency graph.
  [`discover_dependencies`](research/loader-baseline.md#dependency-discovery)
  follows bounded `@loader_path` and `@rpath` edges.
  [`bind_graph`](research/loader-baseline.md#graph-binding) snapshots and
  stages the supported graph, applies direct imports by ordinal, and owns
  all mappings. Its [initializer plan](research/loader-baseline.md#initializer-discovery)
  reports validated targets in dependency-first order. An opt-in
  [fixture test](research/loader-baseline.md#fixture-initializer-execution)
  invokes the SDK-free graph constructors and
  [executable entry point](research/loader-baseline.md#fixture-lc_main-execution)
  in test children. The library has no general execution entry point.
  [`logic_darwin`](research/loader-baseline.md#host-backed-darwin-getpid-fixture)
  supplies a signed 32-bit host-backed `getpid` adapter. The opt-in test binds
  it through a single project-owned Mach-O fixture dylib.
  The [write fixture](research/loader-baseline.md#host-backed-darwin-write-fixture)
  also exercises `write`, thread-local Darwin errno and Linux-to-Darwin error
  translation through explicitly supplied callbacks.
  The [Objective-C fixture](research/loader-baseline.md#objective-c-fixture-dispatch)
  registers a root class and selector, dispatches a word-returning instance
  method, and verifies that unsupported signatures and missing methods fail.
  [Static registration](research/loader-baseline.md#compiler-emitted-objective-c-metadata)
  also validates one compiler-emitted root class, interns its selector
  references, and dispatches compiler-generated instance and class messages
  through separate method tables. A local ivar-free subclass exercises an
  override and a superclass lookup.
  The [CoreFoundation fixture](research/loader-baseline.md#corefoundation-string-fixture)
  creates, measures, and releases owned UTF-8 strings through three bound
  imports. It does not provide Foundation or a general CF runtime.
  The [run-loop fixture](research/loader-baseline.md#corefoundation-run-loop-source-fixture)
  delivers one signaled source callback and stops from that callback.
  The optional [window fixture](research/loader-baseline.md#intel-window-lifecycle-fixture)
  opens a Linux-backed window from a compiler-generated Mach-O Objective-C
  method, repaints after a server-delivered Space key, verifies both software
  frames by X11 readback, and confirms `DestroyNotify` after native close.
  A separate [NSWindow lifecycle fixture](research/loader-baseline.md#nswindow-show-and-close)
  sends `orderFront:`, `isVisible`, and `close` to a host-owned receiver.
  The [guest construction fixture](research/loader-baseline.md#guest-nswindow-construction)
  allocates and initializes its own receiver; X11 verifies its requested dimensions.
  The [application loop fixture](research/loader-baseline.md#guest-nsapplication-close-dispatch)
  runs `NSApplication` and verifies that a guest delegate can veto or accept native close.
  It also [routes Space to the first responder](research/loader-baseline.md#appkit-first-responder-repaint)
  and verifies the resulting guest repaint through X11 readback.
  The [content-view fixture](research/loader-baseline.md#content-view-redraw)
  verifies deferred `drawRect:` calls after invalidation.
  The [CoreGraphics repaint](research/loader-baseline.md#scoped-graphics-context-and-coregraphics-repaint)
  uses opaque rectangle fills inside a callback-scoped context.
  The [separately linked GUI app](research/loader-baseline.md#separately-linked-intel-gui-application)
  binds standard framework install names and runs with an out-of-process X11 observer.
  [`macho-run`](research/loader-baseline.md#standalone-launcher) now owns this startup path;
  the executable and compatibility root are separate CLI inputs.
  See [DEFECTS.md](../DEFECTS.md) for current limitations and unverified areas.
- The synthetic test builder is purposely local to tests; don't promote it into
  a production serializer without a requirement.

## Next implementation steps

1. Obtain a legally sourced, redistributable small Intel x86_64 Mach-O fixture;
   compare command/segment/symbol output with `otool -l` on macOS or a pinned
   upstream reader. Record OS/tool provenance and expected offsets.
2. Compare a real fixture against an independent Mach-O reader; consider fuzzing
   the byte parser after that differential check and the deterministic boundary
   suite are stable.
3. Decide whether the next small milestone is Mach-O reporting features
   (UUID, dylib versions, old platform commands, more sections) or the minimal
   loading/runtime skeleton. Keep real window lifecycle/event processing ahead
   of audio per `AGENTS.md`.
4. When a need overlaps Darling, pin and inspect its implementation/tests first.
   Don't port `macho_best_slice` policy based on macOS 26 observations to the
   Logic 10.8 compatibility target without target-specific evidence.
5. Check the GitHub Actions workflow result after the latest push. Then obtain a
   legally redistributable real Mach-O fixture before differential parser work.

## Public repository

The user authorized a public GitHub repository. `https://github.com/averyuhhhhyar/MacCompat`
was created without an auto-initialized README. The first push was rejected with
HTTP 403 because the fine-grained token lacked **Contents: write**. After the user
updated token permissions, `git push -u origin main` succeeded; the repository
contains all three local commits. The GitHub MCP integration remains read-only,
and no token was committed or included in the remote tree. GitHub MCP confirmed the
public README and the remote commit history. The Actions workflow status still needs
checking.
