# AGENTS.md — Logic Compatibility Layer

## 1. Mission

Build an experimental, Logic Pro 10.8-focused compatibility layer for running Intel x86_64 macOS GUI applications on an x86_64 Linux host, initially Ubuntu on AMD hardware.

The long-term goal is meaningful Logic Pro functionality and actual music production, not merely launching a process or displaying its first window. This is a substantial compatibility-engineering project. Work incrementally, test observable behavior, and document unknowns. Never assume that an Apple API is fully documented, that Linux behavior is identical to macOS, or that Logic will work because one subsystem works.

The project is being developed as a monorepo by one primary coding agent. Prefer a coherent, well-tested implementation over speculative parallel work or premature abstraction.

## 2. Development priorities

The implementation order is deliberate:

1. Mach-O inspection, loading foundations, and executable/runtime diagnostics.
2. Darwin process/runtime behavior and dynamic linking.
3. Objective-C runtime and the Foundation functionality actually required.
4. GUI/runtime compatibility: AppKit-like behavior, windows, event loop, input, text, menus, dialogs, drawing, and application lifecycle.
5. CoreGraphics and the rendering/presentation path needed by real applications.
6. Core Audio and MIDI compatibility.
7. Audio Units and plugin hosting.
8. Logic-specific compatibility fixes and end-to-end production workflows.

GUI compatibility is the first major product priority. Audio is a later milestone. Do not let audio work distract from getting macOS GUI applications to load, create windows, process events, and render usable interfaces. The initial Mach-O inspector is a foundation, not a reason to defer GUI work indefinitely.

## 3. GUI, SDL, and graphics policy

SDL 3 may be used as an initial Linux-side windowing and input/presentation backend. It may provide window creation, input events, window lifecycle, and an initial presentation surface.

**SDL is not the macOS GUI implementation and must never be used as the project's audio engine or audio backend.** Do not expose SDL-specific types or behavior through macOS-facing compatibility interfaces. Build project-owned abstractions for the behavior required by AppKit and CoreGraphics, with SDL behind the Linux platform/backend boundary. Keep that boundary replaceable.

Do not use SDL audio devices, callbacks, streams, or audio APIs, even as a temporary shortcut. Do not use SDL as the Core Audio compatibility implementation or as a real-time audio scheduler.

Do not introduce Vulkan merely because the host GPU supports it. Start with the simplest rendering and presentation path that supports the current GUI milestone. Keep interfaces sufficiently decoupled that a Vulkan backend can be introduced later if measured performance or application requirements justify it. Do not build a sophisticated graphics abstraction prematurely.

## 4. Audio policy

Audio is a separate subsystem to implement after the GUI/runtime foundation is solid. The intended Linux audio direction is:

- PipeWire native API as the primary backend.
- JACK compatibility where useful or required.
- ALSA as a possible fallback.

Core Audio-compatible interfaces must remain independent of Linux backend APIs. Audio device handling, graph management, rendering, MIDI, and Audio Unit hosting are distinct concerns; do not conflate them.

Real-time audio paths must avoid memory allocation, filesystem access, blocking operations, general-purpose async event loops, and avoidable locks. Do not put spdlog calls or other potentially blocking diagnostics in real-time callbacks. Use preallocated, bounded telemetry/ring-buffer mechanisms if real-time diagnostics become necessary.

## 5. Language, compiler, and coding style

The primary implementation language is C++23. **GCC/G++ is the compiler of record.** Use C where a C ABI or low-level interface makes it appropriate. Use Objective-C or Objective-C++ only where compatibility work genuinely requires it and the available toolchain supports it reliably. Do not introduce Zig, Rust, Swift, or another implementation language without an explicit architectural decision.

Prefer readable modern C++23: RAII, explicit ownership, strong types, clear error handling, small focused functions, narrow interfaces, and standard-library facilities where appropriate. Avoid unnecessary templates, metaprogramming, global state, and abstraction layers that make debugging harder.

Follow the repository's `.clang-format` and `.editorconfig`. The required brace style is Allman. Do not hand-format code in conflict with clang-format.

### Comments

**Do not overcomment code.** Code should be understandable primarily through names, types, structure, and interfaces.

- Do not add comments that merely restate the next statement or describe obvious control flow.
- Do not add routine comments to every function, variable, branch, or class.
- Prefer descriptive names, small functions, and clear interfaces over explanatory comment blocks.
- Add concise comments when explaining *why* a non-obvious decision exists, a subtle invariant, an ABI/platform constraint, observed undocumented behavior, or a workaround that must not be removed casually.
- Document public contracts where they are not self-evident.
- Keep comments accurate as code changes. Remove commented-out code, redundant TODOs, and conversational notes.
- Put architecture explanations and research history in `docs/`, not in large source-code comment blocks.

