---
name: modern-cpp-practices
description: "Use when writing, modernizing, refactoring, or reviewing C++ code for a Linux/Ubuntu project built with GCC or Clang at C++23. Make sure to use this skill whenever the user asks for C++ code, a C++ code review, C++ modernization, CMake or compiler-flag advice, or ownership, error-handling, or concurrency design in C++, or mentions C++20/C++23 features (concepts, ranges, std::expected, std::print, std::format, coroutines, modules), even if they never say 'modern C++'. Gates newer features on feature-test macros, replaces legacy anti-patterns, and recommends Ubuntu-appropriate warning, hardening, and sanitizer flags."
---

# Modern C++ practices (C++23, Linux/Ubuntu)

Guidance for writing, modernizing, and reviewing C++ on Ubuntu with GCC or Clang at `-std=c++23`.

Two rules sit above everything else here:

1. **The project's existing conventions win.** Match the surrounding code's style, error-handling model, and build setup. Modernize the code you are touching, not the whole codebase, unless asked.
2. **Preserve behavior.** A modernization that changes semantics is a bug, not an improvement.

**In MacCompat:** use the preset's `/usr/bin/g++` for probes. Keep `-Werror` on all project targets in every profile, GoogleTest/CTest for tests, spdlog for diagnostics, and vendored dependencies with offline builds. The generic alternatives below are not requests to change these decisions. Verify macro values against [WG21 feature-test recommendations](https://isocpp.org/std/standing-documents/sd-6-sg10-feature-test-recommendations), flags against the [GCC manual](https://gcc.gnu.org/onlinedocs/), and library/link support with an actual probe.

## Contract

| Field | Bound contract |
|---|---|
| Trigger | C++ code is being written, modernized, or reviewed for a Linux/Ubuntu project targeting C++23 with GCC or Clang. |
| Authority | Edit only the C++ files the user asked to change, within the scope of the task. Read-only probes (`g++ --version`, macro dumps, reading build files) are always fine. Build files, compiler flags, and CMake are changed only when asked; otherwise recommend. No VCS, credential, package-install (`apt`), deploy, publish, or system-toolchain changes unless asked. |
| Side effect | Code written or edited as requested, and/or a guidance report in chat. |
| Done | Code or report delivered; every newer feature used or recommended has been checked against the actual toolchain; assumptions are stated. |

## Inputs

1. **C++ source, diff, or task description** (required).
2. **Toolchain** (required if not inferrable): compiler and version (GCC 13, Clang 18, ...) and standard library (libstdc++ is the Ubuntu default, including for Clang).
3. **Standard level**: C++23 unless build files say otherwise.
4. **Build system and existing flags** (optional): `CMakeLists.txt`, `compile_commands.json`, CI config.

## Procedure

1. **Identify the toolchain.** Read build files (`CMakeLists.txt`, `Makefile`, `meson.build`, `compile_commands.json`, CI config) or the user's message. If a shell is available, run `g++ --version` or `clang++ --version`. If still unknown, ask once, or proceed on an explicit stated assumption (system `g++`, `-std=c++23`) and use no gated feature until it is verified. Done when: compiler, version, standard, and standard library are known or the assumption is stated.
2. **Gate newer features.** For every C++23 library or language feature you plan to use or recommend, check its feature-test macro (see "Feature availability"). A feature is available only when its macro is defined at or above the listed value. Never infer availability from `-std=` alone. Done when: every such feature is verified or marked unavailable with a fallback.
3. **Write, modernize, or review** following "Guidelines". Done when: the code follows the guidelines, or each deviation is deliberate and noted.
4. **Flags.** Recommend warning, hardening, and sanitizer flags per "Build, warnings, and hardening". Apply them only if the user asked. Done when: flags are recommended (or applied on request), with unsupported ones omitted and noted.
5. **Verify.** Confirm nothing uses a feature whose macro is absent, nothing from C++26 or a proposal, and no invented APIs. If unsure whether a header or function exists in the installed toolchain, compile a tiny test instead of guessing. If the user asked for code changes and the project has a build, run the project's own build and tests when practical. Done when: every recommendation is grounded in the identified toolchain.

