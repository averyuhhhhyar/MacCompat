# Development workflow

Read [AGENTS.md](AGENTS.md) before changing the build or compatibility behavior. From a new
clone, enable the repository hooks once: `git config --local core.hooksPath .githooks`.

## Build and check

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
for a different GCC installation. Keep project targets linked to `logic_options` and
`logic_warnings`. Dependencies have their own warnings. No default LTO, PCH or unity build.

Ninja and CMake are required. ccache is detected; use `ccache --show-stats` to see hits/misses.
`ccache --clear` affects the user's entire configured cache; reserve it for a diagnosed cache
problem. For an uncached check set `CCACHE_DISABLE=1` and build in a fresh directory.
GCC uses mold if the link probe passes, otherwise its default linker.

For the optional Wayland library on a machine with the [GUI headers](docs/setup/environment.md):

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
replace GCC's warning policy. In VS Code, install the recommended extensions, select the `dev`
CMake preset and run **Build dev**, **Test dev (fast)** or **Full checks**. F5 builds the CLI and
launches GDB at entry. clangd supplies completion and libclangFormat formatting on save; the
C/C++ extension supplies the debugger. Other editors can use the same `.clang-format`,
`.editorconfig` and `.clangd`. The compilation database is `build/dev/compile_commands.json`.
`--query-driver` is a **clangd process argument**, not a `.clangd` key: use
`clangd --query-driver='/usr/bin/gcc,/usr/bin/g++'` in other editors for the preset toolchain.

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
`-DLOGIC_USE_STD_FORMAT=ON`. See [formatting and measured results](docs/research/logging-formatting.md).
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

Run `git hook run pre-commit` or `git hook run pre-push` to exercise the same checks as Git.
The commit hook autoformats staged project C/C++/Objective-C sources and headers and stages the
result. If a source is partially staged, it stops before formatting: stage or stash those
unstaged edits first. It then checks staged whitespace and builds/runs fast tests if `dev` is
configured. The push hook builds and runs every test in each configured `dev` and `asan` tree.
Both report unconfigured profiles; `scripts/check` configures them from scratch. CI runs both
profiles on GitHub-hosted Ubuntu runners.

For an exceptional emergency, Git accepts `git commit --no-verify` or `git push --no-verify`.
Record the reason and run the skipped checks before relying on the change.

Keep application binaries, frameworks, SDKs, disk images, cores and build products out of Git.
The vendored trees retain upstream formatting and notices.
