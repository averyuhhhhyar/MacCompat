# Host-implemented system images · 2026-12-05

A guest's system libraries are not Mach-O files. Each is a
`macho::HostImage` (`logic_compat/macho/host_image.hpp`): an install
name plus either a table of symbol name, host address and size, or a
`resolve` callback, or both, with table entries taking precedence.
`bind_graph` binds a load command whose path equals a host image's install
name straight to those addresses when no file for that path exists under the
dependency root. A host image has no mapping, dependencies or initializers.
A bind addend must stay inside the declared size, and a symbol of size zero
accepts only a zero addend.

Because Darwin and Linux share the System V x86_64 calling convention, a
guest call lands directly in a host-compiled function, and no cross-compiler
is needed to produce the system images. `runtime::host_image_stubs()`
renders them as TAPI v4 `.tbd` files, so test programs link against exactly
the symbols the launcher provides.

`runtime::host_images()` (`compat/runtime/gnustep_images.cpp`) offers:

| Install name | Contents |
|---|---|
| `/usr/lib/libobjc.A.dylib` | The table in `compat/objc/gnu/adapter.cpp`: Darwin-contract messengers, and libobjc2's own functions for ownership, weak references, properties, associated objects, `@synchronized` and class queries |
| `/usr/lib/libSystem.B.dylib` | The table described [below](#libsystem) |
| `/usr/lib/libcompression.dylib` | [Deferred dependency](#deferred-libcompression-load); all symbol imports are rejected |
| IOKit | `IOPMCopyAssertionsByProcess` with the [missing power service behavior](#iokit-power-assertions) |
| ImageIO | With AppKit enabled, [PNG-backed icon sources and PNG destinations](#imageio-icon-export) |
| Security | [Failure-only adapter](#security-failure-behavior) for the Intel Sparkle imports in Sloth and KeyCastr |
| ServiceManagement | [Job-service unavailable behavior](#servicemanagement-job-failures) and the system/user domain constants |
| SystemConfiguration | `SCDynamicStoreCopyConsoleUser` with the [no-console-session behavior](#systemconfiguration-console-user) |
| ApplicationServices | `GetProcessForPID` and `CopyProcessName` from the [Process Manager subset](#applicationservices-process-names) |
| WebKit | With AppKit enabled, [scrollable text for in-memory release notes](#webkit-release-notes) and the seven classes imported by Sparkle |
| Foundation, CoreFoundation | GNUstep Base provides Foundation classes and C exports; CoreFoundation uses an [explicit table of Foundation-backed exports](#corefoundation-foundation-backed-exports) and `___CFConstantStringClassReference`. Foundation also supplies [`NSZeroRect`](#foundation-nszerorect) and [URLSession downloads](#foundation-urlsession-downloads) |
| AppKit, CoreGraphics | The vendored GNUstep gui library the same way, plus `NSApplicationMain`, graphics-context operations, mutable path construction, and [input idle time](#coregraphics-input-idle-time) |
| Cocoa | With AppKit enabled, resolves supported AppKit and Foundation re-exports, including MacCompat's `NSApplicationMain`; C and Objective-C class exports must belong to one of those providers |
| Quartz | With AppKit enabled, exports the `QCView` class and metaclass. It supports decoding and layout as an `NSView`; composition loading and rendering are unavailable |
| QuartzCore | With AppKit enabled, provides `CAShapeLayer` and `CABasicAnimation` for [path overlays and opacity fades](#quartzcore-shape-overlays) |
| Carbon | With AppKit enabled, exports the five [keyboard-layout symbols](#carbon-keyboard-layout) used by `KCVisualizer` |
| CoreServices | [Legacy type identifiers](#coreservices-legacy-type-identifiers), plus `UCKeyTranslate` for live Carbon keyboard-layout snapshots with AppKit enabled |

`macho-run EXECUTABLE [ARG ...]` binds an executable against these images and
calls `runtime::run_main`, which registers each image's Objective-C metadata
and runs its initializers, dependencies first, then calls `LC_MAIN`.
For a canonical executable in `.app/Contents/MacOS`, `Contents` bounds
the file dependency search so both `MacOS` and `Frameworks` are reachable.
A standalone executable uses its containing directory. `launch.fixture`
checks internal framework symlinks, both `@executable_path` and `@rpath`
loads, and rejection of a framework symlink to a file outside `Contents`.

The Cocoa-linked `appkit.window` fixture calls Foundation's `NSHomeDirectory`
and `NSString`, and loads its nib through the AppKit `NSApplicationMain`
override. Under Xvfb the external observer checks the window lifecycle in
both fixup formats. Three strong imports are rejected at bind time when
linked specifically to Cocoa: the libSystem function `getpid`, libobjc's
`Protocol` class and the unsupported Core Data class `NSPersistentContainer`.
This fixed host image does not implement re-export traversal for Mach-O
libraries.

The same fixture decodes a `QCView` in the nib, connects its outlet and
checks its class, frame and window. The three Quartz Composer methods used
by KeyCastr return false: `loadCompositionFromFile:` and `startRendering`
report the unsupported operation, and `isRendering` reports no rendering.
Only ordinary view archive keys are honored. Quartz rejects strong imports
of `PDFView` and AppKit's `NSView` class at bind time.

## CoreGraphics input idle time

`CGEventSourceSecondsSinceLastEventType(1, 0xFFFFFFFF)` reads the
selected X11 display's Screen Saver idle counter and converts
milliseconds to a `double` in seconds. It opens a display connection
for the query and closes it before returning. It cannot see input
outside that display, including compositor-global activity on
Xwayland. Private/combined state, specific event types, a missing
display, a disabled server extension, and a build without the optional
libXss development files all return zero. Sparkle treats zero as
recent input.

`appkit.input-idle` checks both Mach-O fixup formats. The guest checks
the zero result without a display and for unsupported arguments.
With libXss and Xvfb, it checks that the idle time advances in seconds
on a private server and returns zero when the extension is disabled.

## CoreServices legacy type identifiers

CoreServices exposes three read-only LP64 pointer slots:
`kUTTypeApplication` (`com.apple.application`), `kUTTypeBundle`
(`com.apple.bundle`) and `kUTTypePNG` (`public.png`). They hold immutable
GNUstep strings retained for the process lifetime and are available
without AppKit. The separate `UniformTypeIdentifiers` object API and
LaunchServices type queries are outside this subset. GNUstep's
`iconForFileType:` still uses its extension lookup; native icon fallback
for the application and bundle identifiers was not verified.

`coreservices.uti` loads the slots through both Mach-O fixup formats,
compares the strings in Objective-C and checks balanced CF retain and
release. `appkit.imageio` passes the imported `kUTTypePNG` to
`CGImageDestinationCreateWithURL` and verifies the resulting PNG pixels.

## Foundation NSZeroRect

Foundation exports `_NSZeroRect` as read-only, 8-byte-aligned data:
32 bytes holding Intel `NSRect`'s four consecutive positive-zero doubles
in origin-x, origin-y, width, height order. GNUstep Base supplies only a
source-level constant. The explicit host symbol records the whole object's
size so the binder can resolve interior offsets as well as the base address.

`launch.fixture` reads the rectangle and a separately bound pointer to
its height at byte 24 through both Mach-O fixup formats, including
with AppKit disabled.

## Foundation URLSession downloads

The normal build enables the vendored `NSURLSession` and
`NSURLSessionConfiguration` classes on system libcurl. They bind
through the existing Foundation resolver, without a second
Foundation implementation or a guest libdispatch dependency.
`LOGIC_GNUSTEP_URLSESSION=OFF` disables those classes.

`foundation.urlsession` uses the same delegate-based download path as
Sparkle: default configuration, main operation queue, `downloadTaskWithRequest:`,
`resume`, progress, `cancel`, temporary file delivery, completion and
`finishTasksAndInvalidate`. Its private HTTP server binds only to
`127.0.0.1`. Both fixup encodings check redirects without intermediate
bodies, 200 and 404 responses, empty files, truncation and cancellation.
The fixture verifies the main-thread callbacks and reads/removes a
successful download during its callback. It rejects duplicate or
misordered completion and checks that failed downloads leave no file.

The local GNUstep fixes keep failed transfers out of the successful file
callback, finish invalidation on idle sessions, and resume redirects
outside libcurl's callbacks. Redirects are limited to 20, to HTTP(S)
targets, with HTTPS-to-HTTP downgrades rejected. The loopback tests
reject a redirect loop and a `file:` target. An out-of-tree HTTPS probe
rejected an untrusted loopback certificate and downloaded the same response
when its fixture CA was explicitly configured. This verifies Sparkle's
download path, not background sessions, a full native ATS policy, or an
application update.

## CoreFoundation Foundation-backed exports

CoreFoundation binds the thirteen Foundation class names used by
Sloth's Intel Sparkle to their existing GNUstep classes. This includes
collections, data, dates, exceptions, invocations, locales, URLs and
user defaults. The exports do not change class identity or widen the
provider's Objective-C namespace beyond this set.

`___NSArray0__` and `___NSDictionary0__` are LP64 pointer slots
containing immutable, initially empty collections. The three
`kCFBundle*Key` data exports are slots containing the GNUstep strings
`CFBundleIdentifier`, `CFBundleName` and `CFBundleVersion`.
`CFBooleanGetValue` retrieves the value of a Foundation-backed boolean.
The C return is one byte. Native CF runtime objects are outside this subset.

`corefoundation.classes` checks both fixup formats without a display.
Its constructor reads the singleton slots before `main`; the program
checks all thirteen class identities, builds a collection, mutates a
separate mutable collection, and checks key strings and both boolean
values.

### Named-domain CFPreferences

`CFPreferencesCopyAppValue` reads a named application domain and
returns a retained immutable property-list value, or null. The
pointer slots for `kCFPreferencesCurrentUser` and
`kCFPreferencesAnyHost` contain stable Foundation strings. The set and
synchronize functions accept that sentinel pair. A null value deletes
a key. Updates are visible in the process immediately and persist on
successful `CFPreferencesSynchronize`, whose return is a one-byte
Boolean. Failed synchronization preserves pending updates for retry.

`compat/corefoundation/gnustep/cf_preferences.m` stores binary plists under
`$GNUSTEP_HOME/CFPreferences` (the launcher sets `GNUSTEP_HOME` from
`LOGIC_COMPAT_HOME` or its documented fallback). Domain names use
ASCII letters, digits, dot, dash or underscore, with a maximum length
of 200 and no initial dot. The store rejects symlinked directory and
domain entries and limits files to 4 MiB. A writer locks the directory,
reloads the latest domain, merges only its pending keys and atomically
replaces the file. Readers see the old complete file or the new one.

The subset has no global or registration-domain search, user/host
enumeration, sharing with `NSUserDefaults`, or implicit flush at exit.
It does not import native macOS preferences. There was no comparison
with a running macOS system.

`corefoundation.preferences` uses separate `macho-run` processes with
one scratch home per fixup format. It verifies immediate reads,
retained values, mutable-input snapshots, domain separation, write
and delete persistence, merging with another process's commit, and
failed synchronization followed by retry. Unsupported scope and
invalid paths, corrupt plists and symlinks are exercised without
altering the outside target.

### CoreFoundation bundle info dictionaries

`CFBundleCopyInfoDictionaryInDirectory` takes a file URL for a bundle
directory and returns a retained immutable dictionary read from disk on
each call (`compat/corefoundation/gnustep/cf_bundle.m`). It looks in `Contents`, then
`Resources`, then the directory itself; a `.framework` path tries
`Resources` first. `Info-macos.plist` overrides `Info.plist`. XML and
binary property lists are decoded by GNUstep.

A missing or unreadable directory or file, a file over 256 KiB, a
non-regular file, malformed data, a GNUstep-only plist format or a
non-dictionary root gives an empty dictionary. A null argument, a
non-URL object, a non-file URL or a file URL naming another host gives
null. Differences from the Apple-origin source Darling uses: the result
is immutable and has no private plist-URL key, file names are matched
exactly, platform-qualified keys are not merged, and the obsolete
`Support Files` layout is not searched. None of this was compared with
macOS.

`corefoundation.bundle-info` runs in both fixup formats. A guest reads
an XML plist, replaces the bundle directory with one holding a binary
plist, and reads the new value from the same URL while the first owned
dictionary stays valid after its autorelease pool is gone. It also
covers a flat bundle with a UTF-8 byte-order mark, a versioned
framework reached through a `Resources` symlink, the platform override
without an XML declaration, and each failure above including a FIFO.
An out-of-tree libFuzzer harness drives the same entry point; see the
[handover](../astra-handover.md#verification).

### CoreFoundation string-encoding conversion

`CFStringConvertIANACharSetNameToEncoding` returns a 32-bit
`CFStringEncoding`, or `kCFStringEncodingInvalidId` (`0xFFFFFFFF`).
Names are compared without regard to ASCII case and must match in full:

| Names | Result |
|---|---|
| `utf-7`, `utf-8`, `utf-16`, `utf-16be`, `utf-16le`, `utf-32`, `utf-32be`, `utf-32le` | The Unicode encoding forms |
| `iso-8859-1` to `iso-8859-16` | `0x0201` to `0x0210` |
| `windows-N`, `cpN` | Code pages 437, 850, 866, 874, 932, 936, 949, 950, 1250 to 1258, 1200, 1201, 65000, 65001, 65005, 65006 and 28591 to 28606 |
| `macintosh`, `us-ascii`, `shift_jis`, `euc-jp`, `iso-2022-jp`, `iso-2022-kr`, `euc-kr`, `gb2312`, `gb18030`, `big5`, `koi8-r`, `koi8-u` | Their CF encodings |

A null argument or an object that is not a string gives the invalid
value. Aliases that macOS resolves through ICU (`latin1`, `utf8`), the
`x-mac-` names and the remaining canonical names are not recognized;
the reference also tolerates trailing text after a number, which this
does not. `CFStringConvertEncodingToNSStringEncoding` follows the
reference rule for every input. Whether `NSString` can then decode a
given encoding depends on GNUstep and its iconv tables.

`cf-string-encoding.unit` checks each family, 21 rejected names and all
sixteen small conversions. `corefoundation.classes` repeats Sparkle's
sequence in a guest in both fixup formats: a charset name is converted
twice and the result decodes UTF-8, ISO 8859-1, Windows-1252,
ISO 8859-15 and ASCII bytes through `-[NSString initWithData:encoding:]`.

## libSystem assertion failure

`__assert_rtn`, imported as `___assert_rtn` in Mach-O, takes function
and file strings, a signed 32-bit line number, and the failed expression.
It writes to stderr and terminates with `SIGABRT`. A null function omits
the function field. The Intel all-ones pointer `(const char*)-1` selects
the legacy ``file:line: failed assertion `expression'`` diagnostic and
is never dereferenced. The adapter does not set Darwin CrashReporter
metadata.

`launch.fixture` checks the complete diagnostic line and `SIGABRT`
for all three forms in both Mach-O fixup formats.

## libSystem byte clearing

`__bzero`, imported as `___bzero` in Mach-O, takes a destination and
a 64-bit byte count. The adapter clears exactly that range and leaves the
destination in RAX, matching the Intel behavior
[recorded by Darling](darling-reuse.md#libsystem-byte-clearing) despite
the `void` declaration. A zero count returns the pointer unchanged
without accessing memory, including for a null destination. A nonzero
count requires a writable range.

`launch.fixture` checks counts of 0, 1, 7 and 1,024 at an unaligned
address, the bytes on either side, the returned pointer, and `(NULL, 0)`
in both Mach-O fixup formats. Sparkle's Intel code uses the import to
clear 1,024-byte path buffers.

## libSystem unified logging

Sparkle's Intel `os_log_create` call passes the subsystem and category in
RDI and RSI. It stores the returned handle and releases the old value
under ARC. The adapter interns copied names, keeps one reference per
pair until process exit and returns a separate +1 reference on each call.
`os_log_type_enabled` returns a boolean for a recognized handle and
level under `LOGIC_COMPAT_LOG_LEVEL`.

The two observed emitters, `_os_log_impl` and `_os_log_error_impl`, take
the same six register arguments: DSO pointer, log handle, 8-bit type,
format pointer, record pointer, and 32-bit record size. Both use the
same implementation. In Sparkle both records are 12 bytes:
`02 01 42 08` followed by the unaligned 64-bit pointer to the formatted
`NSString`. The four prefix bytes indicate a non-scalar record, one
command, a public Objective-C value, and an eight-byte payload. Sparkle's
format is exactly `%{public}@`.

The adapter emits that form (including nil as `(null)`) with subsystem
and category through the project logger. Darwin default/info map to
info, debug to debug, error to error, and fault to critical. Private,
other-format, malformed and non-string records are dropped. The
adapter has no `logd` persistence, `OS_ACTIVITY_DT_MODE` output policy,
or other unified-log entry points or objects.

`libsystem.os-log` uses Clang-generated records and checks ARC handle
identity and lifetime, public info and error messages, three configured
thresholds, and silence for private and invalid records in both Mach-O
fixup formats.

## libSystem bounded random numbers

`arc4random_uniform`, imported as `_arc4random_uniform`, takes an
unsigned 32-bit exclusive bound in EDI and returns an unsigned 32-bit
value in EAX. Sparkle's Intel call passes `UINT32_MAX` and boxes the
result with `numberWithUnsignedInt:`. MacCompat binds the import
directly to the host's `arc4random_uniform` (glibc 2.36 or newer).
The host returns zero for bounds zero and one and supplies unbiased
values below every positive bound.

`launch.fixture` checks the exact zero and unit results and checks
range over repeated calls with both power-of-two and other bounds,
including `0x80000001` and `UINT32_MAX`, in both Mach-O fixup formats.
These checks verify the binding and range contract; randomness and
uniformity come from the host implementation.

## libSystem descriptor close

`close`, imported as `_close`, takes a signed 32-bit descriptor in EDI
and returns 0 or −1 in EAX. Sparkle's Intel slice calls it after
`mkstemps` and `fchown`. MacCompat
attempts one Linux close on the shared descriptor table, preserves host
`errno`, and writes the translated failure to the thread-local Darwin
`__error()` slot. Success leaves that slot alone. Linux may release the
descriptor before reporting an error, so the adapter does not retry.
Guest cancellation, guarded descriptors and kqueue bookkeeping are
outside this subset.

`launch.fixture` writes through inherited fd 9, closes it, then checks
that a write and repeated close each fail with Darwin `EBADF` (9) in
both Mach-O fixup formats. `darwin-io.unit` checks that an invalid
descriptor preserves the host errno. An out-of-tree syscall injection
checks one attempt and translation for `EINTR`, `EDQUOT`, `ENOSPC` and
`EIO`; it does not simulate a filesystem.

## libSystem stream closure

The Intel Sparkle path opens `SystemVersion.plist` with `fopen("r")`
and passes the resulting pointer to stdio calls, including
`fseek`, `ftell`, `rewind`, `fread`, and `fclose`.
MacCompat exposes its host-backed streams as opaque handles.
`fopen` supports `r`, `rb`, `w` and `wb`.
`fclose` takes the stream pointer in RDI and returns
zero or Darwin EOF (`-1`) in EAX. It flushes buffered output and
consumes the handle even if flushing fails. Null returns EOF with
Darwin `EFAULT`. Failures translate errno; success preserves the
guest errno, and both preserve host errno.

This subset does not support Darwin's `FILE` layout, inlined stdio
macros, guest cancellation, or foreign or already-consumed handles.
The launcher fixture checks buffered bytes written on close, descriptor
invalidation on success and `/dev/full` failure, `ENOSPC`, a read-only open and close,
and null, missing-path and invalid-mode errors in both fixup formats.
A full nonblocking pipe in `darwin-io.unit` verifies Linux `EAGAIN`
translates to Darwin 35 and the descriptor still closes.

## libSystem stream reads and positioning

Intel `fread` uses 64-bit item sizes, counts and results. `fseek`
takes a signed 64-bit offset, and `ftell` returns one. The bridge
accepts the three Darwin seek origins (`0`, `1`, `2`) and delegates
buffer and position accounting to host stdio. `fread` returns
whole items, keeps guest errno on EOF, and translates I/O errors.
Zero-sized transfers do nothing; size/count multiplication
overflow returns zero with Darwin `EINVAL`. `rewind` clears the
host stream's indicators even when the seek fails.

Both Mach-O fixup formats test a position beyond 4 GiB, all three
seek origins, partial items, EOF, and reading again after rewind.
The I/O unit test checks a nonblocking pipe (`EAGAIN` and `ESPIPE`)
and confirms failed rewind clears the error indicator. The supported
use is reading regular files and exposing host failure behavior
for non-seekable streams. `ftell` on output follows host buffering
behavior; Darwin libc can flush before calculating the position.

## libSystem effective user ID

`geteuid`, imported as `_geteuid`, has no arguments and returns an
unsigned 32-bit UID in EAX. It queries the launcher's effective UID
without changing guest errno. This is the host credential used by
the descriptor and filesystem adapters; there is no guest credential
virtualization. `launch.fixture` checks `id -u` and unchanged guest
errno in both fixup formats.

## libSystem formatted string input

`sscanf` takes C string pointers in RDI and RSI and returns the signed
assignment count (or `EOF`) in EAX. For the `"%d.%d.%d"` call observed
in KCVisualizer and Sparkle, the three output pointers are passed in
RDX, RCX and R8 and AL is zero. The variadic adapter passes the native
Intel argument list to host `vsscanf`; it never passes a guest `FILE`.
EOF and matching failures preserve guest errno unless the host scan
sets an error. A null input or format returns EOF with Darwin `EFAULT`,
a compatibility-layer check.

The launcher fixture checks complete and partial version scans, input
mismatch and EOF, untouched output fields, and a five-output call
that uses the stack in both fixup formats. Host format and locale
rules apply; Darwin-specific extensions and other format differences
have not been validated. The verified GCC/glibc build links
`__isoc23_vsscanf@GLIBC_2.38`.

## Distributed keyboard-layout notification

The GUI build exports `CFNotificationCenterGetDistributedCenter`,
`CFNotificationCenterAddObserver`, and `CFNotificationCenterRemoveObserver`
for KCVisualizer's keyboard-source observer. The center is an opaque
process-local handle. Registration supports the
`kTISNotifySelectedKeyboardInputSourceChanged` name, a null object filter
and immediate-delivery behavior (`4`, a signed Intel LP64 `CFIndex`).
Removal matches the observer pointer and accepts that name or a null name.

A private X11 connection selects map, new-keyboard and group-state
events for the core keyboard. GNUstep polls the connection on the main
run loop in default, modal and event-tracking modes. It coalesces one
queued batch into a callback with the original observer pointer, the
Carbon notification name, and null object and user info. The adapter
rechecks registrations before calling them so removal during dispatch
takes effect. Removing the last observer closes the connection.

`appkit.keyboard-observer` verifies real US → German → US map changes on
private Xvfb in both fixup formats. Each callback reads and translates
the current layout, and the remaining observer proves the second change
occurred while the removed observer stayed silent. This does not implement
cross-process delivery, general CF center APIs, suspension queues, or
registration/removal off the main thread. There is no separate group-switch
or native macOS oracle. Without an XKB-capable display the getter still
returns the process-local handle, but registration cannot start delivery.

## libSystem descriptor opening

`open` translates the Intel Darwin access mode and the nonblocking,
append, no-follow, create, truncate, exclusive, no-controlling-terminal,
directory, and close-on-exec flags. It consumes the promoted 16-bit
Darwin mode argument only with `O_CREAT`. Unknown flags fail with
Darwin `EINVAL`.

For read-only `O_SYMLINK` (optionally with `O_CLOEXEC`), an ordinary
file opens for reading. If the last component is a symlink, it opens
as a Linux path descriptor for operations such as `fchown` and `close`.
Neither host call follows the final symlink. Guest cancellation, other
flag combinations with `O_SYMLINK`, and reads from a link descriptor
are outside the supported subset. `launch.fixture` checks creation
mode and content, exclusivity, append, dangling-link behavior,
ownership, and invalid flags in both Mach-O fixup formats.

## Mach absolute time and timebase

`mach_absolute_time` returns unsigned 64-bit Linux monotonic nanosecond
ticks. The host epoch is local to the boot/clock namespace and excludes
suspend. `mach_timebase_info` writes two adjacent 32-bit fields (both
one) and returns Mach status rather than errno. Passing null returns
`KERN_INVALID_ARGUMENT` (4). If the host clock cannot be read, the
no-error-return time function terminates rather than fabricating ticks.
The fixture checks the monotonic result, layout, scale, and error
contract in both fixup formats.

## CoreData binding descriptors

The CoreData host image exposes `NSAttributeDescription` from
`compat/coredata/`, a subclass of `NSPropertyDescription` backed by
GNUstep Foundation. It supports a
copied `name`, retained `defaultValue` and a native unsigned 64-bit
`attributeType` in the Intel guest ABI. ShortcutRecorder imports the
attribute class to describe the two transformer binding options,
using type `700` and empty-string defaults.

`coredata.descriptors` binds the class and metaclass through the CoreData
install name and verifies class identity, property independence,
copying, retention and full-width type values in both Mach-O fixup
formats without a display. Managed objects, models, stores, coding,
and any CoreData integration with AppKit bindings are unsupported.

## libSystem temporary paths

`mkdtemp` and `mkstemps` accept writable templates with six `X`
placeholders at the end or immediately before the preserved suffix.
They create directories with owner-only access and files with
owner-only read/write access, subject to the process umask. The
directory call returns the original template pointer, and the
file call returns an open host descriptor. Invalid suffix lengths
or a slash in the suffix fail with Darwin `EINVAL`; native I/O
failures use the guest errno slot. The fixture verifies mutated names,
independent files, suffix, modes, file contents and failures in
both fixup formats.

## libSystem extended attributes

Sparkle's Intel calls query and remove `com.apple.quarantine` with
`XATTR_NOFOLLOW` (`1`). The bridge supports path-based get and remove
for ordinary Linux `user.*` attributes. It prefixes the guest name
with `user.` even if the supplied name resembles a host namespace.
A null buffer queries size, a small buffer reports `ERANGE`, and
Linux `ENODATA` becomes Darwin `ENOATTR` (93). No-follow operations
act on the last path component rather than its target. Position must
be zero; only the no-follow option is supported. Resource-fork
offset I/O, AppleDouble, system attributes, and host symlink user
attributes unavailable on a given filesystem remain unsupported.

The launch fixture checks the returned binary contents, size queries,
missing paths and attributes, removal, and final symlinks in both
fixup formats.

## libSystem descriptor ownership

`fchown`, imported as `_fchown`, takes a signed 32-bit descriptor in EDI
and unsigned 32-bit owner and group IDs in ESI and EDX. It returns 0
or −1 in EAX. An all-ones ID leaves that field unchanged. Sparkle
calls it with a descriptor obtained using Darwin `O_SYMLINK`. The
adapter uses the host's `fchownat` with `AT_EMPTY_PATH`, so a host
`O_PATH | O_NOFOLLOW` descriptor names the link itself.
Linux enforces permissions using the launcher's credentials.

Failures set Darwin errno and leave host errno alone. Successful calls
preserve the guest errno. Negative descriptors return `EBADF`; none
can select the Linux current directory. This subset covers files and
links. It does not emulate Darwin's non-vnode checks for sockets and
other special descriptors, or provide guest `open(O_SYMLINK)`.

`launch.fixture` inherits a regular file and dangling-link descriptor
and checks their metadata, independent unchanged-ID sentinels,
preserved guest errno and invalid descriptors in both fixup formats.

## CoreFoundation array reads

Darling's pinned [Apple-origin `CFArray.c`](https://github.com/darlinghq/darling-corefoundation/blob/5e72ecad5758ed2cd78338312e0e88760fb31e27/CFArray.c#L552-L596)
(APSL 2.0) dispatches Objective-C arrays to `count` and `objectAtIndex:`.
The bridge reuses those methods on GNUstep `NSArray` and its subclasses;
the index and returned count use Darwin's signed LP64 `CFIndex`. The returned
element is borrowed. The compiled `corefoundation.classes` fixture checks
the empty singleton, mutable counts after insertion and removal, object
identity and deallocation after removing the last owner, in both fixup
formats. The subset has no native `CFArray` storage or callback implementation.
Invalid or out-of-range arguments are outside the tested contract. No
Darling source was copied.

## libSystem double-precision power

The Intel GNUstep Calculator build imports `_pow` from libSystem for a
two-`double` argument and one-`double` result. The adapter uses the host
math library, leaves guest and host errno unchanged, and lets its
floating-point exceptions propagate. The pinned Darling
[`pow(3)`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/libm/man3/pow.3)
and [Intel implementation](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/libm/Source/Intel/xmm_power.c)
were references; no code was copied.

The SDK-free `launch.fixture` runs `macho_math_app.c` through the actual
libSystem export in both fixup encodings. It checks a decimal digit weight,
the invalid exception on a negative base with nonintegral exponent, and
signed infinity with divide-by-zero for a negative zero base. It also checks
the pre-existing invalid flag and guest errno survive the later call.
Other math exports, bit-for-bit results, NaN payloads and nondefault
rounding modes have not been verified.

## libSystem double classification

Sparkle imports `___fpclassifyd` and compares its Intel return register
with `3` after passing the preference interval in `%xmm0`.
Darling's pinned [Intel `math.h`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/libm/Source/Intel/math.h#L83-L129)
(Apple-origin APSL 1.1) records the ABI values: NaN `1`, infinity `2`,
zero `3`, normal `4`, subnormal `5`. MacCompat classifies the binary64
bits directly; it needs no foreign math header or floating-point comparison.
The same compiled fixture checks both signs of zero and infinity, normal
and subnormal boundary values, and quiet and signaling NaNs. It also checks
classification itself raises no SSE exception flags. No source was copied.

## libSystem dynamic symbol lookup

`dlsym`, imported as `_dlsym`, takes the Darwin handle and a C symbol name
in RDI and RSI and returns an address in RAX. The launcher accepts
`RTLD_DEFAULT` (`-2`) and adds the Mach-O underscore to a C name of
1–4,095 bytes. During guest registration, initialization, and `LC_MAIN`,
it searches the active bound graph, executable first, then in dependency discovery
order. It returns regular mapped exports or declared exports of
loaded host images. Data lookup returns the symbol's address, including
the address of a pointer slot rather than the stored pointer.

Missing names, unsupported handles or exports, and lookups outside an
active run return null. Runtime lookup does not use native resolver
fallbacks, deferred or unloaded providers, or the host's ELF namespace.
`dlopen`, `dlerror`, re-exports, resolver calls and dyld interposition
are outside this subset. The adapter does not add the unimplemented
CoreFoundation APIs or `AuthorizationExecuteWithPrivileges` queried
by Sparkle and Sloth.

`launch.fixture` checks an initializer lookup, mapped and host function
calls, data identity (including `kCFBundleNameKey`), executable
precedence and misses in both fixup formats. Loader unit tests check
malformed tries and the lifetime and scope of copied host export names.

## libSystem stack protection

The Intel guest imports `___stack_chk_guard` as a data object: eight
64-bit words, with compiler-generated checks reading the first word.
The launcher initializes the whole object once from Linux `getentropy`
before binding or running guest initializers. It fails startup if it
cannot obtain entropy. The guard is separate from the host compiler's
TLS guard and is never logged. `___stack_chk_fail` emits a fixed
diagnostic and aborts without returning.

`launch.fixture` compiles a guest with `-fstack-protector-all` in both
Mach-O fixup formats. It checks the initialized first word from a
guest constructor and a bind to the last word at byte offset 56. A
separate invocation calls the failure handler and verifies `SIGABRT`
with core dumps disabled for the fixture process only.

## libSystem private serial queues

Intel Sparkle passes `NULL`, QoS `0x19` (user initiated) and relative
priority `0` to `dispatch_queue_attr_make_with_qos_class`. It then retains
the attribute as a +0 ARC return and releases the queue returned by
`dispatch_queue_create` as a +1 object. Darling's pinned
[`dispatch/queue.h`](https://github.com/darlinghq/darling-libdispatch/blob/820e37e0e7937d8649e384bf5804f34365ae3646/dispatch/queue.h#L897-L958)
and [`os/object.h`](https://github.com/darlinghq/darling-libdispatch/blob/820e37e0e7937d8649e384bf5804f34365ae3646/os/object.h#L142-L148)
describe the contract (Apache-2.0). The vendored Linux libdispatch implements
the queue behavior. A native probe obtained QoS `0x19`, relative priority
`0`, and two ordered callbacks on worker threads.

The guest bridge holds native queue attributes and owned queues in
Objective-C objects. A borrowed attribute can be reused after its
autorelease pool drains. Private `dispatch_async` callbacks run and release
their captured objects inside a worker autorelease pool, and can submit
work back to the main queue. The compiled `libsystem.dispatch` fixture
verifies FIFO worker callbacks, main-queue completion, and ARC lifetimes.
This subset does not expose global queues, guest concurrent queue
attributes, synchronous submission, or delayed work on private queues.
It does not establish macOS kernel scheduling equivalence. No additional
Darling code was imported.

## libSystem main-queue dispatch

The explicit libSystem image supplies the Intel main-queue and timer
type data symbols and the dispatch functions imported by Sparkle 2.7.0
through `compat/dispatch/`.
The vendored Linux libdispatch schedules async blocks, delayed work
and timer sources. A descriptor watcher drains the queue on GNUstep's
main thread in the default, modal and event-tracking modes; nested
run loops leave pending wakeups for the outer drain.

The main queue token survives ARC ownership messages, and each timer
wrapper owns one native source and cancels it on destruction. libobjc2
copies escaping blocks; once blocks are borrowed. Times and timer
intervals are 64-bit values; the Intel Darwin and Linux `timespec`
layouts used by `dispatch_walltime` are two 64-bit fields.

`libsystem.dispatch` tests both fixup formats without a display:
FIFO and reentrant submission, worker-to-main wakeup, once predicates,
delayed and wall-clock timer callbacks, and cancellation and ARC
release before resume. Queue creation, non-main targets, non-timer
sources, suspension, general dispatch-object operations and other
run-loop modes are outside this subset. No native macOS comparison was run.

## Deferred libcompression load

`macho-run` accepts the libcompression load command when the graph does not
import any symbols from it. Its deferred host image has no exports, resolver,
or initializers. The binder rejects any decoded import targeting that image,
including weak and lazy imports. A real Mach-O provider under the dependency
root still takes precedence. There is no general rule to ignore unused
dependencies. The deferred image has no runtime lookup results and the
guest cannot load it through `dlopen`.

This handles the load dependency observed in Sparkle's in-process libraries.
The separate `Autoupdate` helpers do import compression APIs, so this
deferral does not provide their delta-update functionality. `launch.fixture`
accepts a required load without imports and rejects strong and weak imports
in both fixup formats; the loader unit suite also checks a lazy bind and
rejects attempts to configure exports on a deferred image.

## IOKit power assertions

`IOPMCopyAssertionsByProcess` returns a signed 32-bit `IOReturn`. A null
output argument returns `kIOReturnBadArgument` (`0xe00002c2`); otherwise
MacCompat returns `kIOReturnNotFound` (`0xe00002f0`) and leaves the output
slot unchanged. This mirrors the reference client's failure when it cannot
find the power-management service. There is no assertion dictionary returned
or Linux power-management integration. Sparkle only looks at the dictionary
on success. `launch.fixture` calls the entry point through both Mach-O fixup
formats and checks the error bits and output slot.

## ImageIO icon export

The ImageIO host image exports the six source/destination functions and
two pixel-dimension keys used by Sparkle 2.7. `CreateWithURL` accepts
local file URLs containing a PNG or an ICNS container with PNG records.
ICNS records are indexed in file order; other encodings within the
container are skipped. The bounded scanner checks the container and
record lengths and PNG dimensions, then GNUstep decodes the frames.
Sources are limited to 16 MiB of input, 32 frames, dimensions up to
1024×1024, and 4 Mi pixels across the source.

`CopyPropertiesAtIndex` returns just pixel width and height. A `public.png`
destination accepts one existing source frame, retains it across source
release, and writes it atomically on finalization. Invalid indices,
unsupported formats or options, and I/O failures do not produce a
successful result. Create/Copy results are retained Foundation-backed
objects releasable through the existing CoreFoundation adapter.

`appkit.imageio` selects the second of two synthetic icon frames,
independently verifies the output PNG's dimensions and first pixel, and
reopens the file. It also checks malformed input, invalid indices,
nonlocal URLs and repeated finalization in both Mach-O fixup formats.
The scanner's GoogleTest suite covers bounds and budgets, and the format
fuzzer completed 300,000 ASan+UBSan iterations. This is not a general
ImageIO implementation; metadata beyond dimensions, non-PNG formats,
image conversion options and multiple-image destinations are unavailable.

## Security failure behavior

`compat/security/security_image.cpp` supplies the confirmed Intel imports from
Sparkle 2.7.0 and 2.9.6 with or without AppKit. There is no authorization
daemon or policy database: `AuthorizationCreate` and `AuthorizationRightGet`
return `errAuthorizationInternal` (`-60008`); operations on authorization
references return `errAuthorizationInvalidRef` (`-60002`).

`SecStaticCodeCreateWithPath`, `SecCodeCopyDesignatedRequirement` and
`SecItemImport` return `errSecUnimplemented` (`-4`). This is distinct from
`errSecCSUnsigned` and preserves the distinction between unavailability and
a determination about the signature. These and the authorization functions
clear nonnull object output slots on failure; key import leaves its format
and item-type inputs unchanged. All six transform functions return null;
the four with an error parameter return a retained, Foundation-backed
`NSOSStatusErrorDomain` error with code `-4` when requested.

`security.fixture` exercises the 14 functions, releases the returned errors
through `CFRelease`, and reads the three pointer-sized transform constants
in both Mach-O fixup formats. A separate guest with a strong
`SecStaticCodeCheckValidity` import was rejected during binding in both
formats. This tests MacCompat's failure contract. No native macOS comparison
or end-to-end Sparkle update was run.

## ServiceManagement job failures

The ServiceManagement provider in `compat/service_management/` exposes
Intel `SMJobSubmit` and `SMJobRemove`. Both return a zero
`Boolean` in both launchd domains. If requested, the caller receives a
retained error in `CFErrorDomainLaunchd` with code `7`
(`kSMErrorServiceUnavailable`). Removal returns immediately for either
`wait` value. The adapter does not parse, start, or remove jobs or make
authorization decisions. The two domain exports are pointer-sized slots
holding Foundation strings with the values used by Darling.

Sparkle reads and releases these errors through CoreFoundation.
`CFErrorGetCode` sends `code` to a Foundation-backed error and returns a
signed 64-bit `CFIndex` on Intel. `service-management.fixture` checks both
domain strings, job submission and removal with and without an error slot,
the exact error code/domain, and error ownership in both fixup formats.
`security.fixture` also checks that `CFErrorGetCode` preserves negative
codes. The unavailable-service path has not been compared against native
macOS.

## SystemConfiguration console user

MacCompat has no registered guest console session.
`SCDynamicStoreCopyConsoleUser` returns null and leaves optional Darwin
32-bit UID/GID output slots unchanged. It does not derive a console user
from the launcher's environment, account, or X display. No other dynamic
store or `SCError` API is provided.

`launch.fixture` checks both Sparkle call shapes (null store with both
output slots or neither), plus each optional slot on its own. It supplies
a host `USER` and `LOGNAME` while verifying the null result and unchanged
sentinels in both Mach-O fixup formats. Only the behavior from the pinned
source has been checked; no native macOS comparison was run.

## WebKit release notes

The WebKit host image supplies the class and metaclass symbols for
`WKWebView`, `WKWebViewConfiguration`, `WKUserContentController`,
`WKUserScript`, `WKContentRuleListStore`, `WebView`, and `WebPreferences`.
Modern and legacy views accept in-memory HTML and UTF-8 `text/html` or
`text/plain` data. The native view presents selectable plain text with
paragraph breaks and list markers. HTML entities are decoded and script,
style, and embedded content are omitted.

Loads commit on the UI run loop after returning the navigation object.
Supported input produces the modern or legacy completion callback;
unsupported content produces an error. Replacing or stopping a pending
load cancels its commit. `WKContentRuleListStore` accepts Sparkle's single
block-all JSON rule and completes with an error for other rule sets. The
view always blocks external resources, independently of caller settings:
the HTML parser installs a deny-all per-context resource loader, and the
renderer does not follow URLs, open files, or execute scripts. Script
objects and configuration settings are kept for the startup call
sequence, without implementing HTML/CSS layout or JavaScript.

The extractor bounds input at 256 KiB, output at 512 KiB and traversal
depth at 96. `webkit-notes.unit` covers extraction and bounds;
`appkit.webkit` checks both view paths in a real Xvfb window, the text
backing its scroll view, both callback outcomes, cancellation and close.
The window can emit a GNUstep X11 ordering warning in Xvfb without a
window manager. No native macOS comparison or complete Sparkle update
workflow was run.

## ApplicationServices process names

The provider is in `compat/application_services/`.

`GetProcessForPID` returns a signed 32-bit `OSStatus`. It checks for a
positive live PID with a signal-zero probe, then fills an eight-byte
process serial number with the unsigned 32-bit pair `{0, pid}`.
The reserved `{0, 2}` means the current guest, so a foreign PID of 2
cannot be represented. A null output returns `paramErr` (`-50`);
unavailable PIDs return `procNotFound` (`-600`) and leave the output
unchanged.

`CopyProcessName` returns an owned Foundation string, releasable with
`CFRelease`. For the current guest it tries literal ASCII
`CFBundleDisplayName` and `CFBundleName`, then falls back to the guest
executable basename. For another process it uses the
UTF-8 basename of its readable Linux `/proc/<pid>/exe` target. A
valid output slot is cleared on failure. There is no cross-launcher
registry or stable process identity across Linux PID reuse. Localized
bundle strings and foreign bundle metadata are outside the subset.

`launch.fixture` checks both fixup formats, self and foreign process
lookup, bundle name precedence, owned strings and status/output behavior
on invalid and missing processes. This reproduces the relevant path
from the pinned source; native macOS was not rerun for this checkpoint.

## QuartzCore shape overlays

`NSView.layer` lazily attaches a non-interactive drawing view backed by a
small layer tree. A shape layer copies its path, retains its fill and
stroke colors, and paints through GNUstep. The six CoreGraphics path
functions used by `KCVisualizer` construct an AppKit-backed mutable path.
`NSColor.CGColor` supplies the borrowed color handle for these layer setters.

An explicit `CABasicAnimation` with the `opacity` key path and numeric
endpoints snapshots those values and interpolates them linearly. Each
layer supports one opacity animation; when it finishes the layer paints
at its model opacity. The main run loop requests repaint frames only while
the attached tree is animating. This subset assumes main-thread view and
layer mutations. There are no transactions, presentation
layer queries, separate animation-key slots, implicit animations, or general
Core Animation compositing.

`appkit.window` verifies the filled and stroked path, isolation from source
path mutation, a partially transparent frame during the fade, and the
full final frame. Changing the animation object after adding it does not
change the fade. The external X11 observer checks both Mach-O fixup formats.
Replacing the path copy with a retain in a scratch build made the observer
reject the first frame. Imports such as `CATextLayer` remain unsupported.

## Carbon keyboard layout

`TISCopyCurrentKeyboardLayoutInputSource` snapshots the active XKB group in
the X display and returns a retained Foundation dictionary. The borrowed
`kTISPropertyUnicodeKeyLayoutData` value is `NSData` containing a little-endian
Intel `uchr` table. The physical keycode map is shared with AppKit's X11
events. `LMGetKbdType` returns zero for the default keyboard-type entry.
Unknown properties and unavailable XKB data return null. `CFRetain`,
`CFRelease`, and `CFDataGetBytePtr` support the Foundation-backed objects
in this path; there is no general Core Foundation runtime.

The table contains direct printable UTF-16 characters for the mapped keys
in the base, Shift, and Caps Lock layers, including Shift plus Caps Lock.
Dead keys, character sequences, X11 legacy keysyms beyond Latin-1 and other
modifier layers are not implemented. The selected-input-source notification
name exists as a constant; no layout-change notifications are delivered.
Carbon event and hotkey APIs remain absent.

`UCKeyTranslate` adapts Darling's direct-character case. It reads the known
snapshot storage for the exact live `NSData` buffer address, without
following offsets from a lengthless guest pointer. The deallocator
unregisters the buffer under the same lock used for lookup, so even a
retained data property outliving its input source remains translatable.
The caller must keep the source or its data alive across calls. Foreign
buffers (including raw byte copies), interior pointers and unregistered
addresses are rejected. The API reports invalid parameters or
insufficient output capacity explicitly and writes a 64-bit `UniCharCount`.
The generated layouts have no dead states or sequences, and use a single
default keyboard type regardless of the requested type.

`appkit.carbon-layout` exercises Carbon and CoreServices in both Mach-O
fixup formats: ownership and release, separate live snapshots, null and
foreign layouts, insufficient capacity, invalid actions, and direct
translation. US and German Xvfb maps translate the same virtual key as
`y` and `z`, including Shift and Caps Lock. An earlier out-of-tree probe
decoded these snapshots with the pinned Darling decoder. The table has
not been tested against Apple's decoder.

A native, single-thread probe took 4.07 ms for one million translations
of a single retained snapshot. It excludes snapshot creation and guest
launch overhead.

## Objective-C

The runtime is libobjc2; the [framework strategy](framework-strategy.md)
records why and how guests reach it. The project owns three pieces:

* **Registration** (`compat/objc/darwin/image.cpp`, `register_image`) stages an
  image completely before publishing anything: selector references,
  protocols and protocol references, classes with absolute or relative
  method lists, ivars and adopted protocols, and categories. Every pointer
  is checked against the image's own segments with the required protection.
  Classes are ordered superclass first; a superclass outside the image must
  already be registered. Swift class records are rejected. `+load` runs
  after publication, classes before categories.
* **Conversion** (`compat/objc/gnu/adapter.cpp`) turns the staged records into
  libobjc2 classes and rewrites the image's class, selector and protocol
  references.
* **Messengers** (`compat/objc/darwin/messenger.S`). `objc_msgSend`, `_stret`,
  `_fpret` and `_fp2ret` answer a nil receiver themselves and otherwise jump
  to libobjc2's messenger. Darwin promises zero in RAX, RDX, XMM0 and XMM1
  (or on the x87 stack) for nil, and compiled code relies on it for every
  value returned in registers; libobjc2 clears only RAX and XMM0 and never
  loads the x87 stack. `objc_msgSendSuper`, `objc_msgSendSuper2` and their
  `_stret` forms save the argument registers, call libobjc2's super lookup
  and tail-call the implementation.

Evidence:

* `tests/fixtures/macho_objc_darwin_app.m` is an SDK-free ARC program
  compiled by clang 21 for `x86_64-apple-macos13`: `NSObject` subclasses
  with ivars, atomic and nonatomic properties, protocols, a category, a
  second root class, `+load`, `+initialize`, super sends including a
  structure-returning one, 32-byte and two-register structure returns,
  `long double` and `_Complex long double`, nine integer arguments, every
  one of those return kinds from a nil receiver, ARC teardown through
  `.cxx_destruct`, then the Foundation, literal, block, weak-reference,
  associated-object and `@synchronized` checks. `objc.fixture` links it
  twice, with chained fixups and relative method lists and with dyld-info
  opcodes and absolute lists. Both return 0 under ASan+UBSan with leak
  detection. A second registration of either image is rejected.
* The nil-receiver checks found a real fault: with guests bound directly to
  libobjc2's `objc_msgSend_fpret`, `[nil extended]` (a `long double`) did
  not compare equal to zero. They pass with the messengers above.
* The same test corrupts 18 different metadata fields in the mapped image
  (15 where the method lists are read-only). Each is rejected with the
  expected code and message, and no class of the image is registered.
* The unmodified KeepingYouAwake Launcher run is recorded in the
  [application trace](independent-gui-app.md#what-maccompat-does-with-it-today).

Not covered: forwarding of an unimplemented message from guest code,
concurrent sends from guest threads (there are no guest threads yet),
arguments in YMM or ZMM registers across a super send, and anything
compared with a native macOS runtime.

One compiler behavior mattered while writing the fixture: clang fixes the
ivar offsets of a class at compile time when its superclass chain reaches a
class named `NSObject` through implementations in the same file. The
fixture's `NSObject` declaration therefore includes the `isa` ivar.

## libSystem

`/usr/lib/libSystem.B.dylib` is an explicit table, not a pass-through to
glibc, because the two C libraries differ in constants, structure layouts
and some contracts:

| Symbols | Behavior |
|---|---|
| `memcpy`, `memmove`, `memset`, `memcmp`, `memchr`, `strlen`, `strcmp`, `strncmp`, `strchr`, `strrchr`, `strstr`, `strcpy`, `strncpy`, `malloc`, `calloc`, `free` | The host C library's functions: same types and contract on both systems |
| `__bzero` | [Exact byte clearing with the Intel return-register behavior](#libsystem-byte-clearing) |
| `os_log_create`, `os_log_type_enabled`, `_os_log_impl`, `_os_log_error_impl` | [Sparkle's unified-logging subset](#libsystem-unified-logging) |
| `arc4random_uniform` | [Unsigned 32-bit bounded randomness from the host](#libsystem-bounded-random-numbers) |
| `dlsym` | [`RTLD_DEFAULT` over active mapped and declared host exports](#libsystem-dynamic-symbol-lookup) |
| `fchown` | [Ownership changes on host file and symlink descriptors](#libsystem-descriptor-ownership) |
| `fopen`, `fclose`, `fwrite`, `fileno` | [Opaque host-backed streams with Darwin errno](#libsystem-stream-closure) |
| `fread`, `fseek`, `ftell`, `rewind` | [Opaque stream reads and 64-bit positioning](#libsystem-stream-reads-and-positioning) |
| `realloc` | A zero size returns a minimum-sized block, as on Darwin; glibc alone frees and returns null |
| `getpid`, `write`, `close`, `__error` | `compat/darwin/`: the host process and descriptors, with a per-thread Darwin `errno` for `write` and [descriptor close](#libsystem-descriptor-close) |
| `geteuid` | [Host effective UID](#libsystem-effective-user-id) |
| `getxattr`, `removexattr` | [Path-based user extended attributes](#libsystem-extended-attributes) |
| `mkdtemp`, `mkstemps` | [Six-placeholder temporary paths and suffixes](#libsystem-temporary-paths) |
| `mach_absolute_time`, `mach_timebase_info` | [Monotonic ticks and their conversion](#mach-absolute-time-and-timebase) |
| `open` | [Common Darwin flags and link descriptors](#libsystem-descriptor-opening) |
| `sscanf` | [Variadic formatted string input](#libsystem-formatted-string-input) |
| `exit`, `abort` | The host's |
| `__stack_chk_guard`, `__stack_chk_fail` | [Intel guest stack protection](#libsystem-stack-protection) |
| `__assert_rtn` | [Assertion diagnostics and `SIGABRT`](#libsystem-assertion-failure), including the legacy function sentinel |
| Main queue and timer type, `dispatch_async`, `dispatch_after`, `dispatch_once`, `dispatch_once_f`, `dispatch_time`, `dispatch_walltime`, timer source create/handler/schedule/cancel, `dispatch_resume` | [Main-queue dispatch](#libsystem-main-queue-dispatch) |
| `_Block_copy`, `_Block_release`, `_Block_object_assign`, `_Block_object_dispose`, the `_NSConcrete…Block` classes | libobjc2's block runtime, which uses the Apple block layout |
| `dyld_stub_binder`, `_Unwind_Resume` | Abort with a message if reached |

Everything else a program imports from libSystem fails at bind time with
the symbol's name. `launch.fixture` runs a C executable with one dylib
through the launcher in both fixup encodings: initializer order and
arguments, `main`'s arguments and exit status, `getpid` against the
launcher's PID, `write` to standard output with `errno` behavior, the memory
and string functions, a missing dependency, and an initializer pointer
outside code (refused before any guest code runs). Three scratch faults each
failed it: glibc's `realloc` unadapted, initializers run parent first, and
a wrong initializer argument count. `compat/darwin/tests/darwin_io_test.cpp` covers
the error translation, including a full non-blocking pipe.

Initializers and `main` receive empty environment and Apple vectors and a
null `ProgramVars`.

## AppKit

AppKit is the vendored GNUstep gui with its X11 and
cairo backend; see the [framework strategy](framework-strategy.md) for the
decision, the containment measures and the tests. The project supplies only:

| Piece | Where | Behavior |
|---|---|---|
| `NSApplicationMain` | `compat/appkit/gnustep_appkit.cpp` | Reads the bundle metadata, takes the principal class's shared application, loads the main nib, runs the event loop and returns 0 when it stops |
| NIBArchive loading | `compat/appkit/nib/nib_archive.cpp`, `compat/appkit/gnustep/nib.m` | Adapts the archive's object and value tables to `NSKeyedUnarchiver`. GNUstep decodes menus, views and window templates, connects outlets and actions, sends `awakeFromNib` and shows visible windows. Other nib formats still go to GNUstep's original loader |
| CoreGraphics | `compat/appkit/gnustep/coregraphics.m` | Graphics state, scale, translation, clipped rectangle fill, and mutable paths (move, line, cubic curve, close) backed by GNUstep |
| Containment and key codes | `compat/appkit/gnustep/policy.m`, `events.m` | Process-local distributed notifications, refused workspace launches, `-[NSGraphicsContext CGContext]`, macOS virtual key codes |

The archive loader is registered with GNUstep, so `NSApplicationMain` and
`NSBundle` take the same path. The startup search checks `Resources`, then
`Base.lproj` and `en.lproj`; versioned nib directories use the highest
numbered `keyedobjects-*.nib`. The parser preserves and validates references
to fallback classes. The coder retains decoded objects by archive index so
back-references resolve to the same object, including when GNUstep replaces
an `NSCustomView` placeholder while decoding its children.

`appkit.window` exercises a generated menu, window, custom view and nested
view, including a back-reference, outlets, `awakeFromNib` and menu-item
target/action. An X11 client checks every pixel before and after Space
dispatches the decoded item action, and verifies window destruction on
close. It runs in both Mach-O fixup encodings, with a flat and a versioned
directory nib. `appkit.nib-application` also checks malformed archive
rejection, class substitution and principal-class selection.

Secure coding and localized strings-table lookups are unavailable. The
coder takes development-language text from the archive. Unknown coded
classes can resolve through an archive fallback; missing collection members
fail decoding to keep parallel object tables aligned. Richer applications
may encounter unsupported AppKit classes or GNUstep layout and binding
differences. Fuzzing covers the structural parser; it does not instantiate
arbitrary object graphs or establish that executing a guest is safe.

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
That is now implemented and vendored.

## Removed predecessors

Until 2026-12-05 the tree also held an Objective-C registry for fixtures, a
standalone runtime that used compiled class records as the class objects,
hand-written CoreFoundation string and run-loop subsets, a single-window
AppKit with a software renderer, and an SDL window backend, with a second
launcher path and Mach-O thunk providers for them. They were deleted once
their unique tests had equivalents on the path above; the last commit
containing them is `7314f99`. Sections of the
[loader baseline](loader-baseline.md) and the
[Darling reuse notes](darling-reuse.md) that describe them are history.

## libSystem filesystem status

KeyCastr 0.11.1's Intel Sparkle calls `_statfs$INODE64`, checks for return 0
and reads bit 0 (`MNT_RDONLY`) at byte `0x40` of the output. This is static
inspection. Unmodified KeyCastr and Sloth 3.6 both bind past the call but
exit 1 before `LC_MAIN` at Sparkle's `_sysctlbyname` import.

An independent Clang 21 `x86_64-apple-macos13` probe built from the
[pinned XNU `bsd/sys/mount.h`](https://github.com/darlinghq/darling-xnu/blob/49d79c28140d7621df1ee3926d58a8ea78372c26/bsd/sys/mount.h)
layout and symbol spelling produced a 2168-byte, 8-aligned `struct statfs`:
`f_fsid` at 48, flags at 64, type name at 72, mount names at 88 and 1112,
extended flags at 2136. Its Mach-O imported `_statfs$INODE64` and observed
`MNT_RDONLY=0` on a writable mount and `1` on a read-only squashfs mount in
both fixup formats. No native macOS run was made.

The [Darling syscall](https://github.com/darlinghq/darling-xnu/blob/49d79c28140d7621df1ee3926d58a8ea78372c26/darling/src/libsystem_kernel/emulation/src/xnu_syscall/bsd/impl/stat/statfs.c)
delegates to `guest_mount_statfs` after per-thread vchroot resolution. Its
guest volume names and raw negative syscall errors do not match this runtime's
host-path/libc boundary. No upstream source was imported. MacCompat snapshots
the pathname and uses a non-cloning `open_tree` descriptor for both statistics
and the `statx` mount ID. When `open_tree` is restricted, `O_PATH` serves
ordinary mounts; an autofs result is reopened with `O_DIRECTORY` to request
terminal automount resolution. Live automounts
have not been tested. Mount names are decoded from the
calling thread's mountinfo. `f_fsid` identifies the Linux device; mounter UID
and Darwin VFS type/subtype are undefined (all ones). Only read-only, sync,
noexec, nosuid, nodev, noatime and known-local flags are translated. There is
no Darwin volume namespace, `fstatfs` or legacy-inode export. Missing mount
metadata fails rather than returning guessed names. Copy-in/out requires
Linux self `process_vm_readv/writev`; an inaccessible page during copy-out
may leave a partial output, as with kernel copy-out.

Reproduce: `ctest --test-dir BUILD -R '^libsystem\.statfs$' -V` with GNUstep
guest fixtures enabled. Both compiled guests check the write extent, mount
flags against `statvfs`, filesystem identity, successful errno preservation,
a link to another mount, missing paths, a link loop, inaccessible arguments,
and the 1023/1024-byte pathname boundary.
