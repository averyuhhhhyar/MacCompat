# Where Foundation and AppKit behavior comes from · 2026-12-05

## Direction from the project owner

Three instructions on 2026-12-05: GNU Objective-C and similar code may be
used as source or as a library; any open-source licence is acceptable as
long as its terms are followed; and the choice should favor the
best-architected result that is also the fastest to implement.

## Options

| | Approach | Cost before the first real Foundation call works |
|---|---|---|
| A | Write each needed class in C++ on a project-owned runtime (tried first, since removed) | None, but every method of every class is new code. Logic imports 246 Foundation and 359 AppKit symbols and messages far more. |
| B | Compile an existing Foundation and AppKit (Darling's, Cocotron, GNUstep) as guest Mach-O libraries | A libSystem with the C library, pthread and libdispatch surfaces and Darwin struct layouts, Darwin headers, and a Mach-O cross toolchain in the build. This is most of what Darling itself is. |
| C | Use a native Linux Foundation (GNUstep base on the GNU Objective-C runtime) and adapt Apple-ABI guests onto it | An adapter that registers guest classes with that runtime and rewrites guest references. The frameworks use glibc directly, so no libSystem is needed for them. |

## Decision and status

Foundation is GNUstep base running on the GNUstep Objective-C runtime
(libobjc2), reached by Apple-ABI guests through an adapter (option C). AppKit
is GNUstep gui with GNUstep back's X11 server and cairo graphics. All are
[vendored](../../third_party/README.md) and built offline by default. No
Foundation or AppKit class is hand-written.

### Why GNUstep gui, and what that changes

A probe built gui 0.33 and back 0.33 on the vendored runtime and ran a
host-compiled window program under Xvfb: the view hierarchy, display
machinery, event loop and window server integration worked unchanged.
Hand-growing AppKit classes through the runtime's C API, which is what the
previous step did for `NSApplication` and `NSWorkspace`, cannot reach the
hundreds of classes real applications use.

This departs from two expectations in `AGENTS.md`, on the strength of the
owner's later instruction to prefer reuse:

* Windows and events go through GNUstep back's X11 server, not SDL. The
  project's SDL window backend has been removed; the vendored SDL source is
  kept, unused, until the owner confirms this direction.
* Drawing goes through cairo, not the project's renderer. The CoreGraphics
  functions guests call are thin calls onto GNUstep's graphics-context
  operators (`compat/appkit/gnustep/coregraphics.m`), so they work with any
  GNUstep backend. GNUstep's Opal (CoreGraphics on cairo) and its `opal`
  backend are the candidate for real CoreGraphics breadth and have not been
  tried.

Costs found by the probe and handled in `compat/appkit/gnustep/` (Objective-C,
compiled by clang into `liblogic_appkit_support.so` with the project's
warning flags):

* GNUstep starts a `gdnc` daemon for distributed notifications and would
  start other applications from `NSWorkspace`. Both are contained: distributed
  notifications are delivered within the process, and every workspace launch
  is refused with a log line.
* It writes per-user state under `~/GNUstep`. Guests get a home directory of
  their own (`LOGIC_COMPAT_HOME`, else `$XDG_STATE_HOME/logic-compat`, else
  `~/.local/state/logic-compat`) through `GNUSTEP_HOME`.
* It reads the process arguments as documents to open. The launcher gives
  Foundation the guest's arguments.
* `-[NSEvent keyCode]` was the X keycode; it now reports the macOS virtual key
  code of the same physical key for the common keys.
* `-[NSGraphicsContext CGContext]` returns the context itself, which is what
  the CoreGraphics functions take.
* The pasteboard server `gpbs` is not contained yet; nothing tested starts it.
* gui needs libtiff, and back needs Xt and Xmu, as new build prerequisites.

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
build/asan-guest-fixture/bin/macho-run PATH/TO/App.app/Contents/MacOS/App
```

What exists:

* `compat/objc/host/include/logic_compat/objc/gnu/runtime_api.hpp` is the only
  C++ bridge header that includes the runtime's headers.
  `compat/objc/gnu/adapter.cpp` implements the commit seam:
  guest classes are created with `objc_allocateClassPair`, their ivar
  layout is checked against the compiled offsets before anything is
  registered, and selector, protocol and class references are rewritten.
  Staging and validation of Apple metadata are in `compat/objc/darwin/image.cpp`.
* Guests bind most of libobjc directly to the runtime's own functions:
  retain, release, autorelease and the return-value calls, pools,
  `objc_storeStrong`, weak references, property accessors, associated
  objects, `objc_sync_enter`/`exit`. The project's assembly
  [answers nil receivers with Darwin's contract](host-frameworks.md#objective-c)
  before jumping to the runtime's messengers, and serves the four super
  messengers, which the runtime does not export in Apple's form.
* libSystem's block symbols are the runtime's block classes and functions,
  which use the Apple block layout.
* `___CFConstantStringClassReference` is an `NSString` subclass registered
  at run time over the layout clang emits for `@"…"` literals (8-bit and
  UTF-16), with inert ownership methods.
* Foundation and AppKit are host images backed by the native libraries: a
  guest's C symbol is looked up in the library with `dlsym` (only symbols
  the library itself defines) and a class symbol in the runtime. Text stubs
  for linking test programs are generated from the libraries' ELF exports.
* Overriding methods are registered with the type encoding of the method
  they override. libobjc2 dispatches on selector name and encoding together,
  and Apple's compiler spells `BOOL` and struct names differently, so without
  this a framework's typed send kept reaching the framework's own method.
  A remaining mismatch (a delegate method the framework calls) is accepted
  silently.
* `NSApplicationMain` selects the principal class and hands its main nib to
  GNUstep. The [NIBArchive adapter](host-frameworks.md#appkit) feeds parsed
  records to GNUstep's existing keyed decoders and object-data container.
* `___objc_personality_v0` and `__Unwind_Resume` are exported as hard
  errors: nothing can unwind through guest frames.

Evidence, all in the default build:

* `foundation.probe`: GCC-compiled C++ with no Objective-C runs the
  independent launcher's Foundation call sequence and registers a run-time
  subclass of `NSObject` (instance size 16, ivar at offset 8) that
  collections and pools own correctly.
* `objc.fixture`: the compiled ARC program
  (`tests/fixtures/macho_objc_darwin_app.m`) in both fixup encodings. Beyond
  the runtime checks it uses `NSBundle`, `NSString`, `NSArray`,
  `NSMutableArray` and `NSMutableDictionary`; string literals as dictionary
  keys equal to built strings; a static block, a heap block capturing an
  object, a `__block` variable; `__weak` references cleared on
  deallocation; an associated object released with its owner; nested
  `@synchronized`. The 18 metadata corruptions are still rejected with
  nothing registered.
* `appkit.window`: an SDK-free AppKit program
  (`tests/fixtures/macho_appkit_window_app.m`) with an `NSView` subclass that
  has ivars, linked in both fixup encodings. A separate X11 client finds its
  320 × 200 window, reads all 64,000 pixels of the four quadrants drawn with
  CoreGraphics calls (a clip, save and restore, and a half-alpha fill),
  sends Space and reads the repainted frame (scaled and translated clips),
  then sends `WM_DELETE_WINDOW`; the application ends through
  `applicationShouldTerminateAfterLastWindowClosed:` with status 0. The test
  fails if `~/GNUstep` appears.
  Three scratch faults each failed it: a `CGContextScaleCTM` that does
  nothing and a wrong key code for Space (first frame verified, repaint
  missing), and a `CGContextRestoreGState` that does nothing (first frame
  wrong).
* `appkit.nib-application` and the
  [independent launcher](independent-gui-app.md), which exits 0. Both now
  run GNUstep's `NSApplication` and need an X display.
* Two scratch faults in the release build were caught by that program: a
  literal reporting one character too many failed its length check, and an
  `objc_initWeak` that only stored the pointer crashed at the weak check.
  Binding the static block class to the stack block class was not noticed;
  the program does not test block class identity.
* The half-alpha fill in the window test uses colours that blend to an exact
  value. With the colours the older fixture uses, every channel lands on a
  rounding tie, and cairo resolves it one step below the project's renderer
  (`#148e31` against `#158f32`). Which one macOS produces is not known.
* These pass under ASan+UBSan with leak detection, in release, and under
  TSan. Suppressions: fontconfig patterns held by gnustep-back at exit
  (`tests/lsan-gnustep-back.supp`, two methods) and, under TSan, lock-order
  inversions inside libobjc2 between its selector-table and runtime locks
  (`tests/tsan-gnustep.supp`, limited to lock-order reports in that library).

## What the adapter still lacks

* Exceptions: `@throw`, `@try` and C++ exceptions cannot cross guest frames.
  `objc_exception_throw` is not exported.
* Protocol method lists are not transferred, so protocol introspection of
  guest protocols is empty. Property and ivar introspection of guest
  classes shows only what `class_addIvar` records.
* Darwin `objc_unsafeClaimAutoreleasedReturnValue` gives the caller no owner.
  The bridge leaves the result for libobjc2's normal autorelease processing.
  Claiming and immediately releasing by object identity can consume a
  pending return from an earlier call. A mixed MRC/ARC guest verifies that a
  discarded borrowed result does not deallocate the object before pool pop.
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
* GNUstep Base is built without its own GnuTLS transport, XSLT,
  zeroconf and libdispatch. Its `NSURLSession` transport uses system libcurl.
* Swift, which Logic uses, is outside every option here.

## Next steps

1. Trace a windowed independent app past binding. [The next observed
   blockers](independent-gui-app.md#sloth-after-stack-protection)
   are libSystem's `__dispatch_main_q` bind in Sloth's Sparkle and CoreData
   discovery in KeyCastr's ShortcutRecorder.
   The full KeepingYouAwake app first needs `libc++.1.dylib`.
2. A window manager in the test display, so focus, decorations and
   `_NET_WM_PID` are exercised; contain `gpbs`.
3. Try Opal for CoreGraphics breadth.
4. Unwinding through guest frames, then exceptions.
5. Widen libSystem as applications name what they import; read `Info.plist`
   through Foundation so binary property lists work.