## Feature availability (gate before use)

Probe the real toolchain with the flags the project uses:

```bash
echo '#include <version>' | g++ -std=c++23 -dM -E -x c++ - \
  | grep -E '__cpp_(lib_)?(format|expected|print|generator|mdspan|flat_map|flat_set|stacktrace|ranges_(to_container|zip|fold)|explicit_this_parameter|if_consteval|multidimensional_subscript|modules)\b'
```

Use `clang++` instead of `g++` for Clang. On Ubuntu, Clang uses **libstdc++ by default**, so library availability follows the installed GCC/libstdc++ version, not Clang's version. Add `-stdlib=libc++` only if the project really uses libc++.

**Baseline.** These need no gating on any compiler new enough to accept `-std=c++23`: structured bindings, `std::optional`, `std::variant`, `std::string_view`, `if constexpr`, concepts and `requires`, `std::span`, `std::jthread`, `std::source_location`, `<=>`, designated initializers, `consteval`/`constinit`, and ranges (`__cpp_lib_ranges >= 201911L`).

**Gated features** (use only if the macro is defined at or above the value):

| Feature | Macro (minimum) | Fallback if unavailable |
|---|---|---|
| `std::format` | `__cpp_lib_format` (defined; higher values add compile-time format checking and C++23 additions) | `fmt` library if the project already uses it, else streams |
| `std::expected` (with monadic ops) | `__cpp_lib_expected >= 202211L` | exceptions, or the project's existing result type |
| `std::print` / `std::println` | `__cpp_lib_print >= 202207L` | `std::format` + `std::cout`, or `fmt::print` |
| `std::generator` | `__cpp_lib_generator >= 202207L` | ranges views or a callback |
| `std::mdspan` | `__cpp_lib_mdspan >= 202207L` | `std::span` with manual indexing |
| `std::flat_map` / `std::flat_set` | `__cpp_lib_flat_map` / `__cpp_lib_flat_set >= 202207L` | `std::map`, or a sorted `std::vector` |
| `std::stacktrace` | `__cpp_lib_stacktrace >= 202011L` | omit; see link-flag note below |
| `std::ranges::to` | `__cpp_lib_ranges_to_container >= 202202L` | manual container construction |
| `std::views::zip` | `__cpp_lib_ranges_zip >= 202110L` | index loop |
| `std::ranges::fold_left` | `__cpp_lib_ranges_fold >= 202207L` | `std::accumulate` |
| Deducing `this` | `__cpp_explicit_this_parameter >= 202110L` | const/non-const overloads, or CRTP |
| `if consteval` | `__cpp_if_consteval >= 202106L` | `std::is_constant_evaluated()` |
| Multidimensional `operator[]` | `__cpp_multidimensional_subscript >= 202110L` | `operator()` |
| `std::to_underlying`, `std::unreachable`, `std::move_only_function` | `__cpp_lib_to_underlying >= 202102L`, `__cpp_lib_unreachable >= 202202L`, `__cpp_lib_move_only_function >= 202110L` | `static_cast`, `__builtin_unreachable()`, `std::function` |
| Modules | `__cpp_modules` defined (do not insist on an exact value) | headers |

Notes:
- **Modules:** recommend only if the project already uses them and the build supports them (CMake 3.28+ with Ninja, and a new enough GCC or Clang). `import std;` is still experimental in CMake; avoid it unless the project already relies on it. The real test is a successful module build with the project's build system.
- **`std::stacktrace` on Ubuntu** needs an extra link flag: `-lstdc++exp` (GCC 14+) or `-lstdc++_libbacktrace` (GCC 12 and 13).
- **C++26 features and proposals** (contracts, reflection, `std::inplace_vector`, pattern matching) are out of scope for a C++23 project. Do not recommend them as production code.

## Guidelines

