# Logic Compatibility Layer

An experimental x86_64 Linux project targeting Logic Pro 10.8. `macho-inspect` inspects
little-endian 64-bit Intel Mach-O files and universal binaries without executing them.
`macho-run EXECUTABLE [ARG ...]` loads an Intel macOS executable and runs it on
host-implemented system libraries: Objective-C, Foundation and AppKit come from the
vendored GNUstep libraries; GUI applications need an X11 display. It runs
compiled AppKit fixtures, a [source-built Intel GNUstep Calculator](tests/fixtures/gnustep-calculator/),
and the unmodified KeepingYouAwake login helper; see the
[defect ledger](DEFECTS.md). Logic Pro has not been started. The project is licensed under GPL-3.0-or-later;
vendored components retain their upstream licenses.

## How the pieces fit

The inspector uses `libs/macho` to read binaries without loading a guest runtime.
The launcher uses the same library to map guest images and bind imports to symbols
provided by `compat/`. Framework adapters translate guest calls to GNUstep or to
Linux services; `platform/` owns host-specific code such as ELF lookup and X11 input.
The [root CMake file](CMakeLists.txt) composes the modules. Unit tests live beside
their libraries; `tests/` contains cross-module tests and guest fixtures.

For upstream revisions, archive hashes, licenses and local patches, see the
[dependency record](third_party/README.md).

## Start developing

Use GCC/G++ with C++23 support, CMake 4.x (4.4.2 is the project standard), and Ninja.
Clang is also supported for host C/C++; see the [Clang build instructions](CONTRIBUTING.md#build-and-check).
For a fresh Ubuntu 26.04 installation, the core build and formatting tools are available with
`sudo apt-get install git gcc g++ cmake ninja-build python3 clang-format-21 libgtest-dev libssl-dev`.
GoogleTest is needed only for tests; configure with `-DBUILD_TESTING=OFF` to build without it.
ccache and mold are optional. spdlog is vendored. The GNUstep libraries are
built by clang and need the development packages listed in the
[dependency record](third_party/README.md); `-DLOGIC_GNUSTEP=OFF` builds the inspector
and core libraries without configuring the guest runtime.

From the repository root, after installing dependencies for the desired build:

```sh
cmake --preset dev                  # add -DLOGIC_GNUSTEP=OFF for inspector only
cmake --build --preset dev
ctest --preset dev -L fast
build/dev/bin/macho-inspect --help
```

Pass a Mach-O file to inspect it; add `--symbols` to list up to 1000 symbols,
`--exports` to list the selected Intel slice's exports, or `--fixups` to show
its rebases and binds. These options can be combined.

Use `scripts/format` for changed project sources and `scripts/check` for a formatting check
and the full dev and ASan+UBSan builds/tests. `gdb --args build/dev/bin/macho-inspect` starts
a debugger. See [Contributing](CONTRIBUTING.md) for all profiles, core dumps, static
analysis, cache controls and editor setup.

CLI logging defaults to `info` on stderr. Set `LOGIC_COMPAT_LOG_LEVEL` to `trace`, `debug`,
`info`, `warn`, `error`, `critical` or `off` to change runtime verbosity. Release and
RelWithDebInfo builds compile out trace/debug macro calls, so runtime settings cannot restore
them; Debug builds retain those calls.

The typed project logging API validates literal format strings at compile time using bundled
fmt. For the optional formatting benchmark, see [Contributing](CONTRIBUTING.md#logging-format-benchmarks).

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
cmake --preset dev -DLOGIC_GNUSTEP=ON -DLOGIC_GNUSTEP_GUI=ON -DLOGIC_TEST_GUEST_INITIALIZERS=ON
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
are Swift versions of the demo, not guests exercised by the Objective-C test.

The [interactive SwiftUI Hello App](tests/fixtures/hello-app/SwiftUI.md) is
the next GUI acceptance target: the Intel Swift guest opens the window, shows
the alert from `@State`, dismisses it, and opens it again on a second click.
