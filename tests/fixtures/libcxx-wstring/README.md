# Owning Intel `std::wstring`

`libcxx.wstring` checks that editing a copy preserves the original, then searches
and compares across an append containing a NUL and a non-BMP character. A return
of 73 means all checks passed; 21, 22 and 23 identify copy/append, search and
comparison failures respectively. A loader error before `main` is a test failure.

In a GNUstep guest-fixture build, set these environment variables before running
`ctest --test-dir "$BUILD" -V -R '^libcxx\.wstring$'`:

- `MACOS_SDK`: path to the macOS SDK (tested with 14.5).
- `DARWIN_LIBCXX_INCLUDE`: the `include` directory of the [matching Darling libc++ headers](https://github.com/darlinghq/darling-libcxx/tree/43a964e4aaac6a050d20cb07f6a6b537674c867f).
- `DARWIN_LIBCXX_LIB`: directory containing the [pinned Mach-O `libc++.1.dylib` and `libc++abi.dylib`](../swift-core-string/README.md#build-the-consumer).

The fixture copies the real dylibs into a temporary guest root. It builds the
consumer with C++17 at `-O0` and checks the **linked executable's** undefined
`wstring::append`, `find` and `compare` symbols and their library of origin in
both fixup formats. It skips when none of the private inputs are configured.

For an independent comparison, build once into an empty directory accessible to
Darling and run the **same executables** on both runtimes. Darling's `/usr/lib`
must contain the same pair (compare the whole-file hashes at the link above).

```sh
sh tests/fixtures/libcxx-wstring/build.sh "$OUT" clang-21 "$LD64" llvm-nm-21
failed=0
for mode in no_fixup_chains fixup_chains; do
    guest="$OUT/wstring-$mode"
    mc=0; LOGIC_COMPAT_LOG_LEVEL=info "$BUILD/bin/macho-run" "$guest" >"$guest.log" 2>&1 || mc=$?
    ref=0; darling exec "$guest" || ref=$?
    echo "$mode: MacCompat=$mc Darling=$ref (expected 73)"
    [ "$mc" -eq 73 ] && [ "$ref" -eq 73 ] && grep -Fq 'guest main returned 73' "$guest.log" || failed=1
done
test "$failed" -eq 0
```

On the strict launcher, both guests pass `___maskrune_l` but fail to bind `___tolower`
in libc++ before either enters `main`. In the earlier `8c5ea49` replay with
`--defer-missing-lazy`, initialization reached a call to `_mbtowc_l`. Neither is a successful
`wstring` result. The pinned Darling reference returned 73 for both encodings.
