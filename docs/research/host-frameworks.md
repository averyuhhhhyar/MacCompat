# Host-implemented system images and the Darwin-layout runtime · 2026-12-05

## Why this exists

The [first independent application](independent-gui-app.md) could not be
served by the earlier Objective-C registry: that registry holds 16 classes
and 64 objects behind opaque handles, accepts 14 fixed type encodings and
only a guest-defined root class or one `NSView` subclass. A compiled
`KYAAppDelegate : NSObject <NSApplicationDelegate>` cannot be represented in
it, and neither can anything larger. System images also had to be Mach-O
thunk libraries cross-linked by a test script, one callback slot per function.

Two mechanisms replace that for unmodified applications. The earlier
registry and the Mach-O fixture providers still run the ColorWindow tests
unchanged; they are to be migrated and then removed.

## Host images

`macho::HostImage` (`include/logic_compat/macho/binding.hpp`) is an install
name plus a table of symbol name, host address and size. `bind_graph`
accepts a list of them. A load command whose path equals a host image's
install name is bound straight to those addresses when no file for that path
exists under the dependency root; a file under the root still wins, which is
what keeps fixture roots working. A host image has no mapping, dependencies
or initializers. A bind addend must stay inside the declared size, and a
symbol of size zero accepts only a zero addend.

Because Darwin and Linux share the System V x86_64 calling convention, a
guest call lands directly in a GCC-compiled function. No cross-compiler is
needed to produce the product's system images. `macho::text_stub` renders a
host image as a TAPI v4 `.tbd`, so test programs link against exactly the
symbols the launcher provides.

`runtime::host_images()` currently offers:

| Install name | Contents |
|---|---|
| `/usr/lib/libobjc.A.dylib` | The runtime below: 52 symbols |
| `/usr/lib/libSystem.B.dylib` | `dyld_stub_binder` only, which aborts if reached |
| Foundation | `NSBundle`, `NSString` as declared classes |
| AppKit | `NSApplication`, `NSWorkspace` as declared classes; `NSApplicationMain` |

A declared class has `NSObject`'s behavior and nothing else. It lets a class
reference bind; any other message stops with the unrecognized-selector
diagnostic. `NSApplicationMain` reads the bundle's `Info.plist` and then
fails explicitly: it has no nib loader and no run loop.

`macho-run` binds with these images. If the resulting graph uses any of
them it calls `runtime::run_main`; otherwise it takes the earlier fixture
path.

## Runtime

`src/objc/darwin/` implements the 64-bit Darwin object model
(`include/logic_compat/objc/darwin.hpp`). A compiled class record is the
class object: `isa` at 0, superclass at 8, 16 runtime-owned bytes, and the
data pointer, which the runtime never changes. Host classes are built in the
same shape in static storage, so their addresses can be exported as
`_OBJC_CLASS_$_…` symbols and used as superclasses by guest classes.
Selectors are interned C strings, as on macOS.

* **Registration** (`register_image`) stages an image completely before
  publishing anything: selector references, protocols and protocol
  references, classes with absolute or relative method lists, ivars and
  adopted protocols, and categories. Every pointer is checked against the
  image's own segments with the required protection. Classes are ordered
  superclass first; a superclass outside the image must already be
  registered. Ivar offsets slide when the registered superclass is larger
  than the one the class was compiled against. `+load` runs after
  publication, classes before categories. Swift class records are rejected.
* **Dispatch** is `src/objc/darwin/messenger.S`: `objc_msgSend`, `_stret`,
  `_fpret`, `_fp2ret`, `objc_msgSendSuper`, `objc_msgSendSuper2` and their
  `_stret` forms. Each saves the six integer argument registers, RAX, R10
  and XMM0–7, calls the C++ lookup and tail-calls the implementation. Nil
  receivers return zero in RAX, RDX, XMM0, XMM1 or the x87 stack and leave
  structure storage untouched. `+initialize` runs once per class,
  superclass first, before the first message; other threads wait for it.
