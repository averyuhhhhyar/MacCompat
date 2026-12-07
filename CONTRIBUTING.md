# Development workflow

Read [AGENTS.md](AGENTS.md) before changing the build or compatibility behavior.
The commands below work from a fresh clone without local hooks, editor settings, or AI tooling.

## Build and check

Install `libgtest-dev` on Ubuntu for the default test-enabled build. If GoogleTest is
installed in a custom prefix, pass `-DCMAKE_PREFIX_PATH=/path/to/prefix` when configuring.

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev -L fast
scripts/format           # changed, staged and new project sources; does not stage edits
scripts/format --check   # all project sources; no edits
ctest --preset dev       # complete dev suite
scripts/check            # formatting, complete dev and ASan+UBSan builds/tests
cmake --preset tsan && cmake --build --preset tsan && ctest --preset tsan
```

`asan`, `release-debug` and `release` also work in place of `dev` in the first three commands.
Use `cmake --build --preset dev --verbose` for exact compile/link lines. Presets use the
distribution's `/usr/bin/gcc` and `/usr/bin/g++`; an experimental compiler earlier on `PATH`
won't change the build. Use an ignored `CMakeUserPresets.json` with its own binary directory
for a different compiler installation. GCC remains the compiler of record. To check the
same targets with Clang, use a separate build directory:

```sh
cmake --preset dev -B build/clang-dev -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build/clang-dev -j4
ctest --test-dir build/clang-dev --output-on-failure
```

For ASan+UBSan, configure with `--preset asan` in `build/clang-asan`, build that directory,
and run `ctest --preset asan --test-dir build/clang-asan` to use the preset's sanitizer
error settings. For either compiler, add
`-DLOGIC_TEST_GUEST_INITIALIZERS=ON` at configure time and run CTest under `xvfb-run`
to exercise the guest and GUI fixtures. The host C/C++ compiler choice does not
change the guest fixture toolchain: Clang targets Intel macOS and `ld64.lld`
links the Mach-O fixtures. Install `clang-21`, `lld-21`, `xvfb` and `xauth` on Ubuntu
in addition to the [GNUstep dependencies](third_party/README.md). Keep project targets linked to `logic_options`
and `logic_warnings`. Dependencies have their own warnings. No default LTO, PCH or unity build.

Ninja and CMake are required. ccache is detected; use `ccache --show-stats` to see hits/misses.
`ccache --clear` affects the user's entire configured cache; reserve it for a diagnosed cache
problem. For an uncached check set `CCACHE_DISABLE=1` and build in a fresh directory.
The host compiler uses mold if its link probe passes, otherwise its default linker.

For the optional SDL Wayland library, install `pkg-config`, `libwayland-dev`,
`libwayland-bin`, `libegl-dev` and `libxkbcommon-dev` on Ubuntu, then run:

```sh
cmake --preset dev -B build/wayland -DLOGIC_BUILD_SDL=ON
cmake --build build/wayland --target SDL3-shared
```

This builds a library, not a GUI application. The normal build never configures SDL.

## Tools and editor

Run clang-tidy against project translation units using GCC's compilation database:

```sh
scripts/llvm-tool clang-tidy -p build/dev \
    libs/macho/macho_inspector.cpp libs/logging/logging.cpp \
    tools/macho-inspect/main.cpp libs/macho/tests/macho_inspector_test.cpp \
    libs/logging/tests/logging_test.cpp tools/macho-inspect/tests/cli_smoke.cpp
