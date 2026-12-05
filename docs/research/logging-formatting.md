# Logging and formatting decision

## Public interface and selected backend

`logic_compat/logging.hpp` is the project-owned logging interface. Callers use
`logic_compat::log_trace/debug/info/warn/error/critical`, `LogLevel`,
`log_runtime`, or the `LOGIC_COMPAT_TRACE/DEBUG` macros. They do not manage logger
instances or sinks.

The default backend is spdlog 1.17.0 with its bundled fmt 12.1.0. Formatted
functions take the `checked_format_string<Args...>` alias (fmt's checked
`format_string`) and perfect-forward arguments. On
the recorded GCC 15.2/libstdc++ toolchain, `FMT_USE_CONSTEVAL=1` and
`FMT_USE_CONSTEXPR_STRING=1`; the header deliberately fails to compile if fmt
cannot provide consteval checking. CTest runs compiler-negative probes for an
incompatible argument, invalid specifier, and invalid format passed through a
compile-disabled debug macro.

`log_runtime(LogLevel, std::string_view, args...)` is the explicitly named escape hatch
for runtime-provided format strings. It uses `fmt::runtime`, so those format
strings are not compile-time validated. Prefer literal strings with the
compile-time-checked functions.

An experimental `-DLOGIC_USE_STD_FORMAT=ON` configures the vendored spdlog with
`SPDLOG_USE_STD_FORMAT`. The public checked string type then becomes
`std::format_string`; dynamic formatting uses `std::vformat`. GCC 15.2 reports
`__cpp_lib_format=202304L`. This mode exists for measurement and testing; the
default remains fmt pending benchmark comparison.

## Compile time and runtime

- Ordinary literal format strings and their argument types are validated during
  compilation. Both std and fmt produce a compile error for the negative probes.
- Argument values are formatted at runtime; they are not preformatted by C++.
- In the selected fmt/spdlog backend, spdlog 1.17 checks its logger level before
  building a `memory_buf_t` and calling `fmt::vformat_to`. Its local buffer has
  250 bytes of inline capacity; messages exceeding that may allocate. The
  project wrapper delegates the single runtime formatting pass to spdlog and
  does not create an intermediate formatted `std::string`. Compile-time checking
  parses the literal too; runtime formatting still parses it once per enabled call.
- `log_runtime` deliberately performs runtime parsing only when its level is
  enabled. In the std-format backend it materializes the `std::vformat` result
  before passing the message to spdlog; disabled calls return before parsing.
- `SPDLOG_ACTIVE_LEVEL` is `TRACE` in Debug/ASan/TSan and `INFO` in
  RelWithDebInfo/Release. In Release, `LOGIC_COMPAT_TRACE/DEBUG` compile their
  logging body out while still validating the format at compile time. Direct
  `log_trace/debug` functions still evaluate argument expressions; use the
  macros for optional expensive arguments. Runtime logger levels are separately
  set from `LOGIC_COMPAT_LOG_LEVEL` (`trace`, `debug`, `info`, `warn`, `error`,
  `critical`, `off`).

## Benchmarks

Build and run separately in Debug and Release; they are not part of default builds:

```sh
cmake --preset dev -B build/bench-dev -DLOGIC_BUILD_BENCHMARKS=ON
cmake --build build/bench-dev --target logging-bench
build/bench-dev/bin/logging-bench 100000

cmake --preset release -B build/bench-release -DLOGIC_BUILD_BENCHMARKS=ON
cmake --build build/bench-release --target logging-bench
build/bench-release/bin/logging-bench 100000
```

For the std-format spdlog backend, use a distinct build tree with
`-DLOGIC_USE_STD_FORMAT=ON` (with the same benchmark option). The selected
production backend remains bundled fmt.
The benchmark compares direct spdlog, project wrappers, std::format then sink,
std::format-to-reused-string, fmt-to-reused-buffer, and runtime-disabled direct
and wrapper calls for short and 1 KiB text fields. Arguments include a changing
integer, a floating-point value with precision, and a text view. It also counts
whether the debug macro's argument expression runs: it runs in Debug and is
compiled out in Release, where the count is zero.

The output includes throughput, batched per-call latency percentiles and
instrumented heap allocation calls per operation. The benchmark executable wraps
`malloc`, `calloc`, `realloc`, and global C++ `operator new` calls in the executable
and linked static objects. It cannot observe allocator calls originating in
uninstrumented shared libraries or mmap/kernel allocations. The null sink excludes
terminal I/O. These numbers are host/build specific and are not real-time callback
latency or a real-time guarantee.

## Real-time audio boundary

Ordinary spdlog calls and all formatting are prohibited in future audio callbacks.
Callbacks must not allocate, block, access the filesystem or take unnecessary
locks. Audio-thread diagnostics should be compact, fixed-size, preallocated events
written to a bounded queue and formatted/logged on a non-real-time thread. This is
preparatory guidance only; no audio diagnostic queue is implemented.

**Benchmark results for this host:** x86_64 Linux 7.0.0-44-generic on an
AMD Ryzen 5 9600X (6 cores / 12 CPUs), using GCC 15.2.0, spdlog 1.17.0, fmt
12.1.0 or libstdc++ `std::format`, and a single-threaded null sink. Each backend
was measured in Debug and Release with two text sizes and two runs of 100,000
throughput iterations per scenario. Allocation counts are from 1,000 iterations.
Each cell reports mean ns/op, then batch p50/p95/p99 ns, then measured allocation
calls/op. Throughput is reported by the benchmark in ops/s (equivalently, 1e9
divided by mean ns/op). Values average the two runs and vary between runs.

