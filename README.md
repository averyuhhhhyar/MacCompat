# Logic Compatibility Layer

An experimental x86_64 Linux project targeting Logic Pro 10.8. `macho-inspect` inspects
little-endian 64-bit Intel Mach-O files and universal binaries without executing them.
`macho-run EXECUTABLE [ARG ...]` loads an Intel macOS executable and runs it on
[host-implemented system libraries](docs/research/host-frameworks.md): Objective-C, Foundation
and AppKit come from the vendored GNUstep libraries and need an X11 display. It runs
compiled AppKit fixtures, an [Intel build of GNUstep Calculator](docs/research/independent-gui-app.md#gnustep-calculator-reference),
and the unmodified KeepingYouAwake login helper; see the
[defect ledger](DEFECTS.md). Logic Pro has not been started. The project is licensed under GPL-3.0-or-later;
vendored components retain their upstream licenses.

## Start developing

See the [monorepo architecture](docs/architecture.md) for module targets,
include boundaries, and independent builds.

Use GCC/G++ with C++23 support, CMake 4.x (4.4.2 is the project standard), and Ninja.
Clang is also supported for host C/C++; see the [Clang build instructions](CONTRIBUTING.md#build-and-check).
On the verified Ubuntu host:

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev -L fast
build/dev/bin/macho-inspect
```

Pass `--symbols` to list up to 1000 symbols.

For a fresh Ubuntu 26.04 installation, the core build and formatting tools are available with
`sudo apt-get install git gcc g++ cmake ninja-build python3 clang-format-21 libgtest-dev libssl-dev`.
GoogleTest is needed only for tests; configure with `-DBUILD_TESTING=OFF` to build without it.
ccache and mold are optional. spdlog is vendored. The GNUstep libraries are
built by clang and need the development packages listed in the
[dependency record](third_party/README.md); `-DLOGIC_GNUSTEP=OFF` builds the inspector
and core libraries without configuring the guest runtime.

Use `scripts/format` for changed project sources and `scripts/check` for a formatting check
and the full dev and ASan+UBSan builds/tests. `gdb --args build/dev/bin/macho-inspect` starts
a debugger. See [Contributing](CONTRIBUTING.md) for all profiles, core dumps, static
analysis, cache controls and editor setup.

CLI logging defaults to `info` on stderr. Set `LOGIC_COMPAT_LOG_LEVEL` to `trace`, `debug`,
`info`, `warn`, `error`, `critical` or `off` to change runtime verbosity. Release and
RelWithDebInfo builds compile out trace/debug macro calls, so runtime settings cannot restore
them; Debug builds retain those calls.

The typed project logging API validates literal format strings at compile time using bundled
fmt. `-DLOGIC_BUILD_BENCHMARKS=ON` enables the separate formatting benchmark; see
[`docs/research/logging-formatting.md`](docs/research/logging-formatting.md).

| Preset | Purpose |
| --- | --- |
| `dev` | GCC `-Og -ggdb3`, frame pointers, libstdc++ assertions |
| `asan` | AddressSanitizer and UndefinedBehaviorSanitizer, `-O1 -g` |
| `tsan` | ThreadSanitizer in its own `-O1 -g` build |
| `release-debug` | Optimized with symbols, `-O2 -g` |
| `release` | Optimized release, `-O3` on this host |

All five have matching configure/build/test presets, `build/<preset>/bin` output and project
warnings as errors. Once the [host dependencies](third_party/README.md) are installed,
configure, build and test work offline. Tests that run guest programs need
`-DLOGIC_TEST_GUEST_INITIALIZERS=ON`, `clang-21` and `ld64.lld-21`; those that open windows
should be run under `xvfb-run`.

### Try Hello App on your desktop

The [Objective-C sample](tests/fixtures/hello-app/main.m) builds as an Intel
Mach-O executable on Linux without an Apple SDK. From a GUI-enabled checkout
with the fixture tools on `PATH`:

```sh
cmake --preset dev -DLOGIC_TEST_GUEST_INITIALIZERS=ON
cmake --build --preset dev
mkdir -p build/hello-app/stubs
build/dev/bin/objc-fixture-test --stubs build/hello-app/stubs
sh tests/fixtures/hello-app/build.sh build/hello-app/HelloApp build/hello-app/stubs \
    clang-21 ld64.lld-21 -fixup_chains
LOGIC_COMPAT_HOME="$PWD/build/hello-app/home" build/dev/bin/macho-run build/hello-app/HelloApp
```

Click **Say Hello**, then **OK** in the “Hello, World!” alert. Closing the main
window exits the guest. `ctest --test-dir build/dev -R '^appkit\.hello-app$' -V`
uses `xvfb-run` to isolate automated pointer input from your desktop.

[`HelloApp.swift`](tests/fixtures/hello-app/HelloApp.swift) (Cocoa) and
[`HelloWorldApp.swift`](tests/fixtures/hello-app/HelloWorldApp.swift) (SwiftUI)
are two Swift versions of the same demo. The [current toolchain and runtime
limits](docs/setup/environment.md#swift-compiler-and-package-manager) prevent
running these two through MacCompat today.

The [interactive SwiftUI Hello App](tests/fixtures/hello-app/SwiftUI.md) is
the next GUI acceptance target: the Intel Swift guest opens the window, shows
the alert from `@State`, dismisses it, and opens it again on a second click.

**Setup records:** [host inventory](docs/setup/environment.md) ·
[verification results](docs/setup/verification.md) ·
[engineering handover](docs/handover.md) ·
[optional remaining system packages](docs/setup/remaining-system-setup.md).
Development priorities and constraints are in [AGENTS.md](AGENTS.md).
