# Where Foundation and AppKit behavior comes from · 2026-12-05

## Direction from the project owner

Three instructions on 2026-12-05: GNU Objective-C and similar code may be
used as source or as a library; any open-source licence is acceptable as
long as its terms are followed; and the choice should favor the
best-architected result that is also the fastest to implement.

## Options

| | Approach | Cost before the first real Foundation call works |
|---|---|---|
| A | Write each needed class in C++ on the [Darwin-layout runtime](host-frameworks.md) | None, but every method of every class is new code. Logic imports 246 Foundation and 359 AppKit symbols and messages far more. |
| B | Compile an existing Foundation and AppKit (Darling's, Cocotron, GNUstep) as guest Mach-O libraries | A libSystem with the C library, pthread and libdispatch surfaces and Darwin struct layouts, Darwin headers, and a Mach-O cross toolchain in the build. This is most of what Darling itself is. |
| C | Use a native Linux Foundation (GNUstep base on the GNU Objective-C runtime) and adapt Apple-ABI guests onto it | An adapter that registers guest classes with that runtime and rewrites guest references. The frameworks use glibc directly, so no libSystem is needed for them. |

## Decision and status

Foundation is GNUstep base running on the GNUstep Objective-C runtime
(libobjc2), reached by Apple-ABI guests through an adapter (option C). Both
are [vendored](../../third_party/README.md) and built offline by default
(`LOGIC_GNUSTEP=ON`). No Foundation class is hand-written. AppKit is still to
be decided once GNUstep gui and back have been probed; the alternative is
growing the project's own AppKit on its window backend.

The first version of the adapter ran on Ubuntu's `libgnustep-base` with
GCC's `libobjc`. That runtime lacked run-time protocols, a usable
`class_replaceMethod`, block classes, weak references and associated
objects, and leaked in two places, so each needed a workaround. libobjc2
provides all of them and the ARC entry points natively, and it is the
runtime GNUstep recommends, so the adapter was moved to it and the
workarounds deleted. Neither needs a Darwin C library underneath.

```sh
cmake --preset asan -B build/asan-guest-fixture -DLOGIC_TEST_GUEST_INITIALIZERS=ON
cmake --build build/asan-guest-fixture
ctest --test-dir build/asan-guest-fixture
build/asan-guest-fixture/bin/macho-run-gnustep PATH/TO/App.app/Contents/MacOS/App
```

What exists:

* `src/objc/gnu/runtime_api.hpp` is the only file that includes the
  runtime's headers. `src/objc/gnu/adapter.cpp` implements the commit seam:
  guest classes are created with `objc_allocateClassPair`, their ivar
  layout is checked against the compiled offsets before anything is
  registered, and selector, protocol and class references are rewritten.
  Staging and validation of Apple metadata are shared with the standalone
  runtime.
* Guests bind most of libobjc directly to the runtime's own functions:
  `objc_msgSend`, `_stret` and `_fpret`, retain, release, autorelease and
  the return-value calls, pools, `objc_storeStrong`, weak references,
  property accessors, associated objects, `objc_sync_enter`/`exit`. The
  project's assembly serves `objc_msgSend_fp2ret` and the four super
  messengers, which the runtime does not export in Apple's form.
* libSystem's block symbols are the runtime's block classes and functions,
  which use the Apple block layout.
* `___CFConstantStringClassReference` is an `NSString` subclass registered
  at run time over the layout clang emits for `@"…"` literals (8-bit and
  UTF-16), with inert ownership methods.
* The Foundation host image is generated from the runtime's class list.
* `___objc_personality_v0` and `__Unwind_Resume` are exported as hard
  errors: nothing can unwind through guest frames.

Evidence, all in the default build:

* `gnustep-foundation.probe`: GCC-compiled C++ with no Objective-C runs the
  independent launcher's Foundation call sequence and registers a run-time
  subclass of `NSObject` (instance size 16, ivar at offset 8) that
  collections and pools own correctly.
* `objc-gnustep.fixture`: the compiled ARC program
  (`tests/fixtures/macho_objc_darwin_app.m`) in both fixup encodings. Beyond
  the runtime checks it uses `NSBundle`, `NSString`, `NSArray`,
  `NSMutableArray` and `NSMutableDictionary`; string literals as dictionary
  keys equal to built strings; a static block, a heap block capturing an
  object, a `__block` variable; `__weak` references cleared on
  deallocation; an associated object released with its owner; nested
  `@synchronized`. The 18 metadata corruptions are still rejected with
  nothing registered.
* `gnustep-appkit.nib-application` and the
  [independent launcher](independent-gui-app.md), which exits 0.
* Two scratch faults in the release build were caught by that program: a
  literal reporting one character too many failed its length check, and an
  `objc_initWeak` that only stored the pointer crashed at the weak check.
  Binding the static block class to the stack block class was not noticed;
  the program does not test block class identity.
* These pass under ASan+UBSan with leak detection and no suppression, in
  release, and under TSan with one suppression: TSan reports lock-order
  inversions inside libobjc2 between its selector-table and runtime locks
  (`tests/tsan-gnustep.supp`, limited to lock-order reports in that library).

## What the adapter still lacks

* Exceptions: `@throw`, `@try` and C++ exceptions cannot cross guest frames.
  `objc_exception_throw` is not exported.
* Protocol method lists are not transferred, so protocol introspection of
  guest protocols is empty. Property and ivar introspection of guest
  classes shows only what `class_addIvar` records.
* `objc_unsafeClaimAutoreleasedReturnValue` is treated as
  `objc_retainAutoreleasedReturnValue`.
* Toll-free bridging: a string literal is an `NSString`, but there is no
  CoreFoundation.
* Swift metadata is rejected.

## Risks and open points

* GNUstep is not Apple's Foundation. Behavior differs in places and some
  newer API is missing; each gap shows up as an unrecognized selector or a
  wrong result. Nothing here has been compared with macOS.
* The vendored libraries are compiled by clang because the host GCC has no
  Objective-C front end. `AGENTS.md` names GCC as the compiler of record;
  that still holds for all project code.
* The GNUstep configuration file path is compiled in as
  `<build>/gnustep/etc/GNUstep.conf`, so a build tree is not relocatable.
* gnustep-base is built without TLS, `NSURLSession`, XSLT, zeroconf and
  libdispatch.
* Swift, which Logic uses, is outside every option here.

## Next steps

1. Probe GNUstep gui and back, then decide whether AppKit is GNUstep's or
   the few classes in `src/appkit/gnustep_appkit.cpp` grown on the project's
   own window backend.
2. Port ColorWindow and `macho-run` to this path, then remove the fixture
   registry and the standalone runtime if nothing else needs them.
3. Give the application an event loop and build menus and windows from nibs.
4. Unwinding through guest frames, then exceptions.