* **Ownership** keeps extra owners in a side table. `objc_retain`,
  `objc_release` and `objc_autorelease` dispatch the corresponding messages,
  so overrides are honored. The last release sends `-dealloc`; `NSObject`'s
  runs each class's `.cxx_destruct` and frees the object. Autorelease pools
  are per thread; a thread's leftover objects are released when it exits.
* **`NSObject`** has 24 instance and 14 class methods (allocation,
  ownership, class queries, `respondsToSelector:`, `conformsToProtocol:`,
  `performSelector:` forms, copying through `copyWithZone:`).
* **Entry points** also cover the ARC return-value calls (implemented as
  plain retain or autorelease, without the caller handshake),
  `objc_storeStrong`, `objc_alloc`, `objc_alloc_init`, the `objc_opt_*`
  calls, property accessors and `objc_copyStruct`, and basic class and
  selector queries.

An unimplemented message prints `-[Class selector]: unrecognized selector
sent to instance 0x…` (or `+[…]` for a class) and aborts. With declared
classes this is the tracing mechanism: the first framework behavior an
application needs is named when it is reached.

### Not implemented

Weak references, associated objects, `@synchronized`, exceptions,
forwarding and dynamic method resolution, property and protocol-method
introspection, tagged pointers, Swift metadata, class disposal and image
unloading. None of the corresponding symbols is exported, so an image that
imports one fails at bind time with the symbol's name. There is no method
cache in the messenger: every send takes the runtime mutex. Arguments in
YMM or ZMM registers are not preserved across the lookup. Host classes have
a zero data pointer. Nothing has been compared with a native macOS runtime.

## Evidence

* `tests/unit/objc_darwin_test.cpp`: 14 tests on host-defined classes
  (class links, dispatch, struct, floating-point and stack arguments, nil,
  super sends, `+initialize` order, ownership and pools, thread-exit drain,
  property accessors, optimized entry points, method replacement, four
  threads sharing an object, and five fatal diagnostics). They pass in the
  dev, ASan+UBSan, TSan, release-with-debug-information and release builds.
* `tests/fixtures/macho_objc_darwin_app.m` is an SDK-free ARC program
  compiled by clang 21 for `x86_64-apple-macos13`: `NSObject` subclasses
  with ivars, atomic and nonatomic properties, protocols, a category, a
  second root class, `+load`, `+initialize`, super sends, a 32-byte struct
  return, `long double`, nine integer arguments and ARC teardown through
  `.cxx_destruct`. `objc-darwin.fixture` links it twice, with chained
  fixups and relative method lists and with dyld-info opcodes and absolute
  lists, against generated text stubs. Both return 0 under ASan+UBSan with
  leak detection. A second registration of either image is rejected.
