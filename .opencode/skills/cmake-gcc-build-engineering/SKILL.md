---
name: cmake-gcc-build-engineering
description: Change or diagnose GCC/CMake target settings, offline dependencies, Ninja presets, sanitizer linking or incremental build performance.
---

1. Read `CMakeLists.txt`, `CMakePresets.json`, `third_party/CMakeLists.txt` and the pin
   record. Inspect the failing translation unit in the compilation database and the
   actual link line with `ninja -C build/dev -t commands <target>`.
2. Choose the narrowest target and propagation scope. Link project targets to
   `logic_options` and `logic_warnings`; don't impose project `-Werror` on upstreams.
   Check flags with the preset compiler, not a different `g++` on `PATH`.
3. For a dependency, inspect the released source, license and CMake options. Pin its
   revision and archive hash, use local source, and prove configure/build/test from
   a fresh export without network access (`docs/setup/verification.md`).
4. For sanitizer changes, check instrumented objects **and** executable link lines;
   run ASan+UBSan and TSan in different trees. Check ccache/mold fallbacks when
   changing launch or link logic.
5. Time a clean build, one representative edit and a no-op build separately. Use
   `ninja -d explain` in the build tree to identify unnecessary rebuilds before
   suggesting PCH, LTO or unity builds.

References: [CMake manuals](https://cmake.org/cmake/help/latest/),
[Ninja manual](https://ninja-build.org/manual.html), [GCC options](https://gcc.gnu.org/onlinedocs/gcc/Invoking-GCC.html).
