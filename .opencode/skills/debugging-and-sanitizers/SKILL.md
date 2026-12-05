---
name: debugging-and-sanitizers
description: Diagnose a reproducible crash, leak, race, hang or performance regression using GDB, sanitizers and the diagnostic tools available on the host.
---

1. Record the smallest input, preset, compiler, arguments, environment and exact
   failure. Preserve a working baseline. Run the one failing CTest with `-R` and
   `--output-on-failure` before broadening the suite.
2. For a crash, use the matching symbol-bearing binary with GDB and the core;
   inspect `thread apply all bt` and the first invalid state, not just the final
   frame. Check the host's `core_pattern` if a dump is missing. For system-call
   failures or hangs, narrow `strace` to the relevant calls/threads.
3. Use `asan` for invalid memory access and arithmetic UB; fix the first report.
   Use the separate `tsan` tree for conflicting accesses; identify both stacks
   and the intended happens-before edge. A clean run doesn't prove race freedom.
4. Use Valgrind on an unsanitized dev binary if installed. Use perf on a
   representative optimized build only if events are accessible. Check actual CPU
   PMU, kernel and permissions before attempting rr; see `docs/setup/environment.md`.
5. Retain a deterministic regression test, rerun the failing command and then
   the relevant suite. Separate a sanitizer runtime/host failure from a product
   defect. Do not suppress a report merely to get a passing test.

References: [GDB manual](https://sourceware.org/gdb/current/onlinedocs/gdb.html),
[GCC instrumentation options](https://gcc.gnu.org/onlinedocs/gcc/Instrumentation-Options.html),
[Valgrind manual](https://valgrind.org/docs/manual/manual.html), [rr requirements](https://rr-project.org/).