```

Use clang-format 21 and the checked-in Allman style. Neither tidy findings nor editor diagnostics
replace GCC's warning policy. Editors can use the shared `.clang-format`,
`.editorconfig` and `.clangd` files. The compilation database is `build/dev/compile_commands.json`.
`--query-driver` is a **clangd process argument**, not a `.clangd` key: use
`clangd --query-driver='/usr/bin/gcc,/usr/bin/g++'` for the preset toolchain.

## C++23 style

- Prefer `auto name(parameters) -> Result` for new or revised C++ functions
  with a dependent or compound result (`expected`, `optional`, a span, or
  a nested type). Spell out the result in public APIs. Keep a short leading
  type where it reads naturally (`bool`, `void`, `int main`), and mirror
  foreign declarations at ABI boundaries. Match declarations to definitions;
  don't rewrite untouched functions just for syntax.
- Use `auto` when the initializer names the type, or the result is an
  iterator, lambda, or generic expression. Use `auto*` for an observed
  pointer and `const auto&` for a borrowed, nontrivial loop element.
  Name structured bindings for their roles. Spell out integer widths,
  deliberate conversions, owners, and callback signatures when deduction
  would conceal their meaning.
- Use RAII for resources; keep views (`span`, `string_view`) shorter-lived
  than their owners. Use `expected` when an error has information, `optional`
  for absence. Prefer a range algorithm with a projection over a handwritten
  search; keep explicit loops where state, byte offsets, or diagnostics matter.
- Constrain templates to the operations or representations they require.
  Reserve forwarding references and `decltype(auto)` for transparent
  forwarding. Use `constexpr` for actual constant-evaluation use cases and
  `noexcept` only when the entire path supports it. Standard C++23 facilities
  are welcome when supported by the preset compiler **and** its library.
  Allman braces and the checked-in formatter apply throughout.
- Shared compiler extensions require a documented GCC **and** Clang contract and a
  feature check for the target. Keep the builtin next to its operation; a portable
  wrapper need not emulate an unavailable builtin. Use optimization hints only with
  a measured need or an invariant that holds for every supported input.

## Intel libSystem function bindings

For a direct forward, add the **exact Mach-O name and a host function pointer** to
`approved` in `compat/runtime/libsystem_forwards.cpp`. For example, `_wcslen`
uses `std::wcslen`: both Intel ABIs pass a pointer to signed 32-bit `wchar_t` and
return a 64-bit count up to the first zero. Check the guest declaration, calling
convention, layouts, return value and side effects (including ownership, locale
and Darwin errno) before approving a name. Select the overload explicitly when
needed. Add a guest fixture that calls it in classic and chained modes.

If translation is required, register `function("_name", &adapter)` in the
`system` table in `compat/runtime/gnustep_images.cpp`, before
`append_libsystem_forwards(system)`. Explicit entries win for the same spelling;
for example, `_realloc` implements Darwin's zero-size semantics. The resulting
`/usr/lib/libSystem.B.dylib` table serves binding, guest symbol lookup and link
stub generation. Unlisted names and suffix variants get no implicit host lookup.

## Numeric types

Include [`logic_compat/types.hpp`](libs/utils/include/logic_compat/types.hpp) for the
unqualified aliases in project-owned C++ interfaces. Use `i8`–`i128` and
`u8`–`u128` for fixed-width integers, `usize` for sizes, `isize` for pointer
differences, and `iptr` or `uptr`
for integer representations of addresses. Use `void*` for opaque handles and
`const void*` for untyped read-only buffers. Use `const char*` for C strings.
Use `f32` and `f64` for binary floating point, `fext` for native extended
precision, and `f128` when the target supports binary128. The 128-bit aliases
are compiler-gated; `fext` is not an alias for binary128 or exact decimal.

Preserve exact foreign ABI types where required, particularly in external
declarations and variadic calls. Keep SIMD types in the backend that selects
their instruction set and lane layout.

## Logging format benchmarks

Benchmarks are opt-in and use a null sink (no terminal I/O):

```sh
cmake --preset dev -B build/bench-dev -DLOGIC_BUILD_BENCHMARKS=ON
cmake --build build/bench-dev --target logging-bench
build/bench-dev/bin/logging-bench 100000

cmake --preset release -B build/bench-release -DLOGIC_BUILD_BENCHMARKS=ON
cmake --build build/bench-release --target logging-bench
build/bench-release/bin/logging-bench 100000
```

Compare the std::format-backed spdlog build in its own tree by adding
`-DLOGIC_USE_STD_FORMAT=ON` at configure time. Use the same profile and iteration
count for both runs.
The allocation counter is benchmark-only and does not instrument shared-library or kernel
allocations. Never use these timings to infer real-time audio callback safety.

## Debugging

```sh
gdb --args build/dev/bin/macho-inspect
# At the GDB prompt:
start
bt
generate-core-file build/dev/inspector.core
quit

gdb build/dev/bin/macho-inspect build/dev/inspector.core
# At the GDB prompt:
thread apply all bt
```

For an actual crash use the corresponding executable and core from that build. On the setup host
`/proc/sys/kernel/core_pattern` routes crashes to Ubuntu Apport; a core need not appear in the
working directory. The GDB snapshot above also works without changing crash-handler settings.
`strace -e write build/dev/bin/macho-inspect` shows the diagnostic reaching stderr. Valgrind
is optional; use a non-sanitized dev binary if installed. Kernel-matched `perf` is present but
hardware events are restricted for this user; `rr` is not enabled on this host.

## Git checks

Run `git diff --cached --check` for whitespace and `scripts/check` for formatting, builds,
and tests. `scripts/format --staged` formats and re-stages fully staged project sources;
it refuses partially staged sources. CI builds and tests the dev and ASan presets.

Optional Git hooks, OpenCode configuration, installed agent skills, and VS Code workspace
settings are local to each developer. They are ignored at the repository root.
Older clones may still have `core.hooksPath=.githooks`. Check with
`git config --local --get core.hooksPath`. Keep that setting if you use hooks there;
if it is `.githooks` and you want to stop using it, run `git config --local --unset core.hooksPath`.

Keep application binaries, frameworks, SDKs, disk images, cores and build products out of Git.
The vendored trees retain upstream formatting and notices.