* A scratch runtime that skipped `.cxx_destruct` made both programs fail at
  the ARC teardown check (the fixture's line 248) in the release build.
* The same test corrupts 18 different metadata fields in the mapped image
  (15 where the method lists are read-only). Each is rejected with the
  expected code and message, and no class of the image is registered.
* The unmodified KeepingYouAwake Launcher run is recorded in the
  [application trace](independent-gui-app.md#what-maccompat-does-with-it-today).
* In the release build on the development host, one thread measured 6.8 ns
  per send and 26 ns per retain/release pair (20 million sends).

One compiler behavior mattered while writing the fixture: clang fixes the
ivar offsets of a class at compile time when its superclass chain reaches a
class named `NSObject` through implementations in the same file. The
fixture's `NSObject` declaration therefore includes the `isa` ivar. Ivar
sliding is still needed for subclasses of host classes that have ivars, and
is not yet exercised by a compiled fixture.

## AppKit on the GNUstep runtime

Foundation is the vendored GNUstep base (see the
[framework strategy](framework-strategy.md)); `macho-run-gnustep` uses it, and
`src/appkit/gnustep_appkit.cpp` registers these classes at run time through
the runtime's C API. Nothing else of AppKit exists on this path.

| Symbol | Behavior |
|---|---|
| `NSApplication` | `+sharedApplication` (one instance of the receiving class), `-setDelegate:` (unretained), `-delegate`, `-run`, `-terminate:` |
| `NSWorkspace` | `+sharedWorkspace`; `-launchApplication:` logs the path and returns `NO` |
| `NSApp` | The shared application, set by `+sharedApplication` |
| `NSApplicationMain` | Reads the bundle metadata, creates the principal class's shared application, loads `NSMainNibFile`, then sends `-run` |

`-run` sends `applicationWillFinishLaunching:` and
`applicationDidFinishLaunching:` to the delegate, posts both notifications
to the default center, and returns: there is no event loop, so an
application that does not terminate during launch ends with a failure
status. `-terminate:` asks `applicationShouldTerminate:` (passing the
application), sends `applicationWillTerminate:` and calls `exit(0)`.

The main nib must be a single NIBArchive file in `Contents/Resources`,
`Base.lproj` or `en.lproj`. `parse_nib_archive`
(`include/logic_compat/appkit/nib_archive.hpp`) validates the whole file.
The loader instantiates `NSCustomObject` and `NSClassSwapper` entries
(`[[Class alloc] init]`; the owner and `NSApplication` proxies are the
existing objects; a class that does not exist yields nil with a warning),
connects outlet connectors through `set<Label>:`, and sends `awakeFromNib`.
Menus, windows and views are not created; connections that involve them are
skipped and counted in a warning. A substituted class that is not a subclass
of the original, a missing setter, or a malformed file fails the load.
The behavior follows the pinned Cocotron `nib.subproj` sources (MIT) for
custom objects, class swapping and outlets; no code was copied.

Tests: `nib-archive.unit` (parser, 17 malformed files), a libFuzzer target
seeded with the independent launcher's nib (1,000,000 runs in 26 s, no
finding), and `gnustep-appkit.nib-application`, which runs an SDK-free
application bundle with a generated nib to `terminate:` and checks five
failing nibs.

## Sources and licences

The layouts are the ones already recorded from the pinned Apple objc4
sources in [darling-reuse.md](darling-reuse.md) (APSL 2.0, facts only) and
were checked against what clang 21 emits. No runtime source was imported.

On 2026-12-05 the project owner stated that any open-source licence may be
used provided its terms are followed, and suggested the GNU Objective-C
runtimes. How the candidates fit, from repository metadata only (per-file
terms must be verified before anything is imported):

| Source | Licence (repository level) | Fit |
|---|---|---|
| GCC `libobjc`, [GNUstep libobjc2](https://github.com/gnustep/libobjc2) | GPL-3 with runtime exception; MIT | They implement the GNU ABIs. A Mach-O guest carries Apple-ABI metadata and calls Apple entry points, so neither can serve it directly. libobjc2 is a reference for forwarding, weak tables, associated objects and `@synchronized`. |
| [GNUstep base](https://github.com/gnustep/libs-base), [gui](https://github.com/gnustep/libs-gui), [back](https://github.com/gnustep/libs-back) | LGPL for the libraries by GNUstep convention; GitHub reports GPL for the repositories | A Foundation and AppKit written in Objective-C. They would have to be compiled by clang for the Apple runtime as guest Mach-O libraries. Not tried. |
| [darling-foundation](https://github.com/darlinghq/darling-foundation), [darling-cocotron](https://github.com/darlinghq/darling-cocotron) | LGPL-2.1; MIT | Already built as Mach-O for Darling on top of Apple's runtime and libSystem. |
| [darling-objc4](https://github.com/darlinghq/darling-objc4), darling-corefoundation | APSL 2.0 | Usable as separately loaded guest libraries. The FSF lists APSL 2.0 as incompatible with the GPL, so they cannot be linked into the GPL-3 launcher itself. |

Every guest-library option needs a libSystem host image with a real C
library surface and Darwin headers first. A later probe found a cheaper
route: [use GNUstep natively behind an adapter](framework-strategy.md).
That is now implemented and vendored. The standalone runtime and declared
classes described at the top of this file remain only behind `macho-run`
and the unit tests until ColorWindow is ported.
