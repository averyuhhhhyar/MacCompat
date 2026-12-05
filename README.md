# Logic Compatibility Layer

An experimental x86_64 Linux project targeting Logic Pro 10.8. `macho-inspect` inspects
little-endian 64-bit Intel Mach-O files and universal binaries without executing them.
With `LOGIC_BUILD_SDL=ON`, the experimental [`macho-run` launcher](docs/research/loader-baseline.md#standalone-launcher)
runs the SDK-free ColorWindow executable against an explicit compatibility root.
Logic Pro startup is unverified. The project is licensed under GPL-3.0-or-later;
vendored components retain their upstream licenses.

## Start developing

Use GCC/G++ with C++23 support, CMake 3.25 or newer, and Ninja. On the verified Ubuntu host:

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev -L fast
build/dev/bin/macho-inspect
```

Pass `--symbols` to list up to 1000 symbols.

For a fresh Ubuntu 26.04 installation, the core build and hook prerequisites are available with
`sudo apt-get install git gcc g++ cmake ninja-build python3 clang-format-21`. ccache and mold
are optional. No system GoogleTest, spdlog or SDL package is required.

Use `scripts/format` for changed project sources and `scripts/check` for a formatting check
and the full dev and ASan+UBSan builds/tests. `gdb --args build/dev/bin/macho-inspect` starts
a debugger. See [Contributing](CONTRIBUTING.md) for all profiles, core dumps, hooks, static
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
warnings as errors. The dependencies are [vendored and pinned](third_party/README.md); configure,
build and test work offline. SDL is optional and limited to GUI window/input/presentation.

**Setup records:** [host inventory](docs/setup/environment.md) ·
[verification results](docs/setup/verification.md) ·
[engineering handover](docs/handover.md) ·
[optional remaining system packages](docs/setup/remaining-system-setup.md).
Development priorities and constraints are in [AGENTS.md](AGENTS.md).
