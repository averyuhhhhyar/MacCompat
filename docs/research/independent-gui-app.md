# Independent Intel GUI application trace · 2026-12-05

This records the first application MacCompat did not build itself. It was
inspected, mapped and bound, **not executed**. Nothing from the application
is stored in the repository.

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
* `macho-run` with the ColorWindow compatibility root stops with
  `missing dependency /System/Library/Frameworks/Foundation.framework/Versions/C/Foundation`.

## Gaps before this program can run

In the order the program would reach them:

1. **Launcher graph policy.** `macho-run` accepts exactly AppKit,
   CoreGraphics and libobjc, optionally libSystem. This program has
   Foundation and no CoreGraphics.
2. **A Foundation provider** with real `NSBundle`, `NSString` and `NSArray`
   objects, and `NSObject` exported from libobjc as a bindable class and
   metaclass that a guest class can inherit from.
3. **Class registration** for an image with a protocol list and property
   metadata, which `src/objc/image.cpp` currently rejects.
4. **`objc_retainAutoreleasedReturnValue`** and autoreleased returns from
   provider methods.
5. **Nib loading**: a `NIBArchive` reader, `NSCustomObject` and
   `NSClassSwapper` instantiation, outlet connection, and at least inert
   `NSMenu`/`NSMenuItem` decoding. `macho-run` currently rejects
   `NSMainNibFile`.
6. **`NSWorkspace`**, with `-launchApplication:` reporting failure rather
   than pretending to start the parent application.
7. **`-[NSApplication terminate:]`** and exit status propagation without a
   window.

Darling's Foundation, AppKit (Cocotron) and nib loading at the pinned
revisions should be reviewed for items 2, 5 and 6 before writing code.

## Reproduction

```sh
curl -fsSLO https://github.com/newmarcel/KeepingYouAwake/releases/download/1.6.8/KeepingYouAwake-1.6.8.zip
sha256sum KeepingYouAwake-1.6.8.zip
unzip -q KeepingYouAwake-1.6.8.zip
launcher='KeepingYouAwake.app/Contents/Library/LoginItems/KeepingYouAwake Launcher.app/Contents/MacOS/KeepingYouAwake Launcher'
llvm-objdump-21 --macho --arch=x86_64 --bind --lazy-bind -d "$launcher"
build/dev/bin/macho-inspect --fixups "$launcher"
scripts/compare-dyld-info.py build/dev/bin/macho-inspect llvm-objdump-21 "$launcher"
```
