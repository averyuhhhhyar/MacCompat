# Bootstrap verification · 2026-12-05

**Initial setup result:** dev, ASan+UBSan, TSan, release-debug and release each built and passed
the original `inspector.placeholder` smoke test (1/1). The first Mach-O implementation and its
expanded verification are recorded in [the handover](../handover.md).
Host: x86_64 Ubuntu 26.04.1, GCC/G++ 15.2.0, CMake 4.2.3, Ninja 1.13.2. Other versions
and constraints are in [environment.md](environment.md). Commands below are run from the
repository root unless otherwise noted; `T` denotes a fresh scratch directory.

## AppKit incremental build checkpoint

Measurements used GCC 15.2 for project C/C++, Clang 21 for Objective-C,
CMake 4.2.3, and Ninja with four jobs. Both clean builds started from fresh
source exports and empty build directories with networking and ccache
disabled. The clean measurements are single runs, including the vendored
libraries. The edit column is the median of five rebuilds after touching
`compat/appkit/gnustep/imageio.m` with an otherwise up-to-date build.

| Build step | Before (`4d86f5c`) | After |
| --- | ---: | ---: |
| Configure | 0.53 s | 0.57 s |
| Clean full build | 37.87 s | 36.31 s |
| No-op build | <0.01 s | <0.01 s |
| ImageIO edit | 0.70 s | 0.15 s |
| AppKit Objective-C files recompiled after that edit | 8 | 1 |
| AppKit support target after touching its WebKit notes archive (one run) | 0.70 s, 8 files compiled | 0.03 s, link only |

AppKit now compiles one object per Objective-C source and reads Clang
depfiles. Touching `imageio_format.h` rebuilt only `imageio.m` among the
Objective-C files; the format unit test also rebuilt. Touching the
utility range header rebuilt only its test, four Mach-O translation
units, and the NIBArchive reader, followed by affected links.

Updating the CMake policy range initially added 55 C++ import scans
and 41 dependency collation steps to a clean build. No first-party
sources import C++ modules, so the root build disables that scan after
configuring vendored targets. The final measured build had none of
those steps. Ordinary header dependencies and `compile_commands.json`
remain active. The clean-build timings show no large change; the
repeatable improvement is in AppKit edit/rebuild cycles.

