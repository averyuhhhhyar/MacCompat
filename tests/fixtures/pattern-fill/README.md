# Intel wide-memory probes

`ctest -R '^libsystem\.wide-memory$' -V` runs `wide_memory.cpp` in classic and
chained modes. It checks the `___bzero` return register and byte bounds, and
the pointer, length and ordering contracts of `_wmemchr`, `_wmemcmp` and `_wcslen`.
This test uses only libSystem and needs no macOS SDK or C++ runtime.

`wide_string.cpp` is a manual client for the same operations through libc++.
It searches past a false prefix and compares ranges containing an embedded
NUL. Both variants return 73 on success. The view variant uses the headers;
the owning-string variant calls functions in the guest dylib.

From the repository root, set `SDK` to a macOS SDK (tested with 14.5), `INC`
to the `include` directory of the [matching libc++ source](https://github.com/darlinghq/darling-libcxx/tree/43a964e4aaac6a050d20cb07f6a6b537674c867f),
and `ROOT` to a private directory with the [two pinned C++ dylibs](../swift-core-string/README.md#build-the-consumer)
under `usr/lib`. Set `LD64` to the Mach-O linker and `BUILD` to a GNUstep build:

```sh
src=tests/fixtures/pattern-fill/wide_string.cpp
for mode in view string; do
    if [ "$mode" = view ]; then
        set -- -DUSE_STRING_VIEW -std=c++23 -O1
    else
        set -- -std=c++17 -O0  # keep the calls to out-of-line string members
    fi
    clang-21 -target x86_64-apple-macos13 -isysroot "$SDK" -nostdinc++ -isystem "$INC" \
        -fno-stack-protector -fno-exceptions -fno-rtti "$@" -c "$src" -o "$ROOT/$mode.o"
    set --
    if [ "$mode" = string ]; then set -- "$ROOT/usr/lib/libc++.1.dylib"; fi
    for encoding in fixup_chains no_fixup_chains; do
        exe="$ROOT/$mode-$encoding"
        "$LD64" -arch x86_64 -platform_version macos 13 14.5 -"$encoding" -syslibroot "$SDK" \
            -e _main -o "$exe" "$ROOT/$mode.o" "$@" -lSystem
        llvm-nm-21 -um "$exe"
        status=0; "$BUILD/bin/macho-run" "$exe" || status=$?
        echo "$mode $encoding: $status"
    done
done
```

Check the imports when changing compilers or optimization: the view client
should import `wmemchr` and `wmemcmp` from libSystem; the string client should
import `basic_string<wchar_t>` initialization, destruction, `find` and
`compare` from libc++. A loader failure before `LC_MAIN` does not test those
members.
