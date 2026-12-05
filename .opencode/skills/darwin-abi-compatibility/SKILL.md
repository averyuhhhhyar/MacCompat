---
name: darwin-abi-compatibility
description: Check Intel macOS calling conventions, Mach types, layouts, system calls, error domains and threading contracts against an x86_64 Linux implementation.
---

1. Pin the guest OS/ABI and a single observable operation. Build a side-by-side
   contract: symbol and prototype, register/stack and aggregate-return rules,
   type sizes/alignment, ownership, callback thread and error domain.
2. Compare declarations against the matching Darwin source. Fixed-width fields,
   padding, Mach ports, `kern_return_t`, `errno` values and opaque pthread types
   need explicit treatment. Identical pointer width doesn't establish ABI identity.
3. Where available, run a small probe on a legally obtained Intel macOS system;
   capture `sizeof`, `alignof`, offsets, results and failure side effects. Mirror
   only the required behavior in an independent Linux test. Check invalid inputs,
   interrupted operations and thread-local state where relevant.
4. Translate at the boundary; do not alias guest structs to host libc types or
   propagate host error numbers unchanged without evidence. Record unsupported
   contracts and untested assumptions separately from measurements.

Start with [Apple's x86-64 calling-convention notes](https://developer.apple.com/documentation/xcode/writing-64-bit-intel-code-for-apple-platforms),
[XNU](https://github.com/apple-oss-distributions/xnu), and the matching
[Linux man page](https://man7.org/linux/man-pages/).
