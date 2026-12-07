# Darwin Swift string runtime probe

This probe needs actual Intel Mach-O dylibs. It is a manual compatibility
test; configuring the project or running CTest does not fetch a guest runtime.
Use a private, empty directory for `$ROOT` and the launcher from a GNUstep
build. Keep the guest files outside the checkout or under an ignored build
directory.

## Build the consumer

`main.c` passes −12345 to the separately compiled Swift function, compares the
UTF-8 byte count with six and returns 73 on a match (21 otherwise). Compile
and link from the repository root. Set `BUILD` to an absolute GNUstep build
directory with `objc-fixture-test`, `STDLIB` to `stdlib-modules` in
[Darling Swift `bdbb128`](https://github.com/darlinghq/darling-swift/tree/bdbb128bf285736857aa7405caa584f5ec021b3a),
and `LD64` to the LLVM Mach-O linker. Use that tree's LFS `libswiftCore.dylib`
(SHA-256 `30b5c17c4605133b01d265bdd5801b9eec43a3a751f0951a49c3dda23c34348a`).
The tested [Darling core package](https://github.com/darlinghq/darling/actions/runs/47161598289)
supplies `libc++.1.dylib` (`fffd35cfb477ba52c18af4b89d9204f588b2aae92e5ab6d025fba920f915cf05`)
and `libc++abi.dylib` (`52a3f86d10b2e4c59cc36354f6fa9326f0f4d4c4417f6997d35fe3e38df882d4`).
Place these three complete universal files as shown
below before linking. The Darwin frontend sees no host Swift modules; the
freestanding C compile uses Clang's integer types without a macOS SDK.

```sh
src=tests/fixtures/swift-core-string
frontend="$(dirname "$(realpath "$(command -v swiftc)")")/swift-frontend"
mkdir -p "$ROOT/stubs"
"$BUILD/bin/objc-fixture-test" --stubs "$ROOT/stubs"
"$frontend" -target x86_64-apple-macosx13.0 -parse-as-library -O \
    -disable-implicit-concurrency-module-import -disable-implicit-string-processing-module-import \
    -disable-all-autolinking -module-cache-path "$ROOT/cache" -I "$STDLIB" \
    -emit-object -module-name CoreGuest "$src/CoreGuest.swift" -o "$ROOT/CoreGuest.o"
clang-21 -ffreestanding -target x86_64-apple-macos13 -O2 -Wall -Wextra -Wpedantic -Werror \
    -c "$src/main.c" -o "$ROOT/main.o"
"$LD64" -arch x86_64 -platform_version macos 13 13 -fixup_chains -e _main \
    -o "$ROOT/StringGuest" "$ROOT/main.o" "$ROOT/CoreGuest.o" \
    "$ROOT/usr/lib/swift/libswiftCore.dylib" "$ROOT/stubs/libSystem.B.dylib.tbd"
"$BUILD/bin/macho-inspect" --fixups "$ROOT/StringGuest"
"$BUILD/bin/macho-run" "$ROOT/StringGuest"
```

Repeat the link with `-no_fixup_chains` for classic dyld info. No private
text stub is needed for Swift core: the executable links to the actual dylib.

## Verify the weak-definition override without Swift

In a GNUstep guest-fixture build with LLVM objdump, run:

```sh
ctest --test-dir "$BUILD" -R '^launch\.weak-definition$' -V
```

The pinned libc++abi defines [replaceable `new` and `delete` operators](https://github.com/darlinghq/darling-libcxxabi/blob/e39adff5ef119bc52e66290a87b19c2459fd494e/src/stdlib_new_delete.cpp).
`llvm-objdump --macho --arch=x86_64 --weak-bind "$ROOT/usr/lib/libc++abi.dylib"`
shows 20 zero-addend pointer writes in `__DATA,__la_symbol_ptr`. The
[SDK-free fixture](../run_weak_definition_fixture.sh) generates one such
slot: a dylib calls its own weak function (returns 41), and the executable
exports a strong replacement (returns 73). As in the real dylib, the weak
slot is also rebased. The test checks the slot address in both LLVM tables
and the strong-definition marker in the executable. Neither the marker nor
the weak slot represents a missing weak import.

The executable returns **73** through the weak dylib. Replacing only the
dylib with a strong build returns **41**, as does relinking both strong. With
two weak definitions, both dylibs call the first one in load order: reversing
the order changes the result from 41 to 59.

For a classic weak pointer write, the loader follows the [export lookup in
Darling's pinned dyld](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/dyld3/MachOAnalyzerSet.cpp#L487-L528):
among guest images marked `MH_WEAK_DEFINES`, prefer the first strong regular
export, otherwise the first weak one. Direct dependencies are registered in
load-command order before their children. A symbol marker creates no write.
See the [defect ledger](../../../DEFECTS.md) for unsupported overlaps and ordinals.

After weak coalescing was added, both signed-integer Swift guests stopped at
the ordinary libc++abi import `__DefaultRuneLocale`. The [locale fixture](../run_rune_locale_fixture.sh)
now reads all 3,208 bytes of that object from libSystem in each fixup format;
run `ctest --test-dir "$BUILD" -R '^libsystem\.rune-locale$' -V` to reproduce.
Both Swift guests then stopped at `___stderrp`. The [stderr fixture](../run_stderr_fixture.sh)
now writes binary output through that libSystem export and checks the Darwin stream's
error flag and errno after closing fd 2. Run `ctest --test-dir "$BUILD" -R '^libsystem\.stderr$' -V`.
The stream's pointer indirection and initial flags follow [Darling Libc's Intel `findfp.c`](https://github.com/darlinghq/darling-Libc/blob/47cb739db04b209e0f6d981dbaaadc3f685dc363/stdio/FreeBSD/findfp.c#L68-L108).
The adapter uses the [Intel `FILE` offsets](https://github.com/darlinghq/darling-Libc/blob/47cb739db04b209e0f6d981dbaaadc3f685dc363/include/_stdio.h#L127-L158)
and MacCompat's descriptor and errno handling. It does not include the upstream stdio implementation.
The next import was `__tlv_bootstrap`. The pinned libc++abi has three private Intel
thread-local descriptors for offsets 0, 16 and 24 in its 32-byte zero-filled template.
As in [Darling's pinned dyld](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/src/threadLocalVariables.c#L333-L389),
the loader prepares local descriptors before running initializers. The Linux
storage and [Intel accessor](../../../libs/macho/intel_tlv.S) are project code. The [Intel
TLS fixture](../intel-tlv/) and its [layout checks](../intel-tlv-negative/) run with
`ctest --test-dir "$BUILD" -R 'intel-tlv' --output-on-failure`.
`macho-inspector.tlv-module-lifetime` also unloads a client of the loader while
a worker is still alive. Even with a static `MacCompat::macho`, the binder needs
`liblogic_macho_tlv_storage.so` for cleanup after native thread-local destructors.
Both original Swift guests next needed `__Unwind_DeleteException`. For this
operation the host unwinder matches [Darling's pinned libunwind](https://github.com/darlinghq/darling-libunwind/blob/25178d1991d1cf022daf27ea1e58e38783343036/libunwind/src/UnwindLevel1.c#L468-L479):
it calls a non-null cleanup function with reason 1 and the original exception
header. Run `ctest --test-dir "$BUILD" -R '^objc\.compact-exception$' -V`
to execute the [Intel callback and null-callback cases](../macho_unwind_delete.c).
The next missing import, `__Unwind_GetIP`, reads an opaque unwind context.
The same CTest runs a [separate Intel guest](../macho_unwind_context.m) that
reads its saved return address, function start and catch table using three
libSystem exports. Its context comes from the host unwinder while the guest
frame is registered. Guest C++ personalities are not registered.
`__Unwind_RaiseException` was the next missing import. A [foreign-exception
guest](../macho_unwind_raise.m) raises through a registered catch-all, checks
the cleanup callback, then raises without a registered handler and checks
the returned end-of-stack reason.
For `__Unwind_SetGR` and `__Unwind_SetIP`, a test runner lets the host personality
select a handler, clears the register and PC writes, then calls the [guest's
installer](../macho_unwind_install.m) on the same live phase-two context. The
[Intel landing pad](../macho_unwind_install.s) receives the original exception
in RAX and the selector in RDX. Changing only the selector changes the guest
exit from 73 to 74. This uses the existing Objective-C catch-all frame registration.
The next import, `___cxa_atexit`, is a process destructor registration in the
[pinned libc++abi's thread-exit manager](https://github.com/darlinghq/darling-libcxxabi/blob/e39adff5ef119bc52e66290a87b19c2459fd494e/src/cxa_thread_atexit.cpp#L92-L145).
The [two-image exit fixture](../cxa-atexit/) registers callbacks from initializers,
`main` and a destructor. It verifies the exact output on selective finalization,
return from `main` and guest `exit(73)`. Run `ctest --test-dir "$BUILD" -R '^libsystem\.cxa-atexit$' -V`.
The [pinned Libc](https://github.com/darlinghq/darling-Libc/blob/47cb739db04b209e0f6d981dbaaadc3f685dc363/stdlib/FreeBSD/atexit.c#L188-L319)
provides the registration and drain order; MacCompat owns its list per launch.
The next import was `_aligned_alloc`. The pinned Intel [libmalloc validation](https://github.com/darlinghq/darling-libmalloc/blob/8cfc162ed4445e56afdad5a4d49c47b9a810cfd0/src/malloc.c#L1723-L1767)
requires a power-of-two alignment of at least eight and a size divisible by it.
The [launcher fixture](../macho_launch_app.c) checks the pointer and Darwin
errno through libSystem. No allocator-zone implementation was imported.
The next binding stops were `_dlopen`, `_fprintf`, then `_pthread_cond_broadcast`.
Separate Intel fixtures exercise [lookup in already loaded images](../dlopen-noload/)
and [formatted diagnostic output](../formatted-output/).

In the pinned [libc++abi guard implementation](https://github.com/darlinghq/darling-libcxxabi/blob/e39adff5ef119bc52e66290a87b19c2459fd494e/src/cxa_guard_impl.h#L318-L384),
an acquiring thread waits in a predicate loop. Release and abort unlock the static
mutex before broadcasting to waiters. The Intel binary imports `_pthread_cond_wait$NOCANCEL`
for that loop. The [waiter fixture](../pthread-cond/main.c) exercises those four
libSystem operations on static Intel objects, with two workers, one broadcast after
unlock, and a second round in which both workers have to wait again. Run it with:

```sh
ctest --test-dir "$BUILD" -R '^libsystem\.pthread-cond$' -V
```

The next import was `_pthread_key_create`. The pinned libc++abi creates a
dynamic key with `run_dtors` as its destructor and sets its value to the
address of the key. The callback drains a list in the exiting thread's TLV.
[Darling libpthread](https://github.com/darlinghq/darling-libpthread/blob/a19a89daeb2dcc26bf98287830bbae15cf5d1277/src/pthread_tsd.c)
uses a Darwin pthread object, `%gs` slots and its own thread list. MacCompat
implements the public dynamic-key operations using its resident thread-exit
hook; it does not import that code or provide the private TSD layout.

Run `ctest --test-dir "$BUILD" -R 'libsystem\.pthread-key|macho-inspector\.thread-exit' -V`.
The [Intel fixture](../pthread-key/main.c) uses two native workers: its guest
destructors see their own mutated TLV, read their key as null, and reinstall a
new value on each pass. After joining the workers, guest `main` verifies the
two callback traces (`ABCD` and `abcd`), key deletion/reuse and exhaustion.
The [shutdown guest](../pthread-key/shutdown.c) returns from `main` with a key
destructor waiting for a process exit handler. That handler and a second one
registered by the worker both run before the launcher returns.

The next libc++abi import, `_pthread_mach_thread_np`, maps an Intel pthread
handle to a 32-bit thread name. The guard uses that name to distinguish a
recursive initializer from a contending thread. The [identity guest](../pthread-key/identity.c)
checks the self pointer, writable cleanup-stack slot and both directions of
lookup for three live threads. Names stay valid through a thread's exit destructors and
stop resolving once the host thread is exiting or the launch ends. As in [Darling's pthread
lookup](https://github.com/darlinghq/darling-libpthread/blob/a19a89daeb2dcc26bf98287830bbae15cf5d1277/src/pthread.c#L954-L979),
looking up a name does not acquire a reference. MacCompat supports identity
and reverse lookup; the names cannot send Mach messages or control a thread.

The pinned libc++abi demangler imports `snprintf` for `%af`, `%a` and `%LaL`.
The [bounded-format guest](../formatted-output/snprintf.c) checks the promoted `float`,
`double` and stack-passed Intel `long double`, including the full return length after truncation.
The [syslog guest](../syslog/message.c) exercises libc++abi’s two `LOG_ERR` diagnostics
for inconsistent C++ type visibility using `_syslog$DARWIN_EXTSN`. With the
[allocating formatter](../formatted-output/vasprintf.c) provided, both unchanged
Swift guests reached libc++'s repeated classic binds. The [weak-import fixture](../weak-import/)
checks that a weak bind supersedes the ordinary write without hiding a missing ordinary
import. Compare the normalized slots of the actual library with LLVM:

```sh
scripts/compare-dyld-info.py "$BUILD/bin/macho-inspect" "$(command -v llvm-objdump-21)" \
    "$ROOT/usr/lib/libc++.1.dylib"
```

The pinned library matches on 1,810 remaining rebase locations and 400 bound slots,
including 10 classic weak binds. The [export-prefix fixture](../export-prefix/)
checks a linker encoding used by libc++abi for `__Znwm` and other prefix names.
The next missing data import was `___stdinp`. With [Darwin stdin and stdout](../run_stderr_fixture.sh) and the [C-locale width and case mappings](../ctype-locale/) bound, the two guests exit 1 during strict binding:
`libc++.1.dylib: missing strong import ___maskrune_l from host image /usr/lib/libSystem.B.dylib`.
Neither reached initializers or `LC_MAIN`, ran `DtorsManager`, or returned a string length.

## Runtime layout

```text
$ROOT/StringGuest
$ROOT/usr/lib/swift/libswiftCore.dylib
$ROOT/usr/lib/libc++.1.dylib
$ROOT/usr/lib/libc++abi.dylib
```

For a standalone executable `macho-run` looks for absolute guest install names
under the executable's directory. Use files, or symlinks whose targets remain
inside that directory. Do not put guest libraries in the host's `/usr/lib`.

For the **original discovery guest** linked to `@loader_path/libswiftCore.dylib`,
place the same Swift dylib directly beside the guest instead. Its `LC_MAIN`
entry receives `argc` as the integer to convert. Its positive exit status
would be the UTF-8 length, so distinguish an actual `guest main returned` log
from a launcher error with the same shell status.