Do not create abstractions solely to make code appear sophisticated. Prefer the simplest design that preserves the required compatibility behavior.

## 6. Compiler warnings and build requirements

Use CMake and Ninja. Project-owned C++ targets must compile with:

- `-Wall`
- `-Wextra`
- `-Wpedantic`
- `-Werror`

Use equivalent applicable warning flags for project-owned C targets. Keep these flags enabled in development, sanitizer, and release configurations. Warnings are errors. Do not suppress warnings globally or weaken diagnostics to make a build pass. If a suppression is genuinely necessary, scope it narrowly and explain why near the build rule or code.

Apply project warning flags to project-owned targets, not indiscriminately to third-party vendored code. Keep third-party build configuration and warning policy isolated. Require C++23 without compiler extensions (`CXX_EXTENSIONS OFF`). Check the installed GCC version and actual C++23 feature support rather than assuming it.

Use separate build directories/presets for development, ASan+UBSan, TSan, release-with-debug-information, and release. The normal development profile should favor useful debugging information and reasonable compilation speed, using `-Og`, `-ggdb3`, and `-fno-omit-frame-pointer`; enable `_GLIBCXX_ASSERTIONS` where supported. Keep sanitizer profiles separate; do not combine TSan with ASan.

## 7. Build speed and iteration

Optimize iteration speed without reducing correctness, diagnostics, or test coverage.

- Use Ninja as the CMake generator.
- Use ccache as the compiler launcher when available.
- Prefer mold as the linker when available and verified to work with the installed GCC; retain a normal-linker fallback.
- Export `compile_commands.json` for clangd and tooling.
- Keep translation units reasonably sized and minimize unnecessary transitive includes and expensive templates in widely included headers.
- Do not enable LTO or unity builds in the normal development profile.
- Introduce precompiled headers only after measurements demonstrate a material benefit, and keep them limited to stable, expensive headers.
- Measure clean build, incremental build, link, and test times before optimizing. Use Ninja statistics and GCC compilation reports when useful.
- Never sacrifice warning coverage, sanitizers, or tests solely to improve build speed.

## 8. Dependencies and vendoring

Third-party dependencies are vendored directly in the repository under `third_party/`. The normal configure, build, and test workflow must not download dependencies from the network.

Do not make the build depend on FetchContent downloads, network-dependent Git submodules, package-manager downloads during CMake configuration, or runtime dependency downloads. Do not use Git submodules for required vendored source.

For every dependency, record its upstream project, exact version/tag and source revision, source URL, license, checksum where obtained from an archive, local patches, and the reason it is needed. Verify licenses before adding dependencies. Do not copy proprietary Apple frameworks, SDKs, or application binaries into the repository.

Keep the initial dependency set small. Expected dependencies include:

- SDL 3 for GUI window/input/presentation only; never audio.
- spdlog for project logging.
- GoogleTest for unit tests.
- fmt only if needed; prefer spdlog's bundled fmt initially to avoid an unnecessary separate dependency.

Do not introduce Boost wholesale. Add an individual Boost component only when a concrete requirement and measurable benefit justify it. Do not add Vulkan, a database, or a general-purpose framework speculatively.

## 9. Logging and diagnostics

Use spdlog consistently across project subsystems. Support configurable verbosity and subsystem-specific diagnostics. Use trace/debug for detailed diagnostics, info for lifecycle events, warn for recoverable unexpected behavior, and error/critical for failures.

Include useful subsystem and operation context, relevant error codes, and safe argument/result summaries. Do not log sensitive data unnecessarily. Logging is not a substitute for error handling. Avoid excessive logging in hot paths and all potentially blocking or allocating logging in future real-time audio paths.

Build a configurable compatibility API tracing facility as the project matures. It should be possible to enable tracing by subsystem/API and include thread ID, call name, relevant argument summaries, result, and failure information where practical. Keep tracing off or low-overhead by default.

## 10. Architecture and boundaries

Keep macOS-facing compatibility APIs separate from Linux implementation details. Higher-level compatibility code must not depend directly on SDL, PipeWire, JACK, ALSA, or other backend-specific APIs.

Suggested subsystem boundaries (the exact layout may evolve):

