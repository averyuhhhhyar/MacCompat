# Independent Intel GUI application trace · 2026-12-05

This records the first application MacCompat did not build itself. With
`macho-run` in the default build it runs to completion: its delegate method
executes and it exits 0 through its own `terminate:`. Nothing from the application is
stored in the repository.

## Artifact

| Field | Value |
|---|---|
| Project | [KeepingYouAwake](https://github.com/newmarcel/KeepingYouAwake), MIT license |
| Release | `1.6.8`, `KeepingYouAwake-1.6.8.zip` |
| Archive SHA-256 | `8001a149b4490c008fdac19898bce9902d516c4aa6412a7eb0f9a37443b15c6b` |
| Image | `Contents/Library/LoginItems/KeepingYouAwake Launcher.app/Contents/MacOS/KeepingYouAwake Launcher` |
| Image SHA-256 | `b324edfb5c50d50546fd3428e2c86abf728ab6330fbe8a57deb8e4cf715384ce` (universal, 116,704 bytes) |
| `MainMenu.nib` SHA-256 | `9b832523ca705fa8ac1133f33d63c909d9fa279770cb6fbe70844cdb4df90180` (3,969 bytes) |

The login-item helper was chosen because it is a complete `NSApplicationMain`
program with the smallest import surface found. Its Intel slice targets
macOS 10.13 (`LC_VERSION_MIN_MACOSX`), so it uses `LC_DYLD_INFO_ONLY`
opcodes and lazy stubs, not chained fixups. `Info.plist` declares
`NSPrincipalClass` `NSApplication`, `NSMainNibFile` `MainMenu` and
`LSBackgroundOnly`.

Other candidates from the same survey also use `LC_DYLD_INFO_ONLY` on Intel
and need far more: KeepingYouAwake itself (11 libraries including libc++,
IOKit and UserNotifications), [Sloth 3.6](https://github.com/sveinbjornt/Sloth)
(10 libraries, BSD-3-Clause) and [KeyCastr 0.11.1](https://github.com/keycastr/keycastr)
(12 libraries including Quartz, BSD-3-Clause).

## Static facts (LLVM 21.1.8 on Linux)

The Intel slice has 21 load commands, `LC_MAIN` at image offset `0xabb`,
and four libraries: Foundation, libobjc, libSystem and AppKit. The dyld-info
tables are 176 bytes of rebases, 288 of binds, 72 of lazy binds and no weak
binds. `llvm-objdump-21 --macho --bind --lazy-bind` lists every import:

| Provider | Imports |
|---|---|
| AppKit | `_NSApplicationMain` (lazy), `_OBJC_CLASS_$_NSApplication`, `_OBJC_CLASS_$_NSWorkspace` |
| Foundation | `_OBJC_CLASS_$_NSBundle`, `_OBJC_CLASS_$_NSString` |
| libobjc | `_objc_msgSend`, `_objc_release`, `_objc_retainAutoreleasedReturnValue` (lazy), `_OBJC_CLASS_$_NSObject`, `_OBJC_METACLASS_$_NSObject`, `__objc_empty_cache` |
| libSystem | `dyld_stub_binder` |

The image defines one class, `KYAAppDelegate : NSObject <NSApplicationDelegate>`,
with one instance method. Its class and metaclass records bind the `NSObject`
class, the `NSObject` metaclass (as both `isa` and superclass of the
metaclass) and `__objc_empty_cache`. The protocol list is non-empty.

## Call sequence

`llvm-objdump-21 --macho -d` shows the entire program. `main` (`0xabb`)
tail-calls `NSApplicationMain`. `-[KYAAppDelegate applicationDidFinishLaunching:]`
(`0x978`) sends, in order:

1. `+[NSBundle mainBundle]`, then `-bundlePath`
2. `-[NSString pathComponents]`
3. `-[NSArray count]`, then `-subarrayWithRange:` with `{0, count - 4}`
4. `+[NSString pathWithComponents:]`
5. `+[NSWorkspace sharedWorkspace]`, then `-launchApplication:`
6. `+[NSApplication sharedApplication]`, then `-terminate:` with nil

Each object-returning send is followed by `objc_retainAutoreleasedReturnValue`
and later `objc_release`; the last release is a tail call. All sends go
through `objc_msgSend`; no structure-return or super messenger is imported.
`NSRange` is passed in `%rdx:%rcx`.

Everything between `NSApplicationMain` and the delegate callback happens
inside AppKit and is not visible statically. On macOS that includes loading
`MainMenu.nib`. The file is a `NIBArchive` (format 1, coder 10) with 116
objects of 16 classes: three `NSCustomObject` placeholders (two
`NSApplication`), an `NSClassSwapper` naming `KYAAppDelegate`, one
`NSNibOutletConnector` from the file's owner to that object, 4 `NSMenu`,
14 `NSMenuItem` and 6 `NSNibControlConnector`. The counts come from a
scratch decoder written for this survey; the connector label and menu
contents were not verified.

## What MacCompat does with it today

* `macho-inspect --fixups` decodes the slice to 247 rebases, 14 binds and 12
  imports. `scripts/compare-dyld-info.py` found the same locations, symbols,
  addends and weak flags as `llvm-objdump-21`/`llvm-nm-21`. The two
  remaining `llvm-objdump` rebases are the lazy pointers, which MacCompat
  reports as binds. The same comparison matched for all 24 Intel images in
  the three surveyed archives (49,050 rebases and 10,064 binds in total).
* A scratch ASan+UBSan program called `bind_graph` on the unmodified file
  with four throwaway providers that export the twelve symbols as inert data
  or trapping functions. Five images mapped, all 14 slots held an address
  inside the expected provider, all 247 rebases held `host base + target`,
  the initializer plan was empty and valid, and `LC_MAIN` resolved to
  `0xabb`. No guest instruction ran.
* An earlier launcher, with a project-owned runtime that has since been
  removed, bound the file against its own [host images](host-frameworks.md),
  registered `KYAAppDelegate` and its two protocols, and called the
  program's `main`. Under ASan+UBSan with leak detection:

  ```
  [info] Objective-C: registered 1 classes, 0 categories and 2 protocols from KeepingYouAwake Launcher
  [info] starting …/KeepingYouAwake Launcher at LC_MAIN
  [error] NSApplicationMain: bundle metadata: unsupported Info.plist startup resource: NSMainNibFile
  [info] guest main returned 1
  ```

  The delegate method has not run: nothing instantiates the delegate
  without the nib.

## Complete run (2026-12-05)

The current `macho-run` on the unmodified file under `xvfb-run`, on the vendored
libobjc2, gnustep-base and gnustep-gui, under ASan+UBSan with leak detection,
exit status 0:

```
[info] Objective-C: registered 1 classes, 0 categories and 2 protocols from KeepingYouAwake Launcher
[info] starting …/KeepingYouAwake Launcher.app/Contents/MacOS/KeepingYouAwake Launcher at LC_MAIN
[info] nib MainMenu: loaded
-[NSWorkspace launchApplication:]: starting GWorkspace is not supported; reporting failure
-[NSWorkspace launchApplication:]: starting …/KeepingYouAwake.app is not supported; reporting failure
```

`NSApplication`, its launch notifications and `terminate:` are GNUstep's
here. The first refused launch is GNUstep's own attempt to start its
workspace manager.

The path passed to `launchApplication:` is the enclosing
`KeepingYouAwake.app`, four components above the helper's bundle, which is
what the disassembly predicts. The computation ran in the application's own
code against GNUstep's `NSBundle`, `NSString` and `NSArray`.

GNUstep decodes the helper's menu archive as part of startup. This run
does not verify menu interaction or display a window: the helper is a
background-only program. Its workspace call reports failure, so it does
not start the main application. Nothing was compared with the same run on
macOS.

## Windowed application bind attempts

Sloth and KeyCastr initially stopped at `Cocoa.framework`. After adding the
[Cocoa host image](host-frameworks.md), both unmodified executables advanced
to the following errors under Xvfb with ASan+UBSan and leak detection:

| App | First missing dependency | Requester |
|---|---|---|
| Sloth 3.6 (392) | `/usr/lib/libcompression.dylib` | Bundled `Contents/Frameworks/Sparkle.framework/Versions/B/Sparkle` |
| KeyCastr 0.11.1 | `/System/Library/Frameworks/Quartz.framework/Versions/A/Quartz` | KeyCastr main executable |

Both exited 1 before `LC_MAIN`. Static inspection found no binds to the
Cocoa load ordinal in either Intel main image; both also load Foundation
and AppKit directly. The run verifies dependency discovery past Cocoa,
while the Cocoa-linked window fixture exercises the re-export lookups
themselves. The inspector and LLVM's bind dumps also found no static
imports from the newly reported dependencies in their respective
requesters. This does not establish whether the applications need their
runtime registration or dynamically looked-up symbols.

The full KeepingYouAwake executable previously stopped at
`/usr/lib/libc++.1.dylib`; its small login-item helper passes as above.

### KeyCastr's Quartz dependency

The Intel main image has no static binds to the Quartz ordinal, but
`Contents/Resources/Base.lproj/MainMenu.nib` archives a `QCView` in its
About window, with an `aboutQCView` outlet and a null `composition` key.
The [matching `KCAppController.m`](https://github.com/keycastr/keycastr/blob/1e552a150afdf8f73fa4a12ba3cca1bbf09eb6ab/keycastr/KCAppController.m)
loads `KeyCastrAbout.qtz` during `awakeFromNib` without checking the result;
opening the About panel calls `isRendering` and `startRendering`.
[Apple documents `QCView`](https://developer.apple.com/documentation/quartz/qcview)
as an `NSView` subclass. The fixture exercises an archived empty view and
the reporting of unavailable composition playback on Linux. The actual
KeyCastr view was not instantiated.

After adding the Quartz host image, the same unmodified KeyCastr 0.11.1
under Xvfb advanced to a Carbon load from
`Contents/Frameworks/KCVisualizer.framework/Versions/A/KCVisualizer`.
It exited 1 before `LC_MAIN`:

```text
KCVisualizer: missing dependency /System/Library/Frameworks/Carbon.framework/Versions/A/Carbon
```

LLVM's Intel bind dumps show `KCVisualizer` imports Carbon keyboard layout
functions and constants (`LMGetKbdType`, `TISCopyCurrentKeyboardLayoutInputSource`,
`TISGetInputSourceProperty`, and two TIS constants). `ShortcutRecorder` also
imports Carbon event and hotkey APIs. Carbon is a real symbol dependency
for these frameworks.

### KeyCastr after Carbon

With the [keyboard-layout subset](host-frameworks.md#carbon-keyboard-layout)
present, unmodified KeyCastr 0.11.1 under Xvfb and ASan+UBSan advanced
past Carbon and stopped at:

```text
KCVisualizer: missing dependency /System/Library/Frameworks/QuartzCore.framework/Versions/A/QuartzCore
```

`KCVisualizer` has Intel class binds to `CABasicAnimation` and
`CAShapeLayer` from QuartzCore. This run still exited 1 before `LC_MAIN`,
so no KeyCastr keyboard-layout calls or window behavior were observed.

### KeyCastr after QuartzCore

[`KCMouseEventVisualizer.m` at the matching release](https://github.com/keycastr/keycastr/blob/1e552a150afdf8f73fa4a12ba3cca1bbf09eb6ab/keycastr/KCMouseEventVisualizer.m)
constructs a `CAShapeLayer` with a copied CoreGraphics path, stroke color,
fill color, and line width. It attaches the shape to the content view
and adds a `CABasicAnimation` from opacity 1 to 0 on mouse-up. The
[QuartzCore window fixture](host-frameworks.md#quartzcore-shape-overlays)
checks that rendering path using Space to trigger the fade.

With the QuartzCore host image present, unmodified KeyCastr 0.11.1 under
Xvfb and ASan+UBSan advanced past QuartzCore and exited 1:

```text
KCVisualizer: missing dependency /System/Library/Frameworks/CoreServices.framework/Versions/A/CoreServices
```

`KCVisualizer` imports `UCKeyTranslate` from that image. The launcher still
stopped before `LC_MAIN`; the original app's overlay was not rendered.

### KeyCastr after CoreServices

With the CoreServices host image providing `UCKeyTranslate` for the
existing Carbon layout snapshots, the same unmodified KeyCastr 0.11.1
under Xvfb and ASan+UBSan advanced to its bundled Sparkle and exited 1:

```text
Sparkle: missing dependency /usr/lib/libcompression.dylib
```

LLVM lists `libcompression.dylib` as a load dependency of this Sparkle
binary. Its Intel bind dumps contain no static imports attributed to that
library; runtime lookups have not been ruled out. KeyCastr still stopped
before `LC_MAIN`; the CoreServices calls were exercised by the layout
fixture rather than the original application.

### Sparkle after libcompression

LLVM reports a regular `LC_LOAD_DYLIB` for `/usr/lib/libcompression.dylib`
in the Intel Sparkle frameworks bundled with Sloth (Sparkle 2.7.0, build
2044) and KeyCastr (2.9.6, build 2061). Regular, weak and lazy bind dumps
have no imports from that ordinal. The disassembled `dlsym` calls show
CoreFoundation symbol names, with no libcompression lookup observed.

The bundled `Autoupdate` executables in both versions do import
`compression_stream_init`, `compression_stream_process` and
`compression_stream_destroy`. The matching Sparkle sources
([2.7.0](https://github.com/sparkle-project/Sparkle/tree/0ca3004e98712ea2b39dd881d28448630cce1c99/Autoupdate),
[2.9.6](https://github.com/sparkle-project/Sparkle/tree/ac2def288cbff5cfc7df3ffef6abdf45b72bcb0a/Autoupdate))
use those calls in `SPUSparkleDeltaArchive.m`; LZMA is the default for
new-format deltas. This is a real updater requirement outside the
in-process launch path. The current workspace policy also refuses app
launches from guests. No update behavior has been verified.

With the [no-import deferral](host-frameworks.md#deferred-libcompression-load)
in place, unmodified KeyCastr and Sloth each exited 1 under Xvfb with
ASan+UBSan and leak detection at their bundled Sparkle's next dependency:

```text
Sparkle: missing dependency /System/Library/Frameworks/IOKit.framework/Versions/A/IOKit
```

Both Sparkle builds have a lazy IOKit bind for `IOPMCopyAssertionsByProcess`.
The matching `Sparkle/SPUStandardUserDriver.m` calls it when deciding
whether to install an update while the app is idle. Neither original app
reached `LC_MAIN` under this probe. The standalone fixture is the evidence
that a graph with a deferred libcompression load can reach `main`, not
evidence about the native library's load-time side effects.

### Sparkle after IOKit

MacCompat exposes Sparkle's single IOKit import, `IOPMCopyAssertionsByProcess`,
with the [missing power service behavior](host-frameworks.md#iokit-power-assertions).
This is verified in the guest fixture. The same unmodified applications
under Xvfb and ASan+UBSan each exited 1 during dependency discovery:

| App | Next missing dependency in Sparkle | Confirmed Intel imports |
|---|---|---|
| KeyCastr 0.11.1 | `/System/Library/Frameworks/Security.framework/Versions/A/Security` | Authorization, code requirement and signature-transform APIs |
| Sloth 3.6 (392) | `/System/Library/Frameworks/ImageIO.framework/Versions/A/ImageIO` | Image source metadata and image destination APIs |

Neither app reached `LC_MAIN`; their IOKit call sites were not executed.

### Sloth after ImageIO

[Sparkle 2.7.0's installer launcher](https://github.com/sparkle-project/Sparkle/blob/0ca3004e98712ea2b39dd881d28448630cce1c99/InstallerLauncher/SUInstallerLauncher.m)
looks for an exact 32×32 frame in the bundle icon and writes that frame
as PNG for the authorization prompt. Sloth's `Contents/Resources/sloth.icns`
contains PNG records including a 32×32 `icp5` record. The
[ImageIO fixture](host-frameworks.md#imageio-icon-export) exported a
32×32 frame from that original icon and reopened the PNG under
ASan+UBSan with leak detection, in both Mach-O fixup formats. Its synthetic
case independently verifies the selected frame's output pixels.

Unmodified Sloth 3.6 advanced past ImageIO under Xvfb and exited 1:

```text
Sparkle: missing dependency /System/Library/Frameworks/Security.framework/Versions/A/Security
```

That is also KeyCastr's first missing dependency. Neither original app
reached `LC_MAIN`, and the standalone icon export does not verify the
full Sparkle installer or its authorization behavior.

### Sparkle after Security

`llvm-objdump-21 --macho --arch=x86_64 --bind --lazy-bind --weak-bind --chained-fixups`
reports these imports from the versioned Security framework:

| Sparkle build | Confirmed Security imports |
|---|---|
| Sloth, 2.7.0; also present in KeyCastr, 2.9.6 | `AuthorizationCreate`, `AuthorizationCopyRights`, `AuthorizationFree`, `AuthorizationRightGet`, `AuthorizationRightSet`, `SecStaticCodeCreateWithPath`, `SecCodeCopyDesignatedRequirement` |
| KeyCastr, 2.9.6 only | `SecItemImport`, `SecDigestTransformCreate`, `SecVerifyTransformCreate`, `SecTransformCreateGroupTransform`, `SecTransformCreateReadTransformWithReadStream`, `SecTransformConnectTransforms`, `SecTransformExecute`, `kSecDigestSHA1`, `kSecTransformInputAttributeName`, `kSecTransformOutputAttributeName` |

The sorted union of these imports exactly matched the 17 symbols in
the generated `Security.tbd`.

In the pinned Sparkle versions above, `InstallerLauncher/SUInstallerLauncher.m`
checks Security's authorization return values before privileged operations.
`Autoupdate/SUCodeSigningVerifier.m` needs actual code objects and requirements;
the DSA path in `Autoupdate/SUSignatureVerifier.m` needs a real imported key
and transform results. The
[Security fixture](host-frameworks.md#security-failure-behavior) exercises
these imports as unavailable in both fixup formats. The statuses cannot
grant rights or produce a successful verification result.

Both unmodified apps exited 1 under Xvfb, with the same result in
ASan+UBSan (with leak detection) and Release. At that checkpoint the first
missing dependency for both was:

```text
Sparkle: missing dependency /System/Library/Frameworks/ServiceManagement.framework/Versions/A/ServiceManagement
```

Both Intel Sparkle builds import `SMJobRemove`, `SMJobSubmit`,
`kSMDomainSystemLaunchd` and `kSMDomainUserLaunchd` from it. Discovery stopped
before full graph binding or `LC_MAIN`, so only the fixture exercised the
Security entry points.

### Sparkle after ServiceManagement

The generated `ServiceManagement.tbd` matched the four imports of both
Sparkle builds exactly. In `InstallerLauncher/SUInstallerLauncher.m`,
Sparkle checks `SMJobRemove` before trying to register the installer or
progress job, inspects the error with `CFErrorGetCode`, and checks the
Boolean result of `SMJobSubmit` before reporting success. The
[ServiceManagement fixture](host-frameworks.md#servicemanagement-job-failures)
verifies the unavailable-service result in both domains and both
fixup formats. It does not launch or remove any helper.

Unmodified Sloth and KeyCastr exited 1 under Xvfb in Release and in
ASan+UBSan with leak detection. Both stopped at the next dependency,
before full graph binding or `LC_MAIN`:

```text
Sparkle: missing dependency /System/Library/Frameworks/SystemConfiguration.framework/Versions/A/SystemConfiguration
```

The Intel bind tables of both Sparkle builds list
`SCDynamicStoreCopyConsoleUser` as their only import from this provider.
Both call it in the root-user installer path, and both quit the installer
attempt if it returns null. Sparkle 2.7.0 passes UID/GID output slots;
2.9.6 passes null for both.

### Sparkle after SystemConfiguration

The generated `SystemConfiguration.tbd` matched the single import of each
Intel Sparkle build. The [console-user fixture](host-frameworks.md#systemconfiguration-console-user)
verified that lookup returns null and leaves supplied UID/GID outputs
unchanged in both Mach-O fixup formats.

Unmodified Sloth and KeyCastr both exited 1 under Xvfb in Release and in
ASan+UBSan with leak detection. Neither reached full binding or `LC_MAIN`.
The first missing dependency now differs:

| App | First missing dependency in Sparkle | Intel bind/load evidence |
|---|---|---|
| Sloth 3.6 | `/System/Library/Frameworks/UniformTypeIdentifiers.framework/Versions/A/UniformTypeIdentifiers` | `LC_LOAD_WEAK_DYLIB` with weak imports `UTTypeApplication`, `UTTypeBundle`, and `UTTypePNG`. At this checkpoint the loader did not support a missing weak provider. |
| KeyCastr 0.11.1 | `/System/Library/Frameworks/WebKit.framework/Versions/A/WebKit` | `LC_LOAD_DYLIB` with seven Objective-C class references (`WKContentRuleListStore`, `WKUserContentController`, `WKUserScript`, `WKWebView`, `WKWebViewConfiguration`, `WebPreferences`, `WebView`). |

Sloth's Sparkle also requires WebKit and references the same WebKit
classes except `WKContentRuleListStore`. The original apps did not
execute the console-user adapter during these probes.

### Sloth after missing weak library support

The [loader's missing weak library support](loader-baseline.md#missing-weak-libraries)
lets discovery pass Sparkle's weak UniformTypeIdentifiers load without a
host image for that framework. Unmodified Sloth 3.6 exited 1 under Xvfb in
both ASan+UBSan (with leak detection) and Release:

```text
Sparkle: missing dependency /System/Library/Frameworks/WebKit.framework/Versions/A/WebKit
```

This is the same required framework as in the previous KeyCastr probe.
Sloth still did not reach full binding or `LC_MAIN`; zeroing actual bind
slots was verified by the SDK-free guest and graph tests.

### Sparkle after WebKit

Both Sparkle versions construct a `WKWebView` for HTML notes, supply
scripts through the content controller and assign a navigation delegate.
They also contain a legacy `WebView` route. Sparkle 2.9.6 requests a
block-all content rule when it disallows external references. The generated
`WebKit.tbd` contains all six Intel class imports from Sloth's Sparkle and
all seven from KeyCastr's. The
[SDK-free WebKit fixture](host-frameworks.md#webkit-release-notes) tests
those entry points under Xvfb in both fixup formats, including
asynchronous completion and the read-only view's text.

Unmodified Sloth and KeyCastr advanced past WebKit discovery under Xvfb
in ASan+UBSan with leak detection and in Release. Both exited 1 during
discovery, before full binding or `LC_MAIN`:

| App | Requesting image | Next missing dependency | Intel imports from that provider |
|---|---|---|---|
| Sloth 3.6 | `Contents/MacOS/Sloth` | `/System/Library/Frameworks/ApplicationServices.framework/Versions/A/ApplicationServices` | `_CopyProcessName`, `_GetProcessForPID` |
| KeyCastr 0.11.1 | `ShortcutRecorder.framework/Versions/A/ShortcutRecorder` | `/System/Library/Frameworks/CoreData.framework/Versions/A/CoreData` | `_OBJC_CLASS_$_NSAttributeDescription` |

Only the fixture executed the WebKit adapter. Neither original app opened
a window or displayed release notes.

### Sloth after ApplicationServices

Sloth 3.6's [`source/Util/ProcessUtils.m`](https://github.com/sveinbjornt/Sloth/blob/bf18c22fd995c2dfd29ed6242f4e84f29d5148f2/source/Util/ProcessUtils.m)
checks `GetProcessForPID` before using the low serial word or calling
`CopyProcessName`; it bridges/releases the copied name. `LsofTask.m`
uses that name for the optional friendly-name setting and falls back
when it cannot get one. The generated `ApplicationServices.tbd` matches
the two Intel imports. The [Process Manager fixture](host-frameworks.md#applicationservices-process-names)
exercises both calls with self and foreign PIDs in both fixup formats.

Unmodified Sloth finished dependency discovery under Xvfb and reached
symbol binding, in both ASan+UBSan with leak detection and Release.
It exited 1 before `LC_MAIN`:

```text
Sparkle: missing strong import _NSZeroRect from host image /System/Library/Frameworks/Foundation.framework/Versions/C/Foundation
```

Sparkle's Intel bind table places `_NSZeroRect` in `__DATA,__got`.
The installed GNUstep Base header defines `NSZeroRect` as a source-level
`static const`; the native Foundation library has no corresponding
export. Sloth did not call the ApplicationServices adapter during this
probe or open a window.

### Sloth after NSZeroRect

The [Foundation data export](host-frameworks.md#foundation-nszerorect)
matches Sparkle 2.7.0's GOT import, used for the initial frames of
`SULegacyWebView` and `SUWKWebView`. In the SDK-free guest,
`macho-inspect --fixups` reported Foundation binds for `_NSZeroRect` at
addends 0 and 24 in both encodings. The guest verified the pointed-to
values when it ran.

Unmodified Sloth exited 1 under Xvfb in both ASan+UBSan with leak
detection and Release. Binding advanced to:

```text
Sparkle: missing strong import _OBJC_CLASS_$_NSURLSession from host image /System/Library/Frameworks/Foundation.framework/Versions/C/Foundation
```

Sparkle's Intel bind table has strong Foundation class imports for
both `NSURLSession` and `NSURLSessionConfiguration`. At that checkpoint
the GNUstep Base build disabled `NSURLSession`. Sloth did not reach
`LC_MAIN` or create a window.

### Sloth after URLSession

Sparkle 2.7.0's `Downloader/SPUDownloader.m` creates a
`NSURLSessionConfiguration` and a `NSURLSession` with a delegate
on the main operation queue. It starts and cancels download tasks,
reads status and temporary files, and invalidates the session.
The [SDK-free fixture](host-frameworks.md#foundation-urlsession-downloads)
verified that path against a loopback server in both fixup formats.

With the native GNUstep classes available, unmodified Sloth 3.6
bound past Foundation's URLSession imports under Xvfb. In both
ASan+UBSan with leak detection and Release, it exited 1 before `LC_MAIN`:

```text
Sparkle: missing strong import ___stack_chk_guard from host image /usr/lib/libSystem.B.dylib
```

Sparkle uses a GOT bind for `___stack_chk_guard` and a lazy bind for
`___stack_chk_fail`. Only the fixture executed the URLSession path.
The app did not open a window or start an update.

### Sloth after stack protection

Sparkle 2.7.0's Intel code reads the first 64-bit guard word through a
libSystem GOT bind and branches to the fail stub
if the saved guard differs. The [SDK-free guest](host-frameworks.md#libsystem-stack-protection)
verifies the initialized guard, an interior data bind, and a terminating
failure call in both fixup formats.

Under Xvfb, unmodified Sloth 3.6 bound past both stack-protector imports
in ASan+UBSan with leak detection and in Release. It exited 1 before
`LC_MAIN` at:

```text
Sparkle: missing strong import __dispatch_main_q from host image /usr/lib/libSystem.B.dylib
```

The Intel bind table also contains `__dispatch_source_type_timer` and
dispatch functions for async work, once-only initialization and timers.
Sloth did not execute any guest code or open a window.

### Sloth after libdispatch

The [main-queue bridge](host-frameworks.md#libsystem-main-queue-dispatch)
supplies all thirteen dispatch imports in Sloth's bundled Intel
Sparkle. Unmodified Sloth 3.6 (392) moved past those bindings under Xvfb
in Release and ASan+UBSan. It exited 1 before `LC_MAIN` at:

```text
Sparkle: missing strong import _OBJC_CLASS_$_NSArray from host image /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation
```

Sparkle binds thirteen Foundation class names through CoreFoundation,
including `NSArray`, `NSData` and `NSURL`, and imports the empty-array
and empty-dictionary objects and several CF functions there. The
array class is used for `arrayWithObjects:count:` and class queries.
The callback evidence is from the SDK-free dispatch fixture; Sloth
itself did not execute Sparkle or open a window.

### Sloth after CoreFoundation class and data exports

The [Foundation-backed CoreFoundation exports](host-frameworks.md#corefoundation-foundation-backed-exports)
resolved the class imports, empty collection slots and bundle keys.
Unmodified Sloth 3.6 (392) under Xvfb still exited 1 before `LC_MAIN`
in Release and ASan+UBSan:

```text
Sparkle: missing strong import _kCFPreferencesAnyHost from host image /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation
```

Sparkle 2.7.0's `SUHost.m` uses `NSUserDefaults` for the main bundle
and CFPreferences for a separately named bundle domain. The latter
path reads `CFPreferencesCopyAppValue` and pairs
`CFPreferencesSetValue` with `CFPreferencesSynchronize` for the
current user and any host. Darling's pinned Apple APSL 2.0
`CFApplicationPreferences.c`, `CFPreferences.c` and
`CFXMLPreferencesDomain.c` show the difference between a domain
search and a persistent domain update. Those semantics need a
guest-contained store and tests for named-domain separation,
deletion, persistence and synchronization failure. The two
sentinel symbols alone cannot supply that behavior.

### Sloth after named-domain CFPreferences

The [named-domain implementations](host-frameworks.md#named-domain-cfpreferences)
now bind Sparkle's preferences imports. Unmodified Sloth 3.6 (392)
under Xvfb exited 1 before `LC_MAIN` in Release and ASan+UBSan:

```text
Sparkle: missing strong import _kUTTypeApplication from host image /System/Library/Frameworks/CoreServices.framework/Versions/A/CoreServices
```

The Intel Sparkle bind table also names `_kUTTypeBundle` and `_kUTTypePNG`
in CoreServices. These are the legacy type identifiers; the weak
UniformTypeIdentifiers framework is a separate provider.
`SUApplicationInfo.m` uses the application and bundle identifiers
when requesting file-type icons through `NSWorkspace`. Sloth still
has not executed guest code; the preference persistence result is
from the SDK-free fixture.

### Sloth after CoreServices legacy type identifiers

The [legacy string exports](host-frameworks.md#coreservices-legacy-type-identifiers)
resolved Sparkle's three CoreServices data imports. Unmodified Sloth
3.6 (392) under Xvfb exited 1 before `LC_MAIN` in both Release and
ASan+UBSan:

```text
Sparkle: missing strong import _CFBundleCopyInfoDictionaryInDirectory from host image /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation
```

The Intel binary has a lazy bind for this API. Sparkle's `SUHost.m`
uses it when reading metadata for a bundle other than the main
bundle: it passes the bundle's file URL and takes ownership of the
returned dictionary with `CFBridgingRelease`. It wants a fresh read
because the bundle may have been replaced. The string and PNG tests
used SDK-free guest code; Sloth still has not run its entry point or
opened a window.

### Sloth after CFBundle info dictionaries

With [`CFBundleCopyInfoDictionaryInDirectory`](host-frameworks.md#corefoundation-bundle-info-dictionaries)
bound, unmodified Sloth 3.6 (392) under Xvfb exited 1 before `LC_MAIN`
in Release and ASan+UBSan:

```text
Sparkle: missing strong import _CFStringConvertEncodingToNSStringEncoding from host image /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation
```

Sparkle's `SUPlainTextReleaseNotesView.m` maps the release notes'
IANA charset name with `CFStringConvertIANACharSetNameToEncoding`,
compares the result with `kCFStringEncodingInvalidId`, and converts it
with `CFStringConvertEncodingToNSStringEncoding` before decoding the
downloaded data; an unknown name falls back to UTF-8. Both functions
are lazy binds in the Intel image. The bundle-info evidence is from the
SDK-free fixture; Sloth has not run guest code or opened a window.

### Sloth after CFString encoding conversion

With the [two conversion functions](host-frameworks.md#corefoundation-string-encoding-conversion)
bound, every CoreFoundation import of Sloth's Sparkle resolves.
Unmodified Sloth 3.6 (392) under Xvfb exited 1 before `LC_MAIN`:

```text
Sparkle: missing strong import _CGEventSourceSecondsSinceLastEventType from host image /System/Library/Frameworks/CoreGraphics.framework/Versions/A/CoreGraphics
```

### Remaining imports of Sloth and KeyCastr

The binder stops at the first missing import, so one run names one
symbol. `scripts/missing-imports.py` compares every bind reported by
`macho-inspect --fixups` with the text stubs of the host images and
lists them all, without executing anything:

```sh
build/release-guest-fixture/bin/objc-fixture-test --stubs "$stubs"
scripts/missing-imports.py build/release-guest-fixture/bin/macho-inspect "$stubs" \
    Sloth.app/Contents/MacOS/Sloth \
    Sloth.app/Contents/Frameworks/Sparkle.framework/Versions/B/Sparkle
```

At this checkpoint Sloth 3.6 lacks 74 strong imports:

| Provider | Image | Missing strong imports |
|---|---|---|
| CoreGraphics | Sparkle | `CGEventSourceSecondsSinceLastEventType` |
| Foundation | Sparkle | class `NSLayoutConstraint` |
| libobjc | Sparkle | `objc_exception_throw` |
| libSystem | Sparkle | 27: `__assert_rtn`, `__bzero`, `_os_log_error_impl`, `_os_log_impl`, `arc4random_uniform`, `close`, `dlsym`, `fchown`, `fclose`, `fopen`, `fread`, `fseek`, `ftell`, `geteuid`, `getxattr`, `mach_absolute_time`, `mach_timebase_info`, `mkdtemp`, `mkstemps`, `open`, `os_log_create`, `os_log_type_enabled`, `removexattr`, `rewind`, `sscanf`, `statfs$INODE64`, `sysctlbyname` |
| libSystem | Sloth | 23: `__stderrp`, `chdir`, `dispatch_get_global_queue`, `dlsym`, `fcntl`, `fileno`, `fprintf`, `fwrite`, `getcwd`, `getfsstat$INODE64`, `getpwuid`, `getservbyname`, `getservbyport`, `getuid`, `group_from_gid`, `kill`, `proc_name`, `proc_pidpath`, `snprintf`, `stat$INODE64`, `sysctl`, `user_from_uid`, `waitpid` |
| CoreFoundation | Sloth | 9: `NSURLLocalizedTypeDescriptionKey`, `NSURLVolumeNameKey`, classes `NSConstantArray`, `NSConstantDictionary` and `NSTimer`, `__NSArray0__struct`, `__NSDictionary0__struct`, `__kCFBooleanFalse`, `__kCFBooleanTrue` |
| AppKit | Sloth | 5: `NSBeep`, `NSImageNameActionTemplate`, `NSImageNameFolder`, `NSImageNameSmartBadgeTemplate`, `NSWorkspaceDidRenameVolumeNotification` |
| CoreServices | Sloth | 5: `LSCopyApplicationURLsForURL`, `MDItemCopyAttributes`, `MDItemCreateWithURL`, `kMDItemContentType`, `kUTTypeApplicationBundle` |
| Foundation | Sloth | 2: `NSAppleScriptErrorMessage`, `NSAppleScriptErrorNumber` |

Five weak imports are also absent and bind to null: Foundation's
`NSMultipleUnderlyingErrorsKey`, libSystem's
`_availability_version_check`, and the three `UTType` objects of the
absent UniformTypeIdentifiers framework. Sparkle's code checks the
last three behind `@available(macOS 11, *)`.

KeyCastr's nine images (the executable, three frameworks, Sparkle's
Updater and Autoupdate, three plug-ins) lack 255 strong imports by the
same count, on top of the CoreData dependency that stops its
discovery. They include `libbz2`, `libxar` and `libz` for Sparkle's
Autoupdate, CommonCrypto SHA-1, `fts`, semaphores and queues from
libdispatch, XPC dictionary setters, event taps in CoreGraphics and
four Objective-C exception entry points.

A bound import says nothing about behavior. The count is a lower bound
on the work before `LC_MAIN`; what the applications then call at run
time is unknown until they run.

### Sloth after the CoreGraphics idle-time query

Unmodified Sloth 3.6 under Xvfb moved past the CoreGraphics import
and exited 1 before `LC_MAIN` in Release and ASan+UBSan at:

```text
Sparkle: missing strong import ___assert_rtn from host image /usr/lib/libSystem.B.dylib
```

The earlier import audit reported `NSLayoutConstraint` as missing
from Foundation's text stub. A separate guest linked with that class
explicitly assigned to the Foundation install name reached `LC_MAIN`
and matched the class with `objc_getClass` in both fixup formats.
The existing resolver finds GNUstep GUI's registered class even
though the stub generator lists it only for AppKit. The updated audit
reports 73 strong stub misses, one of which is that class binding.

Sloth itself still has not executed guest code or opened a window.

### Sloth after the libSystem assertion export

The [Darwin assertion adapter](host-frameworks.md#libsystem-assertion-failure)
resolved Sparkle's `___assert_rtn` import. Unmodified Sloth 3.6 under
Xvfb exited 1 before `LC_MAIN` in Release and ASan+UBSan at:

```text
Sparkle: missing strong import ___bzero from host image /usr/lib/libSystem.B.dylib
```

The assertion diagnostic and termination tests ran in the SDK-free
launcher fixture. Sloth still has not executed guest code or opened a
window.

### Sloth after the libSystem byte-clearing export

The [`__bzero` adapter](host-frameworks.md#libsystem-byte-clearing)
resolved Sparkle's `___bzero` import. Unmodified Sloth 3.6 (392) under
private Xvfb exited 1 before `LC_MAIN` in Release and ASan+UBSan at:

```text
Sparkle: missing strong import __os_log_error_impl from host image /usr/lib/libSystem.B.dylib
```

The generated-stub audit reports 71 strong misses across Sloth and
Sparkle, including the known `NSLayoutConstraint` false positive. It lists
48 libSystem misses by image: 23 for Sloth and 25 for Sparkle.
The byte-clearing and RAX checks ran in the launcher fixture; Sloth did
not execute guest code or open a window.

### Sloth after the libSystem unified logging exports

The [unified logging adapter](host-frameworks.md#libsystem-unified-logging)
resolved Sparkle's four strong logging imports. Unmodified Sloth 3.6
(392) under private Xvfb exited 1 before `LC_MAIN` in Release and
ASan+UBSan at:

```text
Sparkle: missing strong import _arc4random_uniform from host image /usr/lib/libSystem.B.dylib
```

The generated-stub audit reports 67 strong misses across Sloth and
Sparkle, including the known `NSLayoutConstraint` false positive. It lists
44 libSystem misses by image: 23 for Sloth and 21 for Sparkle. The
logging output was verified in SDK-free guests. Sloth still has not
executed guest code or opened a window.

### Sloth after the libSystem bounded-random export

The [bounded-random export](host-frameworks.md#libsystem-bounded-random-numbers)
resolved Sparkle's `_arc4random_uniform` import. Unmodified Sloth 3.6
(392) under private Xvfb exited 1 before `LC_MAIN` in Release and
ASan+UBSan at:

```text
Sparkle: missing strong import _close from host image /usr/lib/libSystem.B.dylib
```

The generated-stub audit reports 66 strong misses across Sloth and
Sparkle, including the known `NSLayoutConstraint` false positive. It
lists 43 libSystem misses by image: 23 for Sloth and 20 for Sparkle.
The random-number checks ran in SDK-free guests. Sloth did not execute
guest code or open a window.

### Sloth after the libSystem descriptor-close export

The [`close` adapter](host-frameworks.md#libsystem-descriptor-close)
resolved Sparkle's `_close` import. Unmodified Sloth 3.6 (392) under
private Xvfb exited 1 before `LC_MAIN` in Release and ASan+UBSan at:

```text
Sparkle: missing strong import _dlsym from host image /usr/lib/libSystem.B.dylib
```

The generated-stub audit reports 65 strong misses across Sloth and
Sparkle, including the known `NSLayoutConstraint` false positive. It
lists 42 libSystem misses by image: 23 for Sloth and 19 for Sparkle.
Descriptor closure was verified in SDK-free guests. Sloth did not
execute guest code or open a window.

Static Intel disassembly shows both images pass the Darwin
[`RTLD_DEFAULT` handle (`-2`)](https://github.com/darlinghq/darling-dyld/blob/d3b7b84eeaa87c5ff666e454996ab7601a369649/include/dlfcn.h).
Sparkle looks up CoreFoundation data
and functions, including `kCFAllocatorNull` and
`CFPropertyListCreateWithData`; Sloth looks up
`AuthorizationExecuteWithPrivileges`. These lookups have not run.

### Sloth after the libSystem dynamic symbol lookup export

The [`dlsym` adapter](host-frameworks.md#libsystem-dynamic-symbol-lookup)
resolved the strong `_dlsym` imports in Sparkle and Sloth. Unmodified
Sloth 3.6 (392) under private Xvfb exited 1 before `LC_MAIN` in Release
and ASan+UBSan at:

```text
Sparkle: missing strong import _fchown from host image /usr/lib/libSystem.B.dylib
```

The generated-stub audit reports 63 strong misses between the two
images, including the known `NSLayoutConstraint` false positive. It
lists 40 libSystem misses by image: 22 for Sloth and 18 for Sparkle.
Runtime lookups were exercised by SDK-free guests, not by Sloth.

### Sloth after the libSystem descriptor-ownership export

The [`fchown` adapter](host-frameworks.md#libsystem-descriptor-ownership)
resolved Sparkle's `_fchown` import. Unmodified Sloth 3.6 (392) exited
1 before `LC_MAIN` under private Xvfb in Release and ASan+UBSan at:

```text
Sparkle: missing strong import _fclose from host image /usr/lib/libSystem.B.dylib
```

The generated-stub audit reports 62 strong misses, including the known
`NSLayoutConstraint` false positive. There are 39 libSystem misses by
image: 22 in Sloth and 17 in Sparkle. The descriptor tests ran in SDK-free
guests; Sloth did not open a window.

### Sloth after the libSystem stream-closure export

The [opaque-stream adapter](host-frameworks.md#libsystem-stream-closure)
resolved Sparkle's `_fclose` and `_fopen` imports and Sloth's `_fwrite`
and `_fileno` imports. Unmodified Sloth 3.6 (392) under private Xvfb
exited 1 before `LC_MAIN` at:

```text
Sparkle: missing strong import _fread from host image /usr/lib/libSystem.B.dylib
```

The generated-stub audit reports 58 strong misses across the two
images, including the known `NSLayoutConstraint` false positive.
It lists 35 libSystem misses: 20 in Sloth and 15 in Sparkle. Stream
closure and errors were verified by SDK-free guests. Sloth did not
open a window.

### Sloth after the libSystem stream-read exports

The [stream read and positioning exports](host-frameworks.md#libsystem-stream-reads-and-positioning)
resolved Sparkle's `_fread`, `_fseek`, `_ftell`, and `_rewind`. Unmodified
Sloth 3.6 (392) under private Xvfb exited 1 before `LC_MAIN` in Release,
ASan+UBSan, and the network-isolated GCC build at:

```text
Sparkle: missing strong import _geteuid from host image /usr/lib/libSystem.B.dylib
```

The stub audit reports 54 strong misses across both images, including
the known `NSLayoutConstraint` false positive. There are 31 libSystem
misses: 20 in Sloth and 11 in Sparkle. The stdio operations ran in
SDK-free guests; Sloth did not open a window.

### Sloth after the libSystem effective-UID export

Unmodified Sloth 3.6 (392) under private Xvfb passed binding of
[`_geteuid`](host-frameworks.md#libsystem-effective-user-id), then
exited 1 before `LC_MAIN` at:

```text
Sparkle: missing strong import _getxattr from host image /usr/lib/libSystem.B.dylib
```

The stub audit reports 53 strong misses across both images, including
the known `NSLayoutConstraint` false positive (30 libSystem misses:
20 in Sloth and 10 in Sparkle). In the same Release build, unmodified
KeyCastr still stopped at ShortcutRecorder's missing dependency
`/System/Library/Frameworks/CoreData.framework/Versions/A/CoreData`.
Neither app opened a window.

### Sloth after the libSystem extended-attribute exports

With [`getxattr` and `removexattr`](host-frameworks.md#libsystem-extended-attributes)
exported, unmodified Sloth 3.6 (392) exited 1 before `LC_MAIN` under
private Xvfb in Release at:

```text
Sparkle: missing strong import _mach_absolute_time from host image /usr/lib/libSystem.B.dylib
```

The attribute behavior was verified in SDK-free guests; Sloth's
quarantine-removal call did not run.

The temporary-path checkpoint added `mkdtemp` and `mkstemps`,
verified in both fixture encodings. A Release rerun of Sloth
still stopped at the earlier `_mach_absolute_time` import.

### KeyCastr after CoreData binding descriptors

Unmodified KeyCastr 0.11.1 under private Xvfb passed discovery of
CoreData with [`NSAttributeDescription`](host-frameworks.md#coredata-binding-descriptors)
exported. The Release run exited 1 during binding, before `LC_MAIN`:

```text
KCVisualizer: missing strong import _CFNotificationCenterAddObserver from host image /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation
```

The SDK-free descriptor fixture exercises the behavior observed in
ShortcutRecorder's binding-option metadata. KeyCastr's corresponding
code did not run and no window opened.

KCVisualizer also imports the distributed-center getter and observer
removal. Its Intel registration passes
`kTISNotifySelectedKeyboardInputSourceChanged`, a null object filter,
and suspension behavior `4`. The existing XKB layout snapshot supplies
the name and current layout; it does not yet deliver change callbacks.
The four in-process images (KeyCastr, KCVisualizer, ShortcutRecorder
and Sparkle) report 79 strong misses in the stub audit.

### Sloth after the Mach time exports

After the [Mach time exports](host-frameworks.md#mach-absolute-time-and-timebase),
unmodified Sloth 3.6 (392) under private Xvfb exited 1 before `LC_MAIN`:

```text
Sparkle: missing strong import _objc_exception_throw from host image /usr/lib/libobjc.A.dylib
```

The export is a strong lazy import in Sparkle, which the loader binds
before executing guest code. This does not establish that Sloth would
throw at startup. The Mach time functions ran in the SDK-free fixture
in both fixup formats; Sloth did not open a window.

The following `_open` checkpoint exercises Sparkle's `O_SYMLINK`
descriptor path in a fixture. Unmodified Sloth still stops at
`_objc_exception_throw`; it has not executed its open call.
The final stub audit found 46 strong misses, including the known
`NSLayoutConstraint` false positive. Of the 23 libSystem misses, three
belong to Sparkle (`sscanf`, `statfs$INODE64`, and `sysctlbyname`).
The final Release and ASan+UBSan runs reproduced the same binding
stops for both Sloth and KeyCastr under private Xvfb.

### KeyCastr after XKB layout observer delivery

With the [layout notification exports](host-frameworks.md#distributed-keyboard-layout-notification),
unmodified KeyCastr 0.11.1 under private Xvfb advanced past the three
notification imports. Release and ASan+UBSan exited 1 before
`LC_MAIN` at:

```text
KCVisualizer: missing strong import _sscanf from host image /usr/lib/libSystem.B.dylib
```

The actual XKB map changes and callback checks ran in SDK-free guests.
KeyCastr did not execute its observer code or open a window.
KCVisualizer's Intel call passes `"%d.%d.%d"` and three integer output
addresses when parsing a version string.

### KeyCastr after formatted string input

With the [`sscanf` adapter](host-frameworks.md#libsystem-formatted-string-input),
unmodified KeyCastr 0.11.1 under private Xvfb advanced past KCVisualizer's
import. Release and ASan+UBSan exited 1 before `LC_MAIN` at:

```text
Sparkle: missing strong import _NSImageNameApplicationIcon from host image /System/Library/Frameworks/AppKit.framework/Versions/C/AppKit
```

The version scans ran in SDK-free guests, not in the original app.
No window opened. Sloth still stops at `_objc_exception_throw`.
Sparkle loads the contents of the missing pointer slot and passes
the resulting name to `+[NSImage imageNamed:]`. GNUstep's
`NSApplication` names its application icon `NSApplicationIcon`;
the next checkpoint verified the pixels returned for this name.

### KeyCastr after the application icon

KeyCastr 0.11.1's bundled Sparkle 2.9.6 (2061) loads the AppKit pointer
slot via GOT entry `0x55108` and dereferences it at `0x1b06b` before
`+[NSImage imageNamed:]`. This agrees with Sparkle's
[`bestIconForHost:`](https://github.com/sparkle-project/Sparkle/blob/ac2def288cbff5cfc7df3ffef6abdf45b72bcb0a/Sparkle/SUApplicationInfo.m#L22-L34).
The export is an eight-byte data slot holding `@"NSApplicationIcon"`.
Darling's pinned [Cocotron named-image lookup](https://github.com/darlinghq/darling-cocotron/blob/fea5f3222081461c7af4520ec1304a4f7a5ccf88/AppKit/NSImage.m#L407-L417)
was a behavioral reference (MIT); no code was copied.

The `appkit.application-icon` compiled Intel guest checks actual bitmap pixels
in both fixup formats. Changing `CFBundleIconFile` selects red or green
from `Contents/Resources`; setting a blue runtime icon changes
`applicationIconImage` while the named lookup retains the original object
and pixels. Missing and malformed resources give a nil named lookup and
keep GNUstep's default application icon. Metadata and resource reads start
from the registered bundle directory. The fixture checks a launch alias,
relative in-bundle metadata and resource aliases, default fallback for
absolute resource links, and distinct 1× and 2× artwork.
The bounded icon decoder supports PNG and legacy RGB/mask records in the
same ICNS file. An earlier private run used optional GNUstep `libicns`
to decode KeyCastr's 1024×1024 JPEG 2000 resource. The current guest icon
path does not decode JPEG 2000, even when that optional dependency is present.

The unmodified app itself advanced past the icon bind and exited 1:

```text
Sparkle: missing strong import _OBJC_CLASS_$_NSInputStream from host image /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation
```

It did not execute `imageNamed:`, reach `LC_MAIN`, or open a window. The
release ZIP SHA-256 was `71fb7dd90a9bb96de2990499da280ce03e13cbd559a77477515191864977a65c`;
the original app and ICNS remain outside the repository.

The generated host export stubs and `scripts/missing-imports.py` count 69
missing strong `(image, provider, symbol)` combinations across KeyCastr,
KCVisualizer, ShortcutRecorder and Sparkle, excluding Sparkle helper
executables and dynamic loads. Static CoreFoundation imports in Sparkle
also include `CFArrayGetCount` and `CFArrayGetValueAtIndex`. Sparkle's
[`SUSignatureVerifier.m`](https://github.com/sparkle-project/Sparkle/blob/ac2def288cbff5cfc7df3ffef6abdf45b72bcb0a/Autoupdate/SUSignatureVerifier.m#L273)
constructs the input stream from a file path in its legacy DSA path, then
passes it to Security as a `CFReadStreamRef`. Resolving the class would not
establish toll-free stream bridging or update verification.
Darling's pinned [Apple-origin `CFStream.c`](https://github.com/darlinghq/darling-corefoundation/blob/5e72ecad5758ed2cd78338312e0e88760fb31e27/CFStream.c#L1019-L1090)
(APSL 2.0) dispatches open, close and read to `NSInputStream` for Objective-C
streams; this is a separate contract from exporting the class pointer.
The vendored GNUstep Base test `Tests/base/NSStream/memandfile.m` passed
both file-to-memory and memory-to-file checks as native Linux code. It does
not exercise the CoreFoundation bind or the Security bridge. No upstream
stream code was imported.

### KeyCastr after the CoreFoundation stream class

The CoreFoundation host image now exports the same GNUstep `NSInputStream`
class and metaclass as Foundation. A compiled Intel guest verifies the
CoreFoundation binding ordinal, class identity, partial reads (including
an embedded zero), end-of-file, close and the missing-file error in both
fixup formats. The unmodified KeyCastr 0.11.1 advanced past Sparkle's class
import and exited 1 before `LC_MAIN` at:

```text
Sparkle: missing strong import _CFArrayGetCount from host image /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation
```

No KeyCastr stream read or update verification ran. The test uses the
Objective-C stream methods directly and does not establish CFReadStream
toll-free bridging.

### KeyCastr after the read-only CoreFoundation array calls

`CFArrayGetCount` and `CFArrayGetValueAtIndex` now expose count and borrowed
element lookup for Foundation-backed arrays. Sparkle uses the pair to check
for one item and retain it from the array returned by its legacy DSA key
import. The compiled fixture verifies immutable and mutable array counts,
the exact returned object, and that the array's element is destroyed once
its owner releases it. No Security import or signature behavior is implied.

The unmodified KeyCastr release under Xvfb advanced to libSystem:

```text
Sparkle: missing strong import ___fpclassifyd from host image /usr/lib/libSystem.B.dylib
```

It exited 1 before `LC_MAIN`.

### KeyCastr after double classification

Sparkle's `SUAppcastDriver.m` compares its failure expiration interval's
classification with `FP_ZERO`. The Intel call at `0x1561e` compares `%eax`
with `3`, matching the [Darwin libSystem ABI](host-frameworks.md#libsystem-double-classification).
The compiled guest verifies the category values and exception behavior.
With the export present, unmodified KeyCastr advanced to:

```text
Sparkle: missing strong import _dispatch_queue_attr_make_with_qos_class from host image /usr/lib/libSystem.B.dylib
```

This run exited 1 before `LC_MAIN`. No Sparkle queue was created and no
KeyCastr window or overlay appeared.

### KeyCastr after private serial queues

At Intel address `0x3d2d4`, Sparkle asks for serial queue attributes with
QoS `0x19` and relative priority `0`, retains the result with ARC, then
passes it to `dispatch_queue_create` for its Markdown release-note loader.
The [private-queue fixture](host-frameworks.md#libsystem-private-serial-queues)
verifies attribute and queue ownership and callback ordering.

Unmodified KeyCastr under Xvfb now binds past both queue imports and exits
1 before `LC_MAIN` at:

```text
Sparkle: missing strong import _objc_exception_throw from host image /usr/lib/libobjc.A.dylib
```

The queue callbacks ran only in the fixture. KeyCastr did not open a window.

LLVM's `--unwind-info` reports 27 LSDA descriptors and one personality in
this Sparkle slice. Its personality slot at `0x55090` binds
`___objc_personality_v0`; it also imports `__Unwind_Resume`.
This identifies exception metadata the runtime must understand, without
showing which paths execute during startup. Do not treat exporting the
throw function alone as guest exception support.

## Gaps as recorded before that run

Closed on 2026-12-05: the launcher's graph policy, a subclassable `NSObject`,
registration of classes with protocols and properties, and the ARC
return-value entry points. `NSBundle`, `NSString`, `NSApplication` and
`NSWorkspace` exist only as declared classes without behavior.

Still open, in the order the program reaches them:

2. **Foundation behavior**: `+[NSBundle mainBundle]`, `-bundlePath`,
   `-pathComponents`, `-[NSArray count]`, `-subarrayWithRange:` and
   `+[NSString pathWithComponents:]` on real objects. A probe showed
   GNUstep base answering this exact sequence through the GNU runtime's C
   API; see the [framework strategy](framework-strategy.md). The adapter
   that lets this Mach-O image reach it is not written yet.
5. **Nib loading**: a `NIBArchive` reader, `NSCustomObject` and
   `NSClassSwapper` instantiation, outlet connection, and at least inert
   `NSMenu`/`NSMenuItem` decoding. The launcher of that time rejected
   `NSMainNibFile`.
6. **`NSWorkspace`**, with `-launchApplication:` reporting failure rather
   than pretending to start the parent application.
7. **`-[NSApplication terminate:]`** and exit status propagation without a
   window.

Darling's Foundation, AppKit (Cocotron) and nib loading at the pinned
revisions should be reviewed for items 2, 5 and 6 before writing code.

## Reproduction

### GNUstep Calculator reference

[`gnustep/tests-examples` at `33ee754736e5df3c019b0b5d70970c646e8d92ba`](https://github.com/gnustep/tests-examples/tree/33ee754736e5df3c019b0b5d70970c646e8d92ba/gui/Calculator)
provides `gui/Calculator`. The six C/Objective-C source and header files
retain their FSF copyright and GPL-2.0-or-later grants in the upstream tree;
no source or images were imported here. The fetched GitHub source archive had
SHA-256 `608f6275f0c1664d4e62deda6de2777a109784a8e2de47336b643df1701ed2fc`.

With Clang 21 and the vendored GNUstep GUI/Base/libobjc2, the unmodified source
built as Linux ELF. Its `Calculator.app` window mapped at 225×111 under
Xvfb. Independent pointer events for `2`, `+`, `3`, `=` produced `5` both
in `-[CalcFace setDisplayedNumber:withSeparator:fractionalDigits:]` and in
the rendered display.

A separate SDK-free build cross-compiled the same three `.m` files using
scratch headers for their Darwin declarations and GNUstep's pool macros.
Before the libSystem power export, the Intel Mach-O exited 1 before
`LC_MAIN` at the missing `_pow` import. Afterward, the ordinary `macho-run`
reached `LC_MAIN` and displayed a viewable 225×111 window for both chained
and classic fixups. Independent X11 clicks on `2`, `+`, `3`, `=` produced
display pixels matching the native `5`. With chained fixups, `2.5 + 3 =`
displayed `5.5000000`; a breakpoint verified the guest called the new
bridge with base `0.1` and exponent `1`. Each Xvfb probe stopped the guest
after measurement; this does not verify Calculator's normal quit path.
This is a source-built Mach-O example, not an unmodified macOS release.
Darling's pinned
[`src/libm/Source/Intel/xmm_power.c`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/libm/Source/Intel/xmm_power.c)
has an Apple copyright notice, no file-local grant, and implements special
values and floating-point exceptions as well as finite powers. It was read
as a reference only. The [libSystem fixture](host-frameworks.md#libsystem-double-precision-power)
checks the bridge separately from the GUI.

### KeepingYouAwake

```sh
curl -fsSLO https://github.com/newmarcel/KeepingYouAwake/releases/download/1.6.8/KeepingYouAwake-1.6.8.zip
sha256sum KeepingYouAwake-1.6.8.zip
unzip -q KeepingYouAwake-1.6.8.zip
launcher='KeepingYouAwake.app/Contents/Library/LoginItems/KeepingYouAwake Launcher.app/Contents/MacOS/KeepingYouAwake Launcher'
llvm-objdump-21 --macho --arch=x86_64 --bind --lazy-bind -d "$launcher"
build/dev/bin/macho-inspect --fixups "$launcher"
scripts/compare-dyld-info.py build/dev/bin/macho-inspect llvm-objdump-21 "$launcher"
```
