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

## Evidence for C

`tests/integration/gnustep_foundation_probe.cpp` (CMake option
`LOGIC_GNUSTEP_PROBE`, off by default) is compiled by the project's GCC with
the project's warning flags. It contains no Objective-C. It links Ubuntu's
`libgnustep-base.so.1.31` (1.31.1) and GCC's `libobjc.so.4` and uses only
the runtime's C API (`objc_msg_lookup`, `objc_allocateClassPair`,
`class_addIvar`, `class_addMethod`). All three tests pass:

* The independent launcher's delegate computation, message for message
  (`pathComponents`, `count`, `subarrayWithRange:`, `pathWithComponents:`),
  turns `/Applications/Example.app/Contents/Library/LoginItems/Helper.app`
  into `/Applications/Example.app`. `+[NSBundle mainBundle]` and
  `-bundlePath` answer.
* A class created at run time as a subclass of GNUstep's `NSObject`, the
  way a guest class would be registered, has instance size 16 and its ivar
  at offset 8. That is the layout clang assumes when it fixes ivar offsets
  for `NSObject` subclasses at compile time. Its methods are plain C
  functions, as guest implementations are. An `NSArray` retains it, pools
  release it, and its `-dealloc` override runs exactly once.
* The runtime lists 535 classes by name, including `NSDictionary`,
  `NSNotificationCenter`, `NSUserDefaults`, `NSRunLoop`,
  `NSKeyedUnarchiver`, `NSFileManager` and `NSThread`. A host image's
  `_OBJC_CLASS_$_…` table can be generated from that list.

```sh
cmake --preset dev -B build/gnustep-probe -DLOGIC_GNUSTEP_PROBE=ON
cmake --build build/gnustep-probe --target gnustep-foundation-probe
ctest --test-dir build/gnustep-probe -R gnustep-foundation.probe
```

This shows the host side is workable. It does not yet show a Mach-O guest
running on it.

## Decision

Foundation behavior will come from GNUstep base through an adapter (option
C). No more Foundation classes will be hand-written; the four declared
placeholder classes go away when the adapter lands. AppKit is decided the
same way once GNUstep gui and back have been probed: they are not installed
on the development host, and the alternative is the project's own AppKit on
the SDL backend.

The existing seam is kept. `src/objc/darwin/image.cpp` (validated staging of
Apple metadata) and `messenger.S` are shared. The adapter is a second
implementation of `detail::commit_image`, the three lookup functions the
messengers call, and the libobjc entry points. The standalone runtime in
`runtime.cpp` stays as the dependency-free implementation for unit tests
until the adapter passes the same compiled fixture
(`tests/fixtures/macho_objc_darwin_app.m`); whether to keep both is decided
then.

## Adapter design

* **Class identity.** A guest class record is converted into a runtime
  class with `objc_allocateClassPair`. Its address differs from the record,
  so `__objc_classrefs`, `__objc_superrefs`, category targets and
  superclass fields are mapped from record to class during registration.
  Host classes are exported at their runtime addresses.
* **Selectors.** Selector references are rewritten to `sel_registerName`
  results. Guest code never looks inside a selector.
* **Ivars.** Added with `class_addIvar` in declared order; the resulting
  offsets are written to the guest's offset variables and must equal the
  compiled ones, since clang may have used constants.
* **Messengers.** `objc_msgSend` calls `objc_msg_lookup`;
  `objc_msgSendSuper2` uses the mapped current class's superclass.
  Forwarding then comes from GNUstep's hook.
* **Ownership.** `objc_retain`, `objc_release` and `objc_autorelease` send
  the messages; pool push and pop create and drain `NSAutoreleasePool`.
* **Still to write:** zeroing weak references and associated objects (the
  GCC runtime has neither), `.cxx_destruct` if GNUstep does not call it for
  this runtime, constant strings (`___CFConstantStringClassReference` as an
  `NSString` subclass over the Apple literal layout), protocols, blocks,
  exceptions and unwinding through Mach-O frames.

## Risks and open points

* GNUstep is not Apple's Foundation. Behavior differs in places and some
  newer API is missing; each gap shows up as an unrecognized selector or a
  wrong result and needs a category or a fix. Nothing here has been compared
  with macOS.
* Toll-free bridging with CoreFoundation is unsolved. GNUstep corebase
  exists but is incomplete.
* `AGENTS.md` requires vendored dependencies and offline builds. The probe
  uses system packages and is opt-in for that reason. Product use needs
  GNUstep base vendored under `third_party/` with its notices, and an
  Objective-C compiler to build it (GCC's `gobjc`, which is not installed,
  or clang). The library sources state LGPL; the Ubuntu package's copyright
  file also lists GPL (tools), Expat and Apache-2.0 parts. Per-file terms
  must be recorded at import.
* Swift, which Logic uses, is outside every option here.

## Next steps

1. Implement the adapter behind the existing seam and run the compiled
   Objective-C fixture on it, in both fixup encodings, under the sanitizers.
2. Generate the Foundation host image from the runtime's class list and run
   the unmodified launcher on it up to nib loading.
3. Probe GNUstep gui and back the same way, including whether its nib
   loading can take a NIBArchive, then decide AppKit.
4. Vendor what is adopted and move the probe into the normal test suite.
