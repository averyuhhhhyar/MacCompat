# Monorepo architecture

MacCompat uses one Git repository and a single root CMake configuration.
Each library is a separately buildable target; changing or building one
does not require building its reverse dependencies.

```text
libs/         Shared utilities, Mach-O, and logging
compat/       macOS ABI adapters, framework bridges, and guest runtime
platform/     Linux host identification, ELF, and X11
tools/        Inspector and launcher entry points
tests/        Cross-module integration tests and SDK-free guest fixtures
third_party/  Vendored source, notices, and provenance
cmake/        Shared build policy
docs/         Architecture, setup, and compatibility research
```

| Module | Build target | Responsibility |
|---|---|---|
| `libs/utils` | `logic_utils` (headers) | Shared scalar aliases and overflow-safe byte-range checking |
| `libs/macho` | `logic_macho`, `logic_macho_host` (headers) | Mach-O inspection, dependency graph, mapping, exports, fixups, initializer metadata, and host-image declarations |
| `libs/logging` | `logic_logging` | Project logging interface and compile-time format checks; depends on spdlog |
| `platform/host` | `logic_host` (headers) | Compile-time host identification for the inspector |
| `platform/elf` | `logic_elf` | Native shared-library symbol lookup and ELF export enumeration |
| `platform/x11` | `logic_x11_input_idle`, `logic_x11_keyboard` | X11 keyboard snapshots and change events; input-idle query with optional XScreenSaver support |
| `compat/darwin` | `logic_darwin` | Host-backed Darwin process, descriptor, and stream adapters with guest errno |
| `compat/bundle` | `logic_bundle` | Bounded executable-bundle metadata shared by the launcher and AppKit |
| `compat/corefoundation` | `logic_cf_encoding`, `logic_corefoundation_build` | Standalone string-encoding conversions; GNUstep-backed guest bundle dictionaries and preferences |
| `compat/coredata` | `logic_coredata_build` | Core Data descriptor classes and their class handles |
| `compat/dispatch` | `logic_dispatch_build` | Guest main-queue and timer adapters over native libdispatch and the GNUstep run loop |
| `compat/application_services` | `logic_application_services` | Process Manager PID and process-name queries |
| `compat/os_log` | `logic_os_log` | Guest unified-logging exports backed by project logging |
| `compat/security` | `logic_security` | Failure-only Security and Authorization host image |
| `compat/service_management` | `logic_service_management` | ServiceManagement host image for unavailable job submission and removal |
| `compat/objc` | `logic_objc`, `logic_objc_host` (headers) | Intel Objective-C metadata and dispatch; scoped access to libobjc2 |
| `compat/appkit/nib` | `logic_nib` | Standalone NIBArchive parsing |
| `compat/appkit` | `logic_appkit`, `logic_appkit_support_build` | AppKit lifecycle and GNUstep glue for nibs, events, images, and drawing |
| `compat/runtime` | `logic_runtime` | Guest launch and host-image assembly |
| `tools/macho-inspect`, `tools/macho-run` | `macho-inspect`, `macho-run` | CLI entry points |

Each library's CMake interface exports only its own include directory
and public dependencies. Existing public include spellings such as
`<logic_compat/macho/binding.hpp>` still work through target linkage.
`MacCompat::macho`, `MacCompat::darwin`, `MacCompat::appkit`, and the other
`MacCompat::*` aliases are for CMake linking; use the build target names
in the table on the command line.

## Dependency direction

- `MacCompat::macho_host` exposes the host-image and symbol records and
  depends only on shared utilities. AppKit, ApplicationServices, `os_log`,
  Security, and ServiceManagement can publish exports without compiling
  or linking the Mach-O loader. `MacCompat::macho` re-exports those same
  declarations through its existing binding header.
- The CLI inspector links Mach-O, logging, and host identification.
  It has no GNUstep or X11 dependency.
- Objective-C registration uses the Mach-O graph and libobjc2. Its
  native runtime headers are exposed only by the `objc_host` interface.
- The guest runtime links `MacCompat::corefoundation` for bundle dictionaries
  and preferences. That bridge uses GNUstep Base and libobjc2; it has no
  dependency on AppKit, the launcher, or libdispatch. The string-encoding
  target is available even with `LOGIC_GNUSTEP=OFF`.
- `MacCompat::coredata` provides class handles directly to the runtime's
  Core Data host image. `MacCompat::dispatch` provides the main-queue and
  timer functions for the libSystem host image. Both use GNUstep Base
  and libobjc2; only the dispatch bridge needs libdispatch.
- Security and ServiceManagement own their host-image tables. Both expose
  the Mach-O library's host-image type and use the Objective-C host
  interface privately to construct Foundation strings and errors. Neither
  provider needs the launcher, AppKit, or libdispatch.
- ApplicationServices uses the Darwin process module and GNUstep Base
  for its Process Manager subset. Its Linux process lookup is private
  to the implementation. The guest `os_log` bridge uses project logging
  and libobjc2; the runtime adds its read-only export table to libSystem.
- The runtime uses `MacCompat::elf` to discover native library exports
  and resolve symbols owned by those libraries. The platform target has
  no guest ABI or GNUstep dependency. Mach-O names, Objective-C class
  lookup, and framework re-export policy stay in the runtime.
