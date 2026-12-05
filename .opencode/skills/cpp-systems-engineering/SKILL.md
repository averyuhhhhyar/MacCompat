---
name: cpp-systems-engineering
description: Design or review low-level C++23 resource ownership, ABI boundaries, synchronization and measured hot paths under GCC on x86_64 Linux.
---

1. Trace one operation from its caller through acquisition, publication and release.
   Write down who owns each mapping, descriptor or buffer, which views borrow it, and
   which thread can destroy it. Exercise failure after partial acquisition.
2. Prefer a move-only RAII owner for a unique OS resource. Verify moved-from and error
   states; never retry a destructive release by habit. Use fixed-width representations
   at binary boundaries and translate errors before returning through a C ABI.
3. Check alignment, object lifetime, aliasing, integer conversions and range arithmetic
   before forming pointers. A valid address is not necessarily a live C++ object.
   On shared state, identify the publication and lifetime synchronization separately:
   an atomic pointer alone doesn't keep its pointee alive.
4. Use the compiler in `build/dev/compile_commands.json`. Reproduce suspected UB with
   the `asan` preset or a race with `tsan`. Measure representative workloads in
   `release-debug`; record workload, build and before/after results, not debug timings.

Use `modern-cpp-practices` for library-feature gates and routine modernization.
Consult the [C++ working draft](https://eel.is/c++draft/), [GCC manuals](https://gcc.gnu.org/onlinedocs/)
and the applicable [Linux man page](https://man7.org/linux/man-pages/).