### Style and structure
- Small, focused functions; single responsibility; composition over inheritance; meaningful names.
- Naming: **match the existing code first.** If there is no convention, default to PascalCase types, camelCase functions and variables, snake_case namespaces, `m_` prefix or trailing underscore for members (pick one per project), SCREAMING_SNAKE_CASE for macros and constants.
- Prefer `constexpr` / `inline constexpr` over `#define`. Any unavoidable macro gets a project prefix.
- Keep the project's existing include-guard style. `#pragma once` is supported by GCC and Clang; do not churn it.
- `inline` is an ODR tool (header-defined functions and variables), not an optimization hint. Let the optimizer decide about inlining.

### Ownership and resource management
- RAII for every resource. Prefer value semantics, stack allocation, and standard containers over raw arrays.
- `std::unique_ptr` by default; `std::shared_ptr` only when ownership is genuinely shared; `std::weak_ptr` to break cycles. Create with `std::make_unique` / `std::make_shared`.
- Raw pointers and references are fine as **non-owning** observers. No owning `new`/`delete` in application code (placement new and custom allocators in low-level code are acceptable).
- Scope guards: write a small RAII class, or use `std::experimental::scope_exit` / `scope_fail` / `scope_success` / `unique_resource` from `<experimental/scope>` only if `__has_include(<experimental/scope>)` is true. These are Library Fundamentals TS facilities, not portable standard C++.
- Move semantics: use `std::move` only where it matters. Never `return std::move(local)` (it blocks copy elision). Use `std::forward` with forwarding references.
- Parameters: by value for small trivially copyable types and for sink parameters (then move); `const&` for large read-only objects; `std::string_view` / `std::span` for non-owning input.
- `std::string_view` and `std::span` are non-owning: never return one that refers to a local or temporary, never store one past its owner's lifetime, and do not pass a `string_view` to a C API that needs a null terminator.

### Error handling
- Follow the project's model. If it builds with `-fno-exceptions`, use `std::expected` or error codes.
- Default policy when free to choose:
  - Exceptions for exceptional failures: constructors that cannot establish their invariant, resource exhaustion, programming-contract violations.
  - `std::expected<T, E>` (gated) for anticipated, routine failures that the caller must handle, such as parsing, lookups, and I/O. Use `and_then`, `transform`, `or_else`, `transform_error` to chain.
  - `std::optional` when the only outcome is "absent", not "failed".
- Custom exception types derive from `std::exception`. Throw by value, catch by `const&`.
- `noexcept` on move constructors, move assignment, `swap`, and functions that truly cannot throw. Do not mark a function `noexcept` if it can reach throwing code, since that becomes `std::terminate`.
- Never let exceptions cross a C ABI, a callback into C code, or a thread entry point. Catch at those boundaries.
- Mark functions returning errors, `std::expected`, or resource handles `[[nodiscard]]`.
- Provide the strong exception guarantee where it is cheap (copy-and-swap, commit-or-rollback).

### Types and interfaces
- `enum class`; `nullptr`; `using` aliases; `explicit` on single-argument constructors; `override`/`final`; virtual destructors on polymorphic bases; rule of zero (else rule of five).
- Casts: `static_cast`; `std::bit_cast` for type punning; `dynamic_cast` sparingly; `reinterpret_cast` only at ABI or OS boundaries, with a comment. No C-style casts.
- `const` and `constexpr` liberally; `consteval` for must-be-compile-time functions.
- Concepts and `requires` instead of SFINAE; give constraints names and put them at API boundaries.
- `operator<=>` defaulted where memberwise comparison is wanted. Designated initializers must follow declaration order.
- `std::array` over C arrays; `std::string` over `char*`; `std::span` for array views.

### Containers, ranges, strings
- `std::vector` is the default container; `reserve` when the size is known; `emplace_back` where it avoids a copy.
- Prefer `std::ranges` algorithms and views for readability. Views are non-owning: never keep a view over a temporary, and materialize with `std::ranges::to` (gated) when the result must outlive its source. Do not build long view pipelines in hot paths without profiling.
- Bounds safety: build with `-D_GLIBCXX_ASSERTIONS` (see hardening) so `operator[]` is checked cheaply. Use `.at()` only where throwing on bad input is the intended behavior.
- `std::format` / `std::print` (gated) for new formatted output.

