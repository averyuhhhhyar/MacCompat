# Vendored source

These directories are the inputs to `add_subdirectory` in this build. No system package,
submodule, dependency download or separate fmt checkout is needed. Pins were selected from the
respective upstreams' latest stable releases on 2026-12-05. SHA-256 hashes below are for the
compressed archives, before extraction.

| Directory / purpose | Release tag and resolved Git revision | Official source archive / SHA-256 | License |
| --- | --- | --- | --- |
| `googletest/` — GoogleTest, smoke and unit tests | `v1.18.0` · `063de7e9578f82b369302001269680b4b1553359` | [googletest-1.18.0.tar.gz](https://github.com/google/googletest/releases/download/v1.18.0/googletest-1.18.0.tar.gz) · `6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5` | [BSD-3-Clause](googletest/LICENSE) |
| `spdlog/` — CLI and future subsystem diagnostics | `v1.17.0` · `79524ddd08a4ec981b7fea76afd08ee05f83755d` | [v1.17.0.tar.gz](https://github.com/gabime/spdlog/archive/refs/tags/v1.17.0.tar.gz) · `d8862955c6d74e5846b3f580b1605d2428b11d97a410d86e2fb13e857cd3a744` | [MIT](spdlog/LICENSE); bundled fmt 12.1.0 [MIT with optional binary exception](spdlog/include/spdlog/fmt/bundled/fmt.license.rst) |
| `SDL/` — optional SDL 3 window, input and presentation library | `release-3.4.22` · `4efb4a0d95e8187a77f2574d197e6843e483c5bf` | [SDL3-3.4.22.tar.gz](https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz) · `60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427` | [zlib](SDL/LICENSE.txt); upstream component notices retained |

**Import:** unpack each archive into its directory with `tar --strip-components=1`. No source
patches. Two Git metadata files are deliberately omitted: `spdlog/.gitattributes` interfered
with byte-preserving imports (including its PNG), and `SDL/src/render/gpu/shaders/.gitignore`
hid seven files present in the release archive. GoogleTest and SDL archive hashes matched the
upstream release-asset digests. For spdlog the hash was measured on the official GitHub tag archive.

**Build:** GoogleTest is used only with `BUILD_TESTING=ON`; GoogleMock, its samples, self-tests
and install rules are off. spdlog is a compiled static library with bundled fmt by default;
examples, tests, upstream benchmarks and installation are off. `LOGIC_USE_STD_FORMAT=ON`
selects spdlog's standard-format backend as an explicit comparison mode. Project warning flags
are target-local. Sanitizer instrumentation covers dependencies as well as project code.

`LOGIC_BUILD_SDL=ON` builds the shared SDL library with Wayland enabled by default and the
project's Linux window backend. X11, KMS/DRM, GPU, Vulkan, camera, joystick, haptic, HID, sensor and power
are off by default. SDL tests, test library, examples and installation are off. `SDL_AUDIO` and
`SDL_PIPEWIRE` are forced off. SDL still emits an internal dummy-driver definition when audio is
disabled; its generated header defines `SDL_AUDIO_DISABLED`. See the [verified host
configuration](../docs/setup/environment.md) for display dependencies.

For updates, resolve the stable tag to a commit, verify the archive and licenses, update this
record, then repeat the clean offline build and optional SDL build. Keep project configuration
in [CMakeLists.txt](CMakeLists.txt) rather than editing upstream build files.