To reproduce the timing outside the sandbox, run this in a disposable
checkout with the [GUI and fixture tools](../astra-handover.md#where-to-resume)
on `PATH` and a fresh build path:

```sh
export CCACHE_DISABLE=1
build=/path/to/empty/build
cmake --preset dev -B "$build" -DLOGIC_TEST_GUEST_INITIALIZERS=ON
/usr/bin/time -f '%e s' cmake --build "$build" -j4
/usr/bin/time -f '%e s' cmake --build "$build" -j4
touch compat/appkit/gnustep/imageio.m
/usr/bin/time -f '%e s' cmake --build "$build" -j4 --verbose
```

## Compiler and editor tools

### Host compiler portability

Supported and tested here: GCC/G++ **15.2.0** and Clang/Clang++ **21.1.8**
on x86_64 Linux, both with libstdc++ 15 and `-std=c++23`. These are tested
versions, not hard-coded version cutoffs. Use the [separate build directories](../../CONTRIBUTING.md#build-and-check)
to select a matching C and C++ driver. The `dev` and sanitizer presets still
default to GCC. Project warnings apply to both compilers, including C sources.

| Facility | Contract and scope |
| --- | --- |
| `__builtin_add_overflow` | `<logic_compat/byte_range.hpp>` requires `__has_builtin(__builtin_add_overflow)`. For two `u64` inputs, both compilers store the low 64 bits and return whether the mathematical sum did not fit. Mach-O rejects carry when checking segment ends and page rounding. The dyld opcode cursor retains its separate, intentional wrapping semantics. [GCC](https://gcc.gnu.org/onlinedocs/gcc-15.2.0/gcc/Integer-Overflow-Builtins.html) · [Clang](https://clang.llvm.org/docs/LanguageExtensions.html#checked-arithmetic-builtins) |
| Extended scalar types | `types.hpp` exposes `i128`/`u128` and `f128` only when the target advertises `__SIZEOF_INT128__` or `__SIZEOF_FLOAT128__` respectively. `__extension__` is scoped to the integer aliases. Both compilers passed the size, integer range and binary128 precision checks. |
| GNU inline assembly | Only the logging benchmark uses the empty `asm volatile` with a `g` input and `memory` clobber to keep a measured operand observable. This is a compiler barrier, not a CPU fence. The x86_64 messenger's register/stack contracts stay in its `.S` file. [GCC](https://gcc.gnu.org/onlinedocs/gcc-15.2.0/gcc/Extended-Asm.html) · [Clang](https://clang.llvm.org/compatibility.html#inline-assembly) |
| GNUstep Objective-C | Descriptor and mutex `cleanup` attributes call the cleanup function with the local variable's address on scope exit ([GCC](https://gcc.gnu.org/onlinedocs/gcc-15.2.0/gcc/Common-Variable-Attributes.html), [Clang](https://clang.llvm.org/docs/AttributeReference.html#cleanup)). The NIB reader's `noreturn` error raises an exception or aborts. Clang diagnostic push/pop covers two intentional category overrides. |
| Guest and test tools | Clang still compiles GNUstep ARC/blocks and the Darwin fixtures regardless of host driver. Weak imports, constructor/section attributes, and `__builtin_os_log_format*` test the compiler's actual Mach-O metadata and argument encoding. The optional libFuzzer entry points live in test sources. |

There are no shared branch prediction, forced inlining, alignment, visibility,
assume, or unreachable macros. No measured path or ABI contract required them.
In particular, the byte decoder accepts unaligned input and malformed guest data
must continue down ordinary checked error paths.

The two x86_64 super-send lookup helpers take libobjc2's own `SEL`. Its
headers qualify the pointee differently under GCC and Clang; the messenger
passes the already-registered selector in the same register in either case.
Release trace/debug functions use standard `[[maybe_unused]]` on parameters
whose bodies compile out. The logging macros still check format strings and
do not evaluate disabled arguments.

With GNUstep enabled, TSan must be usable both by the host executable and by
build tools that load the instrumented `libobjc2`. A Clang link probe records
the shared compiler-rt library the host linker selects and uses that single
runtime, rather than loading both LLVM and GNU TSan into the same process.
GCC continues to use `libtsan`. ASan+UBSan runs used leak detection and
`UBSAN_OPTIONS=halt_on_error=1`. On this Ubuntu host, unsetting
`DEBUGINFOD_URLS` kept `llvm-symbolizer-21` from crashing on a remote debug
file lookup; local symbolization and the existing font-cache suppressions
remained active.

| Full CTest suite (Xvfb, guest fixtures enabled) | Debug | Release | ASan+UBSan | TSan |
| --- | ---: | ---: | ---: | ---: |
| GCC 15.2.0 | 43/43 | 43/43 | 43/43 | 43/43 |
| Clang 21.1.8 | 43/43 | 43/43 | 43/43 | 43/43 |

No tests skipped. Both builds generated all 20 guest `.tbd` files byte-for-byte
identically to `05a15f5`. The executables exercised both chained and legacy
fixups. The optional logging benchmark ran on both compilers; the alternate
`std::format` Release build passed both logging tests on each. The compile
commands retained `-Wall -Wextra -Wpedantic -Werror` and `-std=c++23` for C++.

The Clang TSan suite also passed 43/43 with its resource directory named
`LLVM, 21`. Before the rpath fix, configuration succeeded but both `macho-inspect`
and libobjc2 failed to link: the linker treated the part after the comma as an
input file. To reproduce with the [guest and GUI fixture tools](../../CONTRIBUTING.md#build-and-check) on `PATH`:

```sh
scratch=$(mktemp -d)
resource="$scratch/LLVM, 21"
ln -s "$(clang-21 -print-resource-dir)" "$resource"
cmake --preset tsan -B "$scratch/build" -DCMAKE_C_COMPILER=clang-21 -DCMAKE_CXX_COMPILER=clang++-21 \
    "-DCMAKE_C_FLAGS=-resource-dir=\"$resource\"" "-DCMAKE_CXX_FLAGS=-resource-dir=\"$resource\"" \
    -DLOGIC_TEST_GUEST_INITIALIZERS=ON
cmake --build "$scratch/build" -j4
readelf -d "$scratch/build/bin/macho-inspect" "$scratch/build/gnustep/lib/libobjc.so.4.6" | grep RUNPATH
xvfb-run -a ctest --test-dir "$scratch/build" --output-on-failure
```

Both `RUNPATH` entries contained the full `LLVM, 21/lib/linux` directory; with
`LD_LIBRARY_PATH` unset, `ldd` resolved the same `libclang_rt.tsan-x86_64.so` there for both.

### C++23 modernization checkpoint

The presets select GCC, not a numerical GCC version. For this pass,
`g++ -std=c++23 -dM -E -x c++` on `#include <version>` and real builds
checked GCC/libstdc++ 12.5, 13.4, and 15.2 on x86_64 Linux. All three
advertised `__cpp_lib_byteswap=202110L`, `__cpp_lib_to_underlying=202102L`
and `__cpp_lib_jthread=201911L`. GCC 15.2 ran the full suite;
12.5 and 13.4 ran the 11-test core suite and compiled the changed C++
translation units with the full GUI configuration's includes and flags.
These are observed toolchains, not a new compiler-version requirement.

| Area audited | Decision |
| --- | --- |
| Mach-O, NIBArchive, shared utilities | Decode already-checked integer fields from fixed-extent byte spans with `memcpy` and `std::byteswap`. Signed NIB fields retain their bit representation. Sort only the Mach-O CPU keys for duplicate detection; preserve slice order for reporting and selection. |
| ELF, X11, launch | Copy ELF records on access rather than treating a file buffer as a typed array. Give the X11 connection and guest autorelease pool scope-bound cleanup. The launcher deliberately keeps mapped guest code alive at process exit. |
| Foundation, providers, tools | Use projections for table lookups, `std::to_underlying` for the NIB bridge, and `std::as_bytes` for a read-only CLI buffer. Keep callback signatures, variadic argument passing, data-slot sizes, and Objective-C selectors explicit. |
| Concurrency and diagnostics | A scoped `jthread` joins the errno-isolation test before the parent reads its result. Keep the production mutexes and atomic benchmark counters: no cancellation protocol or asynchronous pipeline is needed here. Keep the checked spdlog API and its format backend selection. |

The audit found no public mutable/const overload pair that justified an
explicit object parameter. GCC 15.2 supports it; 12.5 and 13.4 did not
advertise it. No new use needed `decltype(auto)`, a callable wrapper,
coroutines, or a multidimensional view. Explicit `expected` error
propagation also works with GCC 12.5's pre-monadic implementation.
`std::print` and `std::format` were not substituted for guest ABI or log
output; the optional standard-format backend already checks its feature
level. Pure C, Objective-C, and assembly entry points retain their own
language and ABI conventions.

The full Debug, Release, ASan+UBSan (leak detection on), and TSan
suites each passed 43/43 with no skips. On GCC 15.2 the optional
standard-format Release logging checks passed 2/2. The Mach-O metadata
fuzzer ran 20,000 iterations from SDK-free chained and legacy fixup
seeds under Clang ASan+UBSan with no sanitizer finding.

The ABI comparison used `objc-fixture-test --stubs DIRECTORY` before and
after the changes: all 20 `.tbd` files were byte-identical. `nm` also
found the same 115 distinct strong external code/data names across 16
project archives before and after the pass. The guest tests cover
both chained and legacy fixups. Equality of stub names alone would not
verify calling conventions or ownership; the executable fixtures exercise
those contracts. The [style policy](../../CONTRIBUTING.md#c23-style)
applies to new and edited code without requiring a repository-wide reformat.

### Bootstrap compiler probe

```sh
T=$(mktemp -d)
cat > "$T/probe.cpp" <<'EOF'
#include <expected>
constexpr int value() { if consteval { return 23; } else { return 0; } }
static_assert(value() == 23);
int main() { return std::expected<int, int>{0}.value(); }
EOF
for cxx in g++ /usr/bin/g++; do
    "$cxx" -std=c++23 -Wall -Wextra -Wpedantic -Werror "$T/probe.cpp" -o "$T/probe" &&
        "$T/probe" || exit 1
done
ccache /usr/bin/g++ -std=c++23 -c "$T/probe.cpp" -o "$T/probe.o"
/usr/bin/g++ -fuse-ld=mold "$T/probe.o" -o "$T/probe"
"$T/probe"
readelf -p .comment "$T/probe"
```

**Pass:** both `PATH` GCC 17 experimental and Ubuntu GCC 15 compiled and ran the C++23 probe.
ccache 4.12.3 compiled the object; the resulting ELF identified mold 2.40.4.

```sh
scripts/llvm-tool clang-format --version
echo 'int main(){if(true){return 0;}return 1;}' |
    scripts/llvm-tool clang-format --style=file --assume-filename=sample.cpp
scripts/format --check
scripts/llvm-tool clang-tidy -p build/dev tools/macho-inspect/main.cpp libs/macho/tests/macho_inspector_test.cpp
clangd --query-driver='/usr/bin/g++,/usr/bin/gcc' --check=tools/macho-inspect/main.cpp
```

**Pass:** clang-format 21.1.8 output matched the following before formatting project files.
This version rejected the literal `Standard: c++23`; the checked-in style uses `Latest`.

```cpp
int main()
{
    if (true)
    {
        return 0;
    }
    return 1;
}
```

clang-tidy 21.1.8 reported no project diagnostics. clangd 21.1.8 loaded
`build/dev/compile_commands.json`, queried `/usr/bin/g++` and reported zero errors.

## Builds and execution

```sh
cmake --list-presets=all
for p in dev asan tsan release-debug release; do
    cmake --preset "$p" && cmake --build --preset "$p" && ctest --preset "$p" || exit 1
done
ctest --preset dev -L fast
scripts/check
ninja -C build/dev -t commands macho-inspect
readelf -p .comment build/dev/bin/macho-inspect
readelf -d build/asan/bin/macho-inspect
readelf -d build/tsan/bin/macho-inspect
```

Both project entries in each compilation database had `-std=c++23 -Wall -Wextra -Wpedantic
-Werror`. Ninja invoked `/usr/bin/ccache /usr/bin/g++`; the default-preset executables linked
with mold. Release-debug had `-O2 -g`, release had `-O3`, dev had `-Og -ggdb3
-fno-omit-frame-pointer` and `_GLIBCXX_ASSERTIONS`. Both sanitizer builds had `-O1 -g` and
frame pointers. The ASan executable depends on `libasan.so.8` and `libubsan.so.1`; the separate
TSan executable depends on `libtsan.so.2`. The ASan test preset uses a distinct sanitizer
exit code so a sanitizer failure cannot masquerade as the CLI's expected failure.

**Fallback pass:** `cmake --preset dev -B "$T/fallback" -DMOLD_PROGRAM:FILEPATH=OFF
-DCCACHE_PROGRAM:FILEPATH=OFF`, `cmake --build "$T/fallback" -j4`,
`ctest --test-dir "$T/fallback" --output-on-failure`: 1/1, with neither launcher nor mold in
the generated commands.

**Optional SDL build pass:**

```sh
cmake --preset dev -B build/wayland -DLOGIC_BUILD_SDL=ON
cmake --build build/wayland --target SDL3-shared -j3
grep -E 'SDL_(AUDIO_DISABLED|VIDEO_DRIVER_WAYLAND) ' \
    build/wayland/third_party/SDL/include-config-debug/build_config/SDL_build_config.h
```

Produced `libSDL3.so.0.4.22`, with `SDL_AUDIO_DISABLED` and `SDL_VIDEO_DRIVER_WAYLAND` both 1.
No application window was opened. SDL was absent from the core dev build.

**Debugger pass:** `DEBUGINFOD_URLS='' gdb -nx -q -batch -ex start -ex bt
build/dev/bin/macho-inspect` stopped in `main`. `-ex "generate-core-file $T/probe.core"` at
that breakpoint produced a core; `gdb -nx -q -batch -ex bt build/dev/bin/macho-inspect
"$T/probe.core"` resolved the frame. `strace -e trace=write build/dev/bin/macho-inspect`
showed a write to fd 2 followed by exit 1.

## Clean offline rebuild

With GoogleTest supplied by Ubuntu's `libgtest-dev` 1.17.0, a fresh core build
(`LOGIC_GNUSTEP=OFF`) passed 11/11 CTest entries with networking disabled.
The full GCC Debug, ASan+UBSan and TSan builds each passed 43/43 with no skips.
A separate `BUILD_TESTING=OFF` build succeeded with GoogleTest discovery disabled.

### Original bootstrap verification

A separate Git index exported only distributable files (no commit, previous build, local
tool binaries or disk image). The three exported vendor trees compared byte-for-byte equal
to the working copies. The build ran inside Bubblewrap with a fresh writable `/tmp`, ccache
disabled and a separate network namespace with no routes.

```sh
mkdir -p "$T/proof/source"
(
    export GIT_INDEX_FILE="$T/export-index"
    git add -A
    git diff --cached --check
    git checkout-index -a --prefix="$T/proof/source/"
)
for dep in googletest spdlog SDL; do
    diff -qr "third_party/$dep" "$T/proof/source/third_party/$dep" || exit 1
done
bwrap --unshare-net --ro-bind / / --proc /proc --dev /dev --tmpfs /tmp \
    --bind "$T/proof" /tmp/work --setenv TMPDIR /tmp --setenv CCACHE_DISABLE 1 \
    --setenv CCACHE_TEMPDIR /tmp --chdir /tmp/work/source -- sh -ec \
    'cat /proc/net/route; cmake --preset dev; cmake --build --preset dev; ctest --preset dev'
```

**Initial setup pass:** empty routing table, fresh compiler/configure checks, all 16 build steps and 1/1
smoke test passed. An earlier sandbox with read-only `/tmp` compiled successfully but GoogleTest
could not capture stderr there; the writable tmpfs above resolved that without enabling network.

## Bootstrap provenance

`sha256sum` on the archives, license inspection and `diff -qr` against the extracted releases
confirmed the [dependency records](../../third_party/README.md) and the two documented Git
metadata omissions. `git ls-files --others --ignored --exclude-standard -- third_party`
returned no missing vendored files. A temporary index was used to check/export the project.
The first commit's full staged tree passed `git diff --cached --check`.

**Host limits at initial setup:** interactive sudo unavailable, Valgrind absent, hardware perf counters denied,
rr untested. GitHub Actions was configured but not run remotely.
See [remaining system setup](remaining-system-setup.md) for optional installation commands.

## Mach-O inspector foundation · final run

The placeholder was replaced by a read-only 64-bit Intel Mach-O inspector. GCC 15.2
feature-test probe confirmed `__cpp_lib_expected == 202211L`; the parser uses
`std::expected` with project-owned bounds-checked byte decoding.

```sh
scripts/format
cmake --preset dev
cmake --build --preset dev
ctest --preset dev --output-on-failure
build/dev/bin/macho-inspector-unit-tests --gtest_brief=1
(cd build/dev/bin && ./macho-inspector-cli-smoke --gtest_brief=1)
scripts/format --check
scripts/llvm-tool clang-tidy -p build/dev \
    libs/macho/macho_inspector.cpp libs/logging/logging.cpp tools/macho-inspect/main.cpp \
    libs/macho/tests/macho_inspector_test.cpp tools/macho-inspect/tests/cli_smoke.cpp
```

**Pass:** both CTest entries passed (unit and CLI integration). GoogleTest reports
15/15 unit/platform cases and 3/3 CLI process tests. clang-format check passed.
clang-tidy completed without project-source findings; third-party header warnings
were suppressed by its header filter.

```sh
scripts/check
cmake --preset tsan && cmake --build --preset tsan && ctest --preset tsan --output-on-failure
for p in release-debug release; do
    cmake --preset "$p" && cmake --build --preset "$p" &&
        ctest --preset "$p" --output-on-failure
done
```

**Pass:** `scripts/check` passed formatting plus dev and ASan+UBSan (2/2 CTest entries in
each); TSan passed 2/2; release-debug passed 2/2; release passed 2/2.

**CMake 4.4.2:** Kitware's official x86_64 Linux tarball in `/tmp` matched the
official SHA-256 in the host inventory. A clean separate `dev` configure/build and
CTest passed 2/2 with the same GCC 15.2 and Ninja toolchain. No system install was
performed.

**Final offline export:** a fresh temporary Git index exported all tracked-as-added
project files, excluding the ignored DMG/build output. Bubblewrap isolated networking
(empty `/proc/net/route`), ccache was disabled, and a fresh `/tmp` was provided. The
clean CMake configure, all 22 build steps and CTest passed 2/2. Normal configure and
build have no network-fetch mechanism.

The valid Mach-O and universal fixtures are generated as small in-memory byte vectors.
No legally redistributable real x86_64 Mach-O fixture or macOS `otool` comparison was
available. The local 1.2 GiB disk image was not opened or used. See the
[Darling reuse assessment](../research/darling-reuse.md) and
[handover](../handover.md) for explicit behavior boundaries and next steps.

## Public GitHub handoff

With user authorization, `averyuhhhhyar/MacCompat` was created as a public
repository. The first push received HTTP 403 because the fine-grained token lacked
Contents write permission. After the token permissions were updated,
`git push -u origin main` succeeded. GitHub MCP verified the public README and all
three commits. The GitHub Actions result has not yet been checked. No token was
copied into Git or the repository configuration.