### Concurrency
- `std::jthread` (with `std::stop_token`) over `std::thread`. Never `detach()`.
- `std::scoped_lock` for one or several mutexes; `std::unique_lock` with condition variables. Always wait on a condition variable with a predicate.
- `std::atomic` for simple shared state, default `memory_order_seq_cst` unless a weaker order is justified in a comment. Never `volatile` for synchronization.
- `std::latch`, `std::barrier`, and `std::counting_semaphore` for coordination.
- `std::async`: pass `std::launch::async` explicitly and keep the returned future (its destructor blocks). For anything long-lived, prefer `std::jthread` or a thread pool.
- Coroutines only when there is a clear need (generators, async frameworks). Beware of dangling references: coroutine parameters taken by reference and lambda captures in coroutines can outlive their referents. Prefer `std::generator` (gated) or an established library over hand-rolled promise types.
- Test threaded code under ThreadSanitizer in its own build.

### Performance
- Profile before optimizing (`perf`, Google Benchmark, `valgrind --tool=callgrind`). Prefer better algorithms and data layout over micro-tweaks.
- Avoid unnecessary copies and heap allocations; avoid `std::shared_ptr` and `std::function` in hot paths (templates, or `std::move_only_function` when gated, are lighter).
- Use `constexpr` / `consteval` to move work to compile time.

### Anti-patterns and replacements

| Avoid | Use instead |
|---|---|
| Owning raw `new` / `delete` | `std::make_unique`, `std::make_shared`, containers, RAII wrappers |
| C-style casts | `static_cast`; `std::bit_cast` for punning |
| `NULL` / `0` as a null pointer | `nullptr` |
| Unscoped `enum` | `enum class` (`std::to_underlying` for the integer value, gated) |
| `typedef` | `using` |
| `std::enable_if` / SFINAE | concepts and `requires`; `if constexpr` for in-body branching |
| `std::bind` | lambdas |
| `throw()` / dynamic exception specifications | `noexcept` (removed from the language in C++20) |
| `std::auto_ptr`, `std::bind1st/2nd`, `std::unary_function`, `std::random_shuffle` | removed in C++17: `std::unique_ptr`, lambdas, plain callables, `std::shuffle` |
| Manual cleanup in destructors, `goto cleanup` | RAII types or a scope guard |
| `volatile` for thread synchronization | `std::atomic` (`volatile` is still correct for memory-mapped I/O) |
| Implicit `[=]` capturing `this` (deprecated in C++20) | `[=, this]` or `[*this]`; explicit captures for lambdas that outlive the scope |
| Manual `mutex.lock()` / `unlock()` | `std::scoped_lock` |
| `std::thread` with `detach()` | `std::jthread` |
| `memcpy` / `union` type punning | `std::bit_cast` |
| C arrays, `char*` strings | `std::array`, `std::vector`, `std::string`, `std::string_view`, `std::span` |
| `rand()` | `<random>` |
| `std::endl` | `'\n'` (`std::endl` flushes the stream) |
| Output parameters | return a struct, `std::optional`, or `std::expected` |

**Leave alone** (not anti-patterns): `#pragma once`, non-owning raw pointers and references, `[&]` in short lambdas used within the same scope, `volatile` for memory-mapped I/O, and `.at()` where throwing is the intended behavior. If an anti-pattern has no drop-in replacement, say why and give the closest safe alternative or a refactor path.

## Build, warnings, and hardening (Ubuntu)

Recommend these; apply them only if the user asked. Verify each flag compiles on the project's compiler and architecture, and omit (and note) any that do not.