- `src/loader/`: Mach-O parsing and executable loading.
- `src/dyld/`: dynamic linking and dependency resolution.
- `src/runtime/`: process/runtime behavior.
- `src/darwin/`: Darwin compatibility interfaces.
- `src/objc/`: Objective-C runtime compatibility.
- `src/foundation/`: Foundation compatibility.
- `src/appkit/`: AppKit compatibility.
- `src/coregraphics/`: graphics and drawing compatibility.
- `src/coreaudio/`: future Core Audio compatibility.
- `src/audiounit/`: future Audio Unit support.
- `src/coremidi/`: future MIDI compatibility.
- `src/platform/`: Linux-specific platform integration.
- `src/graphics/`: project-owned rendering abstractions/backends.
- `backends/`: concrete Linux backend implementations where separation is useful.
- `tests/`: unit, integration, compatibility tests, and fixtures.
- `tools/`: inspection, tracing, and debugging utilities.
- `docs/`: architecture, research, specifications, and decisions.
- `third_party/`: vendored dependencies and license/version records.

Do not create empty speculative subsystems merely to match this list. Add directories and abstractions when there is real code to put in them.

## 11. Testing and correctness

Testing is part of implementation, not final cleanup. Use GoogleTest and CTest. Add tests for successful behavior, failure behavior, malformed input, boundaries, and subsystem interactions. Prefer deterministic tests and small fixtures.

Organize tests into fast unit, integration, compatibility, and sanitizer groups. Label tests so focused suites can run quickly during development and broader suites can run before push/release. Use AddressSanitizer and UndefinedBehaviorSanitizer during development; use ThreadSanitizer where appropriate. Use fuzz testing for parsers and other untrusted-input boundaries when practical. Use GCC coverage tools when coverage data will guide testing.

Do not claim a feature works based only on a successful compile. Do not disable, skip, or weaken tests to obtain a green build. Report exactly which tests were run and their result.

## 12. Compatibility research

For every Apple API or behavior being implemented:

1. Identify the observable behavior required by the target application.
2. Identify relevant API signatures, ABI/layout requirements, ownership rules, threading expectations, and error semantics.
3. Separate documented facts, experimentally observed behavior, and assumptions.
4. Implement the smallest useful compatible subset.
5. Add tests for the observed contract and important failure cases.
6. Record unsupported behavior, deviations, and confidence in `docs/`.

Do not invent successful behavior for unimplemented APIs. Return an appropriate error or implement a clearly documented stub that cannot be mistaken for complete support. Use legally obtained macOS and application installations for compatibility testing where available. Do not distribute proprietary Apple frameworks or application binaries.

## 13. Coding-agent workflow

Work as one primary coding agent in this monorepo. Before substantial changes, inspect this file, relevant documentation, repository state, and existing tests. Identify the smallest coherent task and state important assumptions briefly.

For each task:

1. Explain the intended change briefly.
2. Inspect relevant code and APIs before editing.
3. Implement the smallest complete behavior.
4. Add or update tests and fixtures.
5. Format changed code.
6. Build with GCC and the required warning flags.
7. Run focused tests, then broader relevant tests when appropriate.
8. Review the diff for unintended changes and overcommenting.
9. Report what changed, commands/tests run, results, and remaining limitations.

Do not rewrite working code unnecessarily, silently change public interfaces or architectural decisions, create speculative multi-agent plans, or claim tests passed unless they were actually run. Keep changes focused. Do not leave the repository in a knowingly broken state without documenting the blocker and recovery path.

## 14. Initial implementation milestone

The first milestone is a Mach-O inspection and parsing tool, not a complete executable loader. It should identify 64-bit Mach-O files, validate CPU architecture, parse headers and load commands, inspect segments and sections, list linked dynamic libraries, and detect malformed or unsupported structures. Provide useful diagnostic output and correct error handling.

Add unit tests for valid fixtures and malformed/truncated files, invalid offsets/sizes, unsupported architectures, invalid load commands, and dependency-list parsing. Run ASan+UBSan against the parser. Keep fixtures small, documented, and legally distributable.

After that foundation is reliable, progress toward executable loading/runtime support and the first real GUI compatibility milestone. Do not begin Logic-specific hacks before the underlying loader/runtime and GUI foundations can be tested independently.

## 15. Definition of done

A task is complete when the intended behavior is implemented, relevant tests exist and pass, the project builds with GCC and the required warnings, formatting is correct, and known limitations are recorded. A milestone is complete only when its acceptance tests demonstrate real behavior; a stub, placeholder, successful compile, or attractive screenshot alone is insufficient.

**Guiding principle:** Build a testable macOS compatibility layer from the bottom up. Prioritize GUI and runtime compatibility first. Keep audio independent and defer it until the GUI foundation is solid. Optimize the development loop without compromising correctness.
