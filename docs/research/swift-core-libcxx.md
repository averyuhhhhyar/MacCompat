# Darwin Swift core's Intel libc++ dependency

`String(value).utf8.count` is a useful step beyond the scalar SwiftUI probe:
the optimized Intel code still calls the `CustomStringConvertible.description`
dispatch thunk with Swift's `Int32` metadata and protocol witness. It also
imports `swift_bridgeObjectRelease` and the foreign UTF-8 count routine.
It does not call C++ `to_string` directly. The libc++ imports below belong
to the **runtime dylib**, not the five imports of the Swift executable.

## What Swift core needs

The [pinned Swift core](logic-swiftui-contract.md#darwin-swift-core-runtime)
has 20 bind slots with ordinal 1 (`/usr/lib/libc++.1.dylib`): one slot per
distinct strong name, no weak imports. Reproduce the list without demangling
away overload distinctions:

```sh
"$BUILD/bin/macho-inspect" --fixups "$CORE" |
    awk '$1 == "bind" && $3 == "ordinal" && $4 == 1 {print $5}' | LC_ALL=C sort -u
```

Four additional allocation/deallocation slots use special ordinal −3
(weak lookup). They are not weak imports from libc++. The other positive
ordinals target libSystem (145 distinct strong names, 3 weak) and libobjc
(55 distinct strong names).

[Darling `57ba2a9`](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/external)
pins [libc++ `43a964e`](https://github.com/darlinghq/darling-libcxx/tree/43a964e4aaac6a050d20cb07f6a6b537674c867f)
and [libc++abi `e39adff`](https://github.com/darlinghq/darling-libcxxabi/tree/e39adff5ef119bc52e66290a87b19c2459fd494e).
In the table, `string` means the guest's `std::__1::basic_string<char>` with
its standard character traits and allocator. Integer types are Darwin LP64.

| Imports (20 total) | Definitions in the pinned trees |
|---|---|
| `string::append(const char*)`, `append(const char*, size_t)`, `append(size_t, char)`; `assign(const char*)`; `insert(size_t, const char*)`, `insert(size_t, const char*, size_t)`; `reserve(size_t)`; `push_back(char)`; copy assignment | [`include/string`](https://github.com/darlinghq/darling-libcxx/blob/43a964e4aaac6a050d20cb07f6a6b537674c867f/include/string) and the narrow-string explicit instantiations in [`src/string.cpp`](https://github.com/darlinghq/darling-libcxx/blob/43a964e4aaac6a050d20cb07f6a6b537674c867f/src/string.cpp). |
| `operator+(const char*, const string&)` | Free function template in `include/string`, not a member or C-string concatenation routine. |
| `to_string(int)`, `to_string(unsigned int)`, `to_string(unsigned long)`, `to_string(unsigned long long)` | [`src/string.cpp:307–326`](https://github.com/darlinghq/darling-libcxx/blob/43a964e4aaac6a050d20cb07f6a6b537674c867f/src/string.cpp#L307-L326); each constructs a libc++ string by value. |
| `__next_prime(size_t)`; `thread::hardware_concurrency()` | [`src/hash.cpp:67`](https://github.com/darlinghq/darling-libcxx/blob/43a964e4aaac6a050d20cb07f6a6b537674c867f/src/hash.cpp#L67) and [`src/thread.cpp:64`](https://github.com/darlinghq/darling-libcxx/blob/43a964e4aaac6a050d20cb07f6a6b537674c867f/src/thread.cpp#L64). |
| `__cxa_demangle`, `__cxa_guard_acquire`, `__cxa_guard_release`, `__gxx_personality_v0` | C ABI implementations in libc++abi, exposed to clients through libc++'s re-export. |

The [v1 explicit-instantiation list](https://github.com/darlinghq/darling-libcxx/blob/43a964e4aaac6a050d20cb07f6a6b537674c867f/include/__string/extern_template_lists.h#L32-L80)
is emitted for `char` in [`string.cpp:40–54`](https://github.com/darlinghq/darling-libcxx/blob/43a964e4aaac6a050d20cb07f6a6b537674c867f/src/string.cpp#L40-L54), including a separate instantiation for `operator+`.
Using the Linux host's libstdc++ would not establish the guest's string
layout, allocator, or unwinding contract. For the four ABI names, the relevant
LLVM sources are [`cxa_demangle.cpp`](https://github.com/darlinghq/darling-libcxxabi/blob/e39adff5ef119bc52e66290a87b19c2459fd494e/src/cxa_demangle.cpp#L372-L410),
[`cxa_guard.cpp`](https://github.com/darlinghq/darling-libcxxabi/blob/e39adff5ef119bc52e66290a87b19c2459fd494e/src/cxa_guard.cpp#L29-L45)
and [`cxa_personality.cpp`](https://github.com/darlinghq/darling-libcxxabi/blob/e39adff5ef119bc52e66290a87b19c2459fd494e/src/cxa_personality.cpp#L905-L924).
The implementation files carry `Apache-2.0 WITH LLVM-exception`; retain their
file-level notices if porting them. No implementation source or binary was
vendored. Darling [links libc++ with `-reexport_library`](https://github.com/darlinghq/darling-libcxx/blob/43a964e4aaac6a050d20cb07f6a6b537674c867f/CMakeLists.txt#L91-L106).

## Binary providers

The [upstream CI build](https://github.com/darlinghq/darling/actions/runs/47161598289)
at `4e7da7330ff7192b940cebb001f46dfec4c7c1e0` has the same libc++ and
libc++abi gitlinks as the source audit. Its
[`darling-core_0.1.20261203~resolute-1_all.deb` artifact](https://api.github.com/repos/darlinghq/darling/actions/artifacts/15755797529)
contains the universal dylibs under `usr/libexec/darling/usr/lib/`. These
are private test inputs, not runtime dependencies of a normal build.

| Input | SHA-256 (whole file) |
|---|---|
| CI artifact ZIP | `ccda0972a37a746981a2842138a79ce31ff5b3139d08b82e0a8ccf46f1069f3c` |
| `darling-core` deb | `9cf31cdeebb1c153d925a2b7cd44d9ae2aaf19ff1f66499d52b77e156af53266` |
| `libc++.1.dylib` | `fffd35cfb477ba52c18af4b89d9204f588b2aae92e5ab6d025fba920f915cf05` |
| `libc++abi.dylib` | `52a3f86d10b2e4c59cc36354f6fa9326f0f4d4c4417f6997d35fe3e38df882d4` |
| `libswiftCore.dylib` from `darling-swift@bdbb128` (separate LFS object) | `30b5c17c4605133b01d265bdd5801b9eec43a3a751f0951a49c3dda23c34348a` |

An independent comparison used the older [June release](https://github.com/darlinghq/darling/releases/tag/v0.1.20260608),
ZIP SHA-256 `27469ef3932da2e91dd7fb34b70e3628a3e54b7af9fb5480051f44af35eca1fd`.
Its libc++/libc++abi gitlinks are `c47677d3`/`c9c85171`; do not identify
these as builds of the December pins. Its Intel export tries directly supply
16 names from libc++ and four from libc++abi. All four ABI names are visible
through the re-export, even `___cxa_demangle`, which libc++ itself does not import.

## Discovery control

On launcher `caa582c`, the original guest (SHA-256
`327286274de18499b1dd6000fe363e10467c387f57ea8338a4584f120184b2eb`)
with only core present failed at `missing dependency /usr/lib/libc++.1.dylib`.
With either pair of C++ dylibs present under the private dependency root,
the same binary failed at `libc++.1.dylib: unsupported dependency load kind
for /usr/lib/libc++abi.dylib`. Both forms of the [signed-integer
guest](../../tests/fixtures/swift-core-string/README.md) reproduced the latter
failure with the December pins. A separate copy of the Logic bundle with the
December dylibs under `Contents/usr/lib/` reproduced it too. Its main executable
remained byte-identical to the stock bundle, which still failed in
`MASwiftUtilities` at the missing core runtime. None of these runs reached
an initializer or `LC_MAIN`.

## After whole-library re-export binding

With the loader change, the compiled `launch.reexport` client calls its leaf
implementation through the umbrella and returns 67 in each fixup encoding.
Changing only the umbrella edge to an ordinary load hides the symbol. For
the real pinned C++ libraries the Intel export tries contain all 20 names,
in the same 16/4 split as June. Both libraries also contain nonempty legacy
weak-bind streams. The pinned libc++abi stream is 464 bytes at Intel-slice
offset 180688; LLVM shows 20 writes to 20 slots for new/delete-family names.
It is not safe to ignore these streams or resolve each weak definition in
isolation. There are also four special weak-lookup imports in Swift core.

The original string guest and both signed-integer guests now exit 1 while
staging `libc++abi.dylib`: **`weak-definition coalescing (dyld-info weak binds)
is unsupported`**. No Swift string length was returned. The provisioned copy
of Logic's bundle instead fails in `MASwiftUtilities` at
`/usr/lib/swift/libswiftCoreFoundation.dylib`: dependency discovery for the
whole graph precedes staging. The stock Logic bundle still fails at the
absent `libswiftCore.dylib`. Neither run reached `LC_MAIN`.