### fmt spdlog backend

| Scenario | Size | Debug: mean (p50/p95/p99), alloc/op | Release: mean (p50/p95/p99), alloc/op |
|---|---:|---:|---:|
| direct_spdlog | small | 381.6 (361.2/477.2/585.3), 0.00 | 69.4 (62.4/72.7/146.8), 0.00 |
| project_wrapper | small | 401.8 (411.5/602.3/639.3), 0.00 | 71.3 (62.6/66.0/123.0), 0.00 |
| std_format_then_sink | small | 229.6 (215.3/236.6/307.6), 1.00 | 112.2 (99.4/127.4/216.5), 1.00 |
| std_format_to_reused_string | small | 244.4 (235.6/261.8/322.5), 0.00 | 121.3 (109.2/132.8/193.8), 0.00 |
| fmt_format_to_reused_buffer | small | 369.6 (365.3/395.0/479.4), 0.00 | 65.7 (61.0/81.4/144.5), 0.00 |
| disabled_direct_spdlog | small | 6.9 (6.9/7.9/9.6), 0.00 | 4.7 (1.1/1.1/1.4), 0.00 |
| disabled_project_wrapper | small | 10.6 (10.6/12.7/13.7), 0.00 | 5.8 (2.5/2.5/2.8), 0.00 |
| direct_spdlog | large | 620.1 (597.5/742.6/881.7), 1.00 | 93.4 (81.8/126.6/165.6), 1.00 |
| project_wrapper | large | 630.6 (607.7/730.5/807.2), 1.00 | 89.8 (81.6/107.0/231.0), 1.00 |
| std_format_then_sink | large | 321.1 (301.0/399.1/498.5), 4.00 | 167.5 (156.6/178.9/219.9), 4.00 |
| std_format_to_reused_string | large | 1383.2 (1349.9/1878.0/2813.8), 0.00 | 570.0 (542.7/822.7/875.9), 0.00 |
| fmt_format_to_reused_buffer | large | 589.3 (562.2/699.7/789.6), 0.00 | 74.3 (71.4/91.0/94.4), 0.00 |
| disabled_direct_spdlog | large | 7.1 (6.8/8.5/61.4), 0.00 | 4.6 (1.1/1.1/1.4), 0.00 |
| disabled_project_wrapper | large | 10.9 (10.6/10.7/10.8), 0.00 | 4.9 (2.5/3.1/3.4), 0.00 |

### std::format spdlog backend

| Scenario | Size | Debug: mean (p50/p95/p99), alloc/op | Release: mean (p50/p95/p99), alloc/op |
|---|---:|---:|---:|
| direct_spdlog | small | 282.2 (257.0/362.8/410.5), 1.00 | 129.5 (139.5/172.9/229.0), 1.00 |
| project_wrapper | small | 296.8 (262.6/371.3/626.1), 1.00 | 131.4 (117.0/168.3/284.8), 1.00 |
| std_format_then_sink | small | 239.3 (223.2/321.4/386.8), 1.00 | 107.7 (99.9/120.9/167.0), 1.00 |
| std_format_to_reused_string | small | 264.0 (245.8/289.5/361.5), 0.00 | 117.5 (112.9/151.9/229.4), 0.00 |
| fmt_format_to_reused_buffer | small | 132.2 (130.4/152.6/166.9), 0.00 | 69.6 (64.7/66.6/133.6), 0.00 |
| disabled_direct_spdlog | small | 6.8 (6.7/8.6/9.0), 0.00 | 2.5 (1.2/1.3/1.5), 0.00 |
| disabled_project_wrapper | small | 10.8 (10.6/13.0/13.5), 0.00 | 4.9 (3.3/3.3/3.7), 0.00 |
| direct_spdlog | large | 1494.6 (1442.5/1680.6/2018.0), 7.00 | 668.5 (643.9/823.0/1064.9), 7.00 |
| project_wrapper | large | 1525.4 (1464.8/1689.0/2596.4), 7.00 | 674.8 (642.2/806.9/907.8), 7.00 |
| std_format_then_sink | large | 346.5 (308.0/440.4/512.9), 4.00 | 178.4 (154.0/238.3/254.0), 4.00 |
| std_format_to_reused_string | large | 1387.0 (1342.6/1977.8/2376.6), 0.00 | 591.7 (548.1/700.2/802.6), 0.00 |
| fmt_format_to_reused_buffer | large | 335.5 (325.7/403.9/455.2), 0.00 | 79.2 (74.8/76.2/82.9), 0.00 |
| disabled_direct_spdlog | large | 6.6 (6.6/6.7/6.7), 0.00 | 2.6 (1.2/1.3/1.6), 0.00 |
| disabled_project_wrapper | large | 10.8 (10.6/10.7/10.8), 0.00 | 4.7 (3.3/3.3/3.6), 0.00 |

The wrapper is close to direct spdlog in Release; this benchmark does not show a
material wrapper penalty. The fmt-backed logger is substantially faster than
spdlog's std-format mode for the 1 KiB message and makes fewer measured
allocation calls. Reused buffers avoid measured allocations after capacity is
reserved, but are not a reason to introduce another buffer layer into the
production wrapper. Disabled runtime calls remain allocation-free; compile-time
removal is the zero-argument-evaluation option in Release. These results support
keeping bundled fmt as the default, not a universal claim that fmt is faster in
every build or workload.
