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

## Status: the adapter exists and runs Mach-O guests

Built with `-DLOGIC_GNUSTEP=ON` (off by default; it links the system
`libgnustep-base` and GCC `libobjc`):

```sh
cmake --preset asan -B build/asan-gnustep -DLOGIC_GNUSTEP=ON -DLOGIC_TEST_GUEST_INITIALIZERS=ON
cmake --build build/asan-gnustep
ctest --test-dir build/asan-gnustep
build/asan-gnustep/bin/macho-run-gnustep PATH/TO/App.app/Contents/MacOS/App
```

* `src/objc/gnu/adapter.cpp` implements the commit seam on the GNU runtime:
  class conversion with `objc_allocateClassPair`, ivar layout checked
  against the compiled offsets before anything is registered, selector,
  protocol and class reference rewriting, categories, `+load`, and the
  libobjc entry points mapped onto GNUstep messages and GCC's property
  helpers. Staging and the assembly messengers are shared with the
  standalone runtime.
* `objc-gnustep.fixture` runs the compiled ARC program
  (`tests/fixtures/macho_objc_darwin_app.m`) on it in both fixup encodings.
  The program additionally calls GNUstep's `NSBundle`, `NSString`, `NSArray`
  and `NSMutableArray` and has a collection own one of its objects. The 18
  metadata corruptions are rejected with nothing registered. 7/7 pass
  under ASan+UBSan with leak detection.
* The Foundation host image is generated from the runtime's class list.
  `src/appkit/gnustep_appkit.cpp` adds the AppKit pieces listed in
  [host-frameworks.md](host-frameworks.md#appkit-on-the-gnu-runtime).
* The [independent launcher](independent-gui-app.md) runs to its own
  `terminate:` and exits 0.

Things learned about GCC's runtime while doing this:

* `class_replaceMethod` replaces an inherited method in the superclass that
  defines it, and crashes on a class under construction. The adapter adds a
  method and, if the class itself already has one, sets that method's
  implementation.
* Protocols cannot be created at run time. The adapter builds protocol
  objects in the runtime's module-ABI layout; conformance checks work
  because they compare names. `objc_getProtocol` does not find them.
* A selector registered with types is a different pointer from the untyped
  one. Guest references are untyped; a method GNUstep calls with a typed
  selector receives that pointer as `_cmd`.
* Two allocations inside `libobjc` are reported by LeakSanitizer: class
  tree nodes at library load and a copy of each added method's name.
  `tests/lsan-gnu-runtime.supp` suppresses those two functions only.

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

1. Vendor GNUstep base and the runtime under `third_party/` and make this
   the default build, so the GNUstep tests run in every configuration.
2. Add what the GCC runtime lacks: zeroing weak references, associated
   objects, constant strings and blocks.
3. Probe GNUstep gui and back, then decide whether AppKit is GNUstep's or
   the few classes in `gnustep_appkit.cpp` grown on the project's own
   window backend.
4. Port ColorWindow to this path and remove the fixture registry and, if no
   longer needed, the standalone runtime.