- AppKit uses `logic_bundle`, `logic_nib`, logging, the GNUstep host
  interface, and the X11 keyboard and input-idle backends. Xlib and XKB
  calls live in `platform/x11`. AppKit owns the Darwin input-idle argument
  checks, keyboard layout encoding, and GNUstep run-loop integration. The
  guest runtime consumes AppKit's read-only guest export lists through
  `logic_compat/appkit/guest_exports.hpp`. AppKit's GNUstep C bridge header
  and support-library dependency are private to the module.
- The guest runtime combines these components into explicit host
  images. `LOGIC_GNUSTEP_GUI=OFF` removes AppKit and the X11 dependency
  from the launcher. `LOGIC_GNUSTEP=OFF` also omits Objective-C
  registration and `macho-run`. Native X11 targets can still be built
  by enabling `LOGIC_BUILD_X11`.
- The Objective-C glue targets use Clang and the locally built vendored
  GNUstep libraries. GCC builds the C/C++ targets. SDL remains unused by
  the compatibility runtime.

Module unit tests and fuzz harnesses live with their libraries.
`bundle-metadata.unit` verifies the bundle parser without the launcher,
`x11-backend.no-display` verifies the X11 fallback without GNUstep,
and the native Foundation probe belongs to the Objective-C module.
`tests/` owns the cross-module launcher, Objective-C, and GUI tests
and the SDK-free guest source files they share. The root CMake file
coordinates modules; `cmake/` holds shared GCC options, fixture-tool
discovery, and GNUstep glue flags. `third_party/` retains the pinned
dependencies and their [provenance](../third_party/README.md).

## Shared utilities

`MacCompat::utils` is a header-only target with no target dependencies.
`<logic_compat/types.hpp>` still provides the existing unqualified
fixed-width, size, pointer-width, and floating-point aliases.
`MacCompat::types` remains an alias for existing consumers.

`<logic_compat/byte_range.hpp>` provides
`logic_compat::byte_range_fits(extent, offset, length)` for unsigned 64-bit
byte counts. It accepts an empty range at the end and rejects every range
that extends beyond the extent, without overflowing `offset + length`.
Mach-O and Darwin link utilities publicly for aliases in their headers.
The NIBArchive reader links them privately for range checks; its public
headers do not require utilities. `utils-unit-tests` verifies the scalar
and range contracts without any compatibility or platform modules.

## Build individual targets

```sh
cmake --preset dev -B build/core -DLOGIC_GNUSTEP=OFF
cmake --build build/core --target logic_macho logic_nib logic_darwin utils-unit-tests
cmake --build build/core
ctest --test-dir build/core --output-on-failure
```

Use `cmake --preset dev` and `cmake --build --preset dev` for the full
runtime. Enable `LOGIC_TEST_GUEST_INITIALIZERS` and run CTest under Xvfb
for guest and GUI tests; see the [verification commands](astra-handover.md#where-to-resume).
The same root definitions and target names apply to the ASan+UBSan,
TSan, Release, and Release-with-debug-information presets.

The core targets neither require nor configure GNUstep when
`LOGIC_GNUSTEP=OFF`. To keep the launcher but exclude GUI integration,
use `LOGIC_GNUSTEP_GUI=OFF`. There is no standalone install/export
package per module; target builds share the root toolchain and the
vendored dependency configuration.

The runtime still owns the host-image registry and small inline adapters,
including IOKit and SystemConfiguration fallback behavior. The vendored
GNUstep builds and project Objective-C glue use the existing Clang
build rules; the root compilation database covers the C/C++ targets.
See the [build measurements](setup/verification.md#appkit-incremental-build-checkpoint)
for AppKit object dependencies and rebuild commands.

To configure, build, and test the X11 backends without GNUstep:

```sh
cmake --preset dev -B build/x11 -DLOGIC_GNUSTEP=OFF -DLOGIC_BUILD_X11=ON
cmake --build build/x11 --target x11-backend-unit-tests
ctest --test-dir build/x11 --output-on-failure -R '^x11-backend\.'
```

To build and test the AppKit export interface without the launcher:

```sh
cmake --preset dev -B build/appkit
cmake --build build/appkit --target appkit-guest-exports-tests
ctest --test-dir build/appkit --output-on-failure -R '^appkit\.guest-exports$'
```

To build and test the GNUstep CoreFoundation bridge by itself:

```sh
cmake --preset dev -B build/corefoundation -DLOGIC_GNUSTEP_GUI=OFF
cmake --build build/corefoundation --target corefoundation-gnustep-unit-tests
ctest --test-dir build/corefoundation --output-on-failure -R '^corefoundation\.gnustep-unit$'
```

From the same headless configuration, build and test the Core Data and
dispatch bridges without building the guest runtime:

```sh
cmake --build build/corefoundation --target coredata-unit-tests dispatch-unit-tests
ctest --test-dir build/corefoundation --output-on-failure -R '^(coredata|dispatch)\.unit$'
```

The same configuration can build and test the Security and ServiceManagement
providers independently:

```sh
cmake --build build/corefoundation --target security-unit-tests service-management-unit-tests
ctest --test-dir build/corefoundation --output-on-failure -R '^(security|service-management)\.unit$'
```

ApplicationServices and `os_log` also build and test headlessly:

```sh
cmake --build build/corefoundation --target application-services-unit-tests os-log-unit-tests
ctest --test-dir build/corefoundation --output-on-failure -R '^(application-services|os-log)\.unit$'
```

Native ELF lookup can be tested without the guest runtime:

```sh
cmake --preset dev -B build/elf -DLOGIC_GNUSTEP=OFF
cmake --build build/elf --target elf-unit-tests
ctest --test-dir build/elf --output-on-failure -R '^elf\.unit$'
```