### CMake
Request C++23 per target without compiler extensions (C++23 needs CMake 3.20 or newer; keep the project's existing minimum otherwise):

```cmake
target_compile_features(app PUBLIC cxx_std_23)
set_target_properties(app PROPERTIES CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # for clang-tidy and editors
```

### Warnings
```
-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
-Wold-style-cast -Woverloaded-virtual -Wnon-virtual-dtor -Wcast-align
```
- Use `-Werror` in CI with a **pinned compiler version**; new compiler releases add warnings and can break an unpinned `-Werror` build. Do not ship `-Werror` in build files that others build with different compilers.
- On existing code, `-Wconversion -Wsign-conversion` can be very noisy. Enable them for new code or incrementally.
- Include third-party headers as system headers (`-isystem`, or CMake `SYSTEM` / imported targets) so their warnings do not drown yours.

### Hardening (release builds)
```
Compile: -O2 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 -D_GLIBCXX_ASSERTIONS
         -fstack-protector-strong -fstack-clash-protection -fcf-protection=full -fPIE
Link:    -pie -Wl,-z,relro,-z,now,-z,noexecstack
```
- Ubuntu's toolchain already enables many of these by default (PIE, stack protector, fortify, stack-clash protection, CET on x86, relro). Setting them explicitly is harmless and keeps the build portable to other distributions and CI images.
- `_FORTIFY_SOURCE` only has effect at `-O1` or higher. Level 3 is used where the compiler and glibc support it; glibc falls back to level 2 otherwise.
- `-fcf-protection=full` is x86 only. On aarch64 use `-mbranch-protection=standard` instead.
- `-D_GLIBCXX_ASSERTIONS` adds cheap bounds and precondition checks to libstdc++ containers and is ABI compatible. Do not use `-D_GLIBCXX_DEBUG` unless the whole program and all its libraries are built with it.
- Shared libraries use `-fPIC`. Clang-only forward-edge CFI (`-fsanitize=cfi`) additionally needs `-flto -fvisibility=hidden`.

### Sanitizers (debug and test builds only, never production)
```
ASan + UBSan: -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g -O1
TSan:         -fsanitize=thread -g -O1      (separate build; cannot be combined with ASan)
```
Build sanitizer configurations separately from hardened release builds.

### Static analysis and formatting
- `clang-tidy` driven by `compile_commands.json` (`bugprone-*`, `performance-*`, `modernize-*`, selected `cppcoreguidelines-*`), `cppcheck`, and `clang-format`.
- Review `modernize-*` auto-fixes before applying them; do not bulk-apply.

## Testing, dependencies, documentation
- Tests: Google Test or Catch2 (Google Mock for mocking), run through `ctest`. Cover edge cases and error paths. Run ASan+UBSan and TSan configurations in CI on Ubuntu with a pinned compiler. Fuzz parsers and decoders with libFuzzer (`-fsanitize=fuzzer,address`, Clang) when relevant.
- Dependencies: system libraries from Ubuntu packages; others through vcpkg, Conan, or CMake `FetchContent` pinned to an exact version or hash. No unpinned dependencies.
- Documentation: Doxygen-style comments on public APIs, including ownership and lifetime of pointers and views, thread-safety, and the error contract (what throws or what `std::expected` carries). Comments explain why, not what. Keep them in sync with the code.

## Failure and recovery

| Failure class | Behavior |
|---|---|
| Compiler or standard cannot be determined | Ask once, or proceed on a stated assumption (system `g++`, `-std=c++23`) and use only baseline features until verified. Never guess about gated features. |
| Feature-test macro absent or below threshold | Mark the feature unavailable for this toolchain; use the listed fallback or the closest available alternative. |
| Hardening or warning flag unsupported | Omit it, note which compiler or architecture rejects it, and recommend the subset that compiles cleanly. |
| Code uses a non-standard or not-yet-standard feature | Report its status and any compiler extension; do not present it as portable. |
| No shell, so macros cannot be probed | State which features are unverified and rely only on the project's build configuration. |

No partial result is claimed complete. If a step could not finish, say which steps succeeded and which are blocked.

## Output

**When writing code:** the code, plus one or two lines stating the toolchain assumption and any gated features relied on.

**When reviewing or modernizing:** a structured report containing
1. **Findings** by priority (correctness and safety first, then modernization, then style): location, issue, and the concrete replacement. Recommendations for the user to apply unless they asked for the edit.
2. **Applicable modern idioms**: the C++20/C++23 features available on this toolchain, each with its macro and required value.
3. **Flags**: recommended warning, hardening, and sanitizer flags, noting any unsupported ones.
4. **Unavailable features**: features gated off by an absent or insufficient macro, with fallbacks.
