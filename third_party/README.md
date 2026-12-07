# Vendored source

These sources are built locally by `third_party/CMakeLists.txt`. No Git submodule,
dependency download, or separate fmt checkout is needed. The GNUstep and GUI targets
also use the system development packages listed below. SHA-256 hashes refer to the
compressed upstream archives, before extraction and the documented local patches.

| Directory / purpose | Release tag and resolved Git revision | Official source archive / SHA-256 | License |
| --- | --- | --- | --- |
| `spdlog/` — CLI and future subsystem diagnostics | `v1.17.0` · `79524ddd08a4ec981b7fea76afd08ee05f83755d` | [v1.17.0.tar.gz](https://github.com/gabime/spdlog/archive/refs/tags/v1.17.0.tar.gz) · `d8862955c6d74e5846b3f580b1605d2428b11d97a410d86e2fb13e857cd3a744` | [MIT](spdlog/LICENSE); bundled fmt 12.1.0 [MIT with optional binary exception](spdlog/include/spdlog/fmt/bundled/fmt.license.rst) |
| `libobjc2/` — GNUstep Objective-C runtime: classes, dispatch, ARC, weak references, blocks | `v2.3` · `e877e782fb965c4e870d2ecf6aff58dddc6290ae` | [v2.3.tar.gz](https://github.com/gnustep/libobjc2/archive/refs/tags/v2.3.tar.gz) · `5ead2276b42a534ac40437ce53b2231320b985539dc325453d93874be8d92869` | [MIT](libobjc2/COPYING) |
| `libdispatch/` — native Linux queues, once and timers for Intel guests | `swift-6.3-RELEASE` · `6cdb083f7f380368e402eee504fb84d9ea0bcd59` | [Pinned source archive](https://codeload.github.com/swiftlang/swift-corelibs-libdispatch/tar.gz/6cdb083f7f380368e402eee504fb84d9ea0bcd59) · `19aa7c91ad742db215a4865010a45f9534944ad30be973e16916d603a03a60fc` | [Apache-2.0; Swift-origin files include the runtime library exception](libdispatch/LICENSE) |
| `robin-map/` — hash map required by libobjc2 | `v1.4.1` · `bd14e6830a1474fed9d2d03f5c3b0683d818d540` | [v1.4.1.tar.gz](https://github.com/Tessil/robin-map/archive/refs/tags/v1.4.1.tar.gz) · `0e3f53a377fdcdc5f9fed7a4c0d4f99e82bbb64175233bd13427fef9a771f4a1` | [MIT](robin-map/LICENSE) |
| `gnustep-make/` — build system required to build gnustep-base; nothing from it is linked | `make-2_9_4` · `14b3387a721c0bd74c83facb03a0b21bda2ea00f` | [gnustep-make-2.9.4.tar.gz](https://github.com/gnustep/tools-make/releases/download/make-2_9_4/gnustep-make-2.9.4.tar.gz) · `b956b89d1c1f7aac57da8a20058058b112ed8cf929807ea9f71a47163010e5dd` | [GPL-3.0-or-later](gnustep-make/COPYING) |
| `gnustep-base/` — Foundation for guest applications | `base-1_32_0` · `15dd3752e86c84bbc10665d64a8b3a8fb0367cf1` | [gnustep-base-1.32.0.tar.gz](https://github.com/gnustep/libs-base/releases/download/base-1_32_0/gnustep-base-1.32.0.tar.gz) · `65222e80a9f2afec40da2f1080f0c66a65a065706398ad6d87a0f7c127ca629e` | Library: [LGPL-2.1-or-later](gnustep-base/COPYING.LIB); tools and tests: [GPL-3.0-or-later](gnustep-base/COPYINGv3) |
| `gnustep-gui/` — AppKit for guest applications | `gui-0_33_0` · `0f05c42f426b3f9ef5f49964429c53ebd0eea6eb` | [gnustep-gui-0.33.0.tar.gz](https://github.com/gnustep/libs-gui/releases/download/gui-0_33_0/gnustep-gui-0.33.0.tar.gz) · `3d5e5c2662fa4794a6e244682f434a89895e14cf600fff1db4039e77bf2c1c9a` | Library: [LGPL-2.1-or-later](gnustep-gui/COPYING.LIB) with three GPL files (below); tools: [GPL-3.0-or-later](gnustep-gui/COPYING) |
| `gnustep-back/` — X11 window server and cairo drawing backend for gnustep-gui | `back-0_33_0` · `6e815e92b4892322e259d1fdc8a2f5307d29f3b7` | [gnustep-back-0.33.0.tar.gz](https://github.com/gnustep/libs-back/releases/download/back-0_33_0/gnustep-back-0.33.0.tar.gz) · `e8f7cd9cd3cbc9d76547806c02bcdb6f1d5470fd65695fe3eab2fc33110f7643` | [LGPL-2.1-or-later](gnustep-back/COPYING.LIB); tools: [GPL-3.0-or-later](gnustep-back/COPYING) |
| `SDL/` — optional SDL 3 window, input and presentation library | `release-3.4.22` · `4efb4a0d95e8187a77f2574d197e6843e483c5bf` | [SDL3-3.4.22.tar.gz](https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz) · `60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427` | [zlib](SDL/LICENSE.txt); upstream component notices retained |

**Swift image inspection (test only):** `swift-image-inspection/` contains the
unmodified [`stdlib/public/runtime/ImageInspectionMachO.cpp` and
`ImageInspectionCommon.h`](https://github.com/swiftlang/swift/tree/064859e41d68596f486c5d724401cb370f260409/stdlib/public/runtime)
from `swift-6.3.3-RELEASE`, commit `064859e41d68596f486c5d724401cb370f260409`.
Both carry the [Apache-2.0 license with Swift Runtime Library Exception](swift-image-inspection/LICENSE.txt).
Fetched as individual source files; SHA-256 respectively
`4476d77be1abf375961145c7b5bdb282aafdeb9e210bf8145370df23dd4bed24` and
`0fcdaa9f4692015e75eec4012d9935521433e25d0515998c60c4728515938884`.
The [Intel image notification fixture](../tests/fixtures/image-notifications/) compiles
the upstream registration functions and callbacks with SDK-free ABI declarations
and checking consumers. No local patches or production runtime dependency.

**Import:** unpack each archive into its directory with `tar --strip-components=1`.
Two Git metadata files are deliberately omitted: `spdlog/.gitattributes` interfered
with byte-preserving imports (including its PNG), and `SDL/src/render/gpu/shaders/.gitignore`
hid seven files present in the release archive. The SDL archive hash matched the
upstream release-asset digest. For spdlog the hash was measured on the official GitHub tag archive.

**System GoogleTest (tests only):** Ubuntu's `libgtest-dev` provides `GTest::gtest` and
`GTest::gtest_main`. Verified with `1.17.0-1build1` on amd64 (package SHA-256
`4a64ce2e5ee30a1f46aa57fbb10fa20358fed891f6b76210e9061b4f0352e9a4`), based on
[GoogleTest v1.17.0](https://github.com/google/googletest/tree/52eb8108c5bdec04579160ae17225d66034bd723)
(BSD-3-Clause). MacCompat carries no GoogleTest sources or patches.

**System bzip2 (optional):** The Intel `/usr/lib/libbz2.1.0.dylib` stream
fallback links the local host library when its development package is version 1.0.8 or newer.
Tested with Ubuntu `libbz2-dev` and `libbz2-1.0` `1.0.8-6ubuntu0.1` amd64
([source package](https://launchpad.net/ubuntu/+source/bzip2/1.0.8-6ubuntu0.1),
[bzip2 1.0.8](https://sourceware.org/bzip2/), bzip2 license).
`-DCMAKE_DISABLE_FIND_PACKAGE_BZip2=ON` omits the host image.
For the independent guest declarations, `darling-bzip2/` contains only the
unmodified [`bzip2/bzlib.h`](https://github.com/darlinghq/darling-bzip2/blob/f5d283e9316e3f6aaa88b07afb81d63a8503b130/bzip2/bzlib.h)
of bzip2 1.0.6 (SHA-256 `b360bfe8e0769adaa8ee6ae26324e26c40ccbdb557677a6b8ad506214984d2e8`)
and its [license](darling-bzip2/LICENSE). Only the guest fixture includes that header.

### System OpenSSL

`logic_macho` privately links the system Crypto component of OpenSSL 3 for
SHA-256 fingerprints of the bounded inputs to graph binding. `logic_os_log`
also uses Crypto to generate a random key and derive opaque signpost correlation
labels with HMAC-SHA-256. Verified with
Ubuntu `libssl-dev` `3.5.5-1ubuntu3.8` amd64 (package SHA-256
`36ad6773e4c7bd038a7dcc45d1f23934ae1d0b3e3adb8d591c7d41a89fc22c5d`),
based on [OpenSSL 3.5.5](https://github.com/openssl/openssl/tree/67b5686b4419b4cb8caa502711c41815f5279751),
Apache-2.0. No OpenSSL sources, binaries or local patches are included.

### Optional system SQLite

With SQLite 3 development files installed, the GNUstep runtime supplies selected
fixed-signature C functions for a guest missing `/usr/lib/libsqlite3.dylib`.
The SQL engine, allocations and VFS are the host library's. Tested with Ubuntu
`libsqlite3-0` `3.46.1-9ubuntu0.5` amd64, based on [SQLite 3.46.1](https://sqlite.org/src/info/c9c2ab54ba1f5f46360f1b4f35d849cd3f080e6fc2b6c60e91b16c63f69a1e33)
([public domain](https://sqlite.org/copyright.html)). No SQLite source, binary or
local patch is bundled. A file-backed guest image still takes precedence.

**libdispatch import:** unpacked from the pinned Swift corelibs archive.
The `.gitignore` change allows the archive's `config/config.h` to be
tracked. `CMakeLists.txt` accepts an external Blocks runtime; MacCompat
links libobjc2, so async and timer callbacks share the guest's block
classes, copy and release functions. The Linux library uses libc,
pthreads and epoll, eventfd and timerfd. There is no Swift compiler
dependency or separately linked Blocks runtime.

Local patches to `src/inline_internal.h`, `src/object_internal.h`, `src/queue.c` and
`src/shims/yield.c` publish queue links with release operations and
consume them with acquire operations, and make concurrently read queue
probes atomic. Private-queue submission also loads the global-object
sentinel through the atomic reference-count field. The Linux backend
accepts the anonymous workloop handle used by its manager. `dispatch/once.h` uses the native atomic
path on Linux; `src/shims/lock.c` acquires the initializer's writes when
a waiting caller observes completion. These changes apply in normal
and sanitizer builds; the native library and bridge are both
instrumented in sanitizer builds. See the
[Darling comparison](../docs/research/darling-reuse.md#libsystem-dispatch).

**GNUstep imports (2026-12-05):** the four archives above were unpacked the same way. Their
upstream `.gitignore` files (three top-level and `gnustep-base/Tests/base/NSURLSession/.gitignore`)
are omitted because they hid files the archives contain, such as `config.h.in`. Local
patches to the imported sources are recorded here:
`gnustep-base/Source/Additions/GSXML.m` wraps the `xsltFreeStylesheet` call in `-[GSXSLTransform dealloc]`
in `#ifdef HAVE_LIBXSLT`, without which 1.32.0 does not compile with `--disable-xslt`.
The make and base release tarballs were not checked against their `.sig` files. The
four GNUstep revisions in the table are the commits referenced by the upstream release tags.

Local MIT patch: `libobjc2/runtime.c` records the supplied size and log2 alignment in
`class_addIvar` and initializes all other flag bits to zero. The API takes no ownership
qualifier. Upstream `d0b8a0401d030a23e1ca1218290b83b9ba892ed6` still has the v2.3 code.
The adapter uses the pinned `ivar.h` ownership setter before class registration.
Its alignment shift is an enum constant so that the header's alignment mask is
an integer constant expression in C under GCC (same value and layout). Bit 9 of an
ivar's flags marks a translated ARC object slot for Foundation. The host-only
`maccompat_kvcIvarAtOffset` in `libobjc2/ivar.c` returns such a field, if any.
The direct object branches in GNUstep Base's `Source/Additions/GSObjCRuntime.m`
and the getter-slot construction in `Source/NSKeyValueCoding+Caching.m` (both
LGPL-2.1-or-later) then use the runtime's ownership-aware get/set operations.
Ordinary native ivars keep the existing KVC paths.
`gnustep-base/Source/NSAffineTransform.m` (LGPL-2.0-or-later, upstream notice
retained) constructs exact degree-quadrant matrices. This avoids introducing
spurious cross-axis terms when the transform includes unequal scales. Other
degree angles, radians overrides and runtime replacements retain the upstream
radians path. On the x86_64 ELF Clang build, the built-in radians method is
identified by its private code section; without that identity the provider
keeps normal dispatch.
`gnustep-base/Source/GSArray.m` declares the private inline element storage as
a flexible array of object pointers. On x86_64, libobjc2 reports a 20-byte
superclass instance; appending pointers directly at that offset misaligned
both ordinary indexed access and the pointer returned by fast enumeration.
The declared tail lets the runtime include the required alignment padding.
Object ownership and the archive formats are unchanged.

In the URLSession transport, `Source/NSURLSessionTask.m` defers automatic
redirects out of libcurl callbacks, bounds the redirect chain and rejects
unsafe schemes/downgrades. It handles empty successful downloads and
keeps failed transfers out of the successful-download callback, removing
partial files. `Source/NSURLSession.m` finishes invalidation even when
the task list was already empty. Both files retain their upstream LGPL
notices.

The download delegate queue also exercises two shared Foundation paths:
`Source/NSKVOSupport.m` keeps observation info alive until the matching
change finishes when a last observer is removed, and `Source/NSThread.m`
synchronizes publication of its run-loop state across threads. These
address the locked-mutex and first-use race paths reported by TSan.

`Source/Additions/GSStandaloneXMLParser.m` (LGPL notice retained) reports
a parse error when a tag's attribute name or value cannot be read. The
1.32.0 code stored the nil result in the attributes dictionary, which
raised `NSInvalidArgumentException` out of `NSPropertyListSerialization`
and leaked the tag and its attributes. A libFuzzer run against the
CFBundle info reader found it with an unterminated quoted value in the
XML declaration. The build refreshes this file on change like the other
patched Base sources. Not reported upstream.
`NSURLSession.m` creates operations for the main delegate queue on the
main thread, so the transport thread's autorelease pool cannot tear down
their synchronization objects.
The TSan build also instruments libobjc2's `arc.mm` so it can see the
atomic retain/release ordering when those invocations cross threads.
This does not change the normal runtime or add suppressions.

`libobjc2/arc.mm` and `objc/objc-arc.h` (MIT per `libobjc2/COPYING`, no
separate file notices) expose a local root autorelease operation. It shares
the native ARC pool insertion code, or calls the legacy pool's `+addObject:`
when selected by libobjc2. Neither path resends `-autorelease` to the object.

Licence notes from a scan of the imported files: in `gnustep-base/Source` and `Headers`, 516 of
554 C and Objective-C files carry the LGPL notice, none is GPL-only, and the remaining 38 are
small tables, compatibility shims or files with permissive (MIT, BSD or ISC style) notices.
`gnustep-base/Tools` (22 files) is GPL and builds separate programs. `libobjc2` is MIT by its
`COPYING`; 70 of its sources have no in-file notice. LGPL-2.1-or-later, GPL-3.0-or-later and MIT
code can be combined in a GPL-3.0-or-later project; the libraries are linked dynamically and
their notices and licence texts are kept in place.

**Local libobjc2 v2.3 patches (MIT):** `runtime.c` invokes `.cxx_destruct` through
its `void(id, SEL)` signature, including when interop is disabled. The default-off
`LOGIC_GNUSTEP_FOREIGN_ISA` build option enables one process-lifetime foreign
class/metaclass pair on x86_64 Linux. `libobjc2/CMakeLists.txt` adds
`maccompat_foreign.c` and `maccompat_foreign.h` (original MacCompat glue, MIT;
upstream [COPYING](libobjc2/COPYING) retained). These implement registration
and explicit Class conversion for trusted native callers. `class.h` and
`objc_msgSend.x86-64.S` look up native dispatch metadata without changing
the instance receiver. `runtime.c` installs the guest isa before construction
and guards class/isa mutation; `arc.mm` uses native flags for ownership and
weak references; `associate.m` rejects hidden-class installation on mixed
instances, including for `@synchronized`. The registration subset rejects
`.cxx_construct`. In `class_table.c`, name lookup and native class enumeration use
the registrar's recursive lock in opt-in builds. The name reader releases
the lock before `objc_getClass` invokes the miss hook. The option adds no
Darwin exports. The native contract and lifetime
requirements are in [foreign_class.hpp](../compat/objc/host/include/logic_compat/objc/gnu/foreign_class.hpp)
and [the native integration test](../compat/objc/tests/foreign-isa/).
No objc4/XNU implementation, Swift runtime code or guest binary was imported.

`gnustep-gui` and `gnustep-back` were imported the same way on the same day, each without its
top-level `.gitignore`. The gui copy has these local fixes:

* `Source/GSNibLoading.m` releases the retained class, extension and resource names in
  `NSCustomView` and `NSCustomResource`. LeakSanitizer traced these to discarded nib placeholders.
* `Source/NSLayoutConstraint.m` checks the other object's class before comparing constraint
  fields in `isEqual:`. The nib loader's object map can compare a constraint with a view
  when their hashes land in the same bucket. Its constraint factory preserves the
  receiving class so generated mask constraints remain identifiable.
* `Source/{NSTabView,NSView}.m` and `Source/GSAutoLayoutEngine.{h,m}` supply the selected
  tab's theme-managed content rectangle to the solver, project solved frames into
  the superview, and preserve unmanaged frames. Autoresizing-mask edges are
  relative to the parent bounds; the solver relates these distances to its
  content coordinates, including after a change of bounds scale or a switch
  from explicit tab-page geometry to a mask. See
  `Tests/gui/NSLayoutConstraint/tabPageMask.m`. Compiled storyboard constraints
  can use top-down edge offsets without changing native GNUstep anchor constants.
* `Source/GSThemeDrawing.m` and `Source/NSTabViewItem.m` support a centered
  top strip for storyboard tabs, including the segment hit and tooltip rectangles.
  [Darling Cocotron's `NSTabView.m`](https://github.com/darlinghq/darling-cocotron/blob/fea5f3222081461c7af4520ec1304a4f7a5ccf88/AppKit/NSTabView.m)
  (MIT) is the behavioral reference for strip placement and control-size metrics.
  No Cocotron drawing code was imported.
* `Source/NSTextView.m` and `Source/NSTextContainer.m` disconnect an owning text
  view from its container before destroying the text storage. The previous
  cleanup required a second call to `dealloc`, which libobjc2's deallocation
  guard prevents. LeakSanitizer traced this to the alert's field editor.
* `Source/NSPasteboard.m` lets MacCompat's process-local notification center
  wait for local `gpbs` registration instead of a distributed startup notice.
  The subsequent GNUstep root-proxy lookup still determines success.

These files carry GNUstep's LGPL notices, retained in place. `gnustep-back` has no patches.
In `gnustep-gui/Source` and `Headers`, 679 of 684
files carry the LGPL notice; `NSSegmentedControl.m`, `GSIconManager.m` and `GSIconManager.h`
carry a GPL notice instead (version 2 or later for the first, 3 or later for the other two),
so the built `libgnustep-gui` must be treated as GPL-3.0-or-later.
In `gnustep-back`, 184 of 195 carry the LGPL notice and none is GPL-only.

With `LOGIC_GNUSTEP_GUI=ON` (the default when `LOGIC_GNUSTEP` is on) the build adds
gnustep-gui and gnustep-back, the latter with its X11 server and cairo graphics. They need
development files for libtiff, libpng, cairo, freetype, fontconfig and the X11 libraries
including Xt and Xmu. JPEG, GIF, spelling, sound, speech, printing and GLX are configured
off. On a host where `libtiff-dev`, `libxt-dev` or `libxmu-dev` cannot be installed, their
packages can be unpacked under a prefix named by `LOGIC_GNUSTEP_DEV_PREFIX`; the build uses
`.local-tools/sysroot/usr` automatically if it exists
(see [the host notes](../docs/setup/environment.md)). Adding the two libraries to an existing
build directory took 12 to 30 s here.

The WebKit notes extractor also links the system `libxml2` already required
by GNUstep Base. The GUI build requires libxml2 2.14 or newer for a per-parser
resource-loader override. Verified package: Ubuntu `libxml2-dev`
`2.15.2+dfsg-0.1ubuntu0.3`, upstream [GNOME/libxml2](https://gitlab.gnome.org/GNOME/libxml2)
tag `v2.15.2`. The system package records MIT and ISC terms in
`/usr/share/doc/libxml2-dev/copyright`. MacCompat does not copy or patch its
sources or download it at build time.

**System libXss (optional with the X11 input-idle target):** the X.Org Screen Saver
client library supplies the X11 input-idle query. Its X Consortium
permissive license is in `/usr/share/doc/libxss1/copyright`. Verified
Ubuntu package: `libxss-dev` `1:1.2.3-1build4` (upstream
[libXScrnSaver 1.2.3](https://www.x.org/releases/individual/lib/));
the amd64 development package SHA-256 is
`e20852c17e33fbca29b004eed0a80eaecce0daeafa32630efd41434be5d45b76`.
No sources or headers are copied into MacCompat. A build without
`libxss-dev` keeps the export and returns zero. The build does not
download the package.

**Build:** with `LOGIC_GNUSTEP=ON` (the default) `third_party/CMakeLists.txt` builds libobjc2,
libdispatch, gnustep-make and gnustep-base as external projects into `<build>/gnustep` and exposes them as
imported shared libraries. GCC (the preset default) or Clang builds project-owned C/C++ targets.
Clang builds the Objective-C bridges and vendored GNUstep stack (the host GCC has no `cc1obj`).
Prerequisites: clang and clang++ (18 or later is
searched for; 21.1.8 used), GNU make, and development files for libffi, ICU, libxml2, GMP and
zlib. GNUstep Base is configured with zeroconf, XSLT, its built-in dispatch integration,
and its own GnuTLS transport off. The guest dispatch bridge registers its own
GNUstep run-loop watcher. `NSURLSession` is enabled by default with
system libcurl (`LOGIC_GNUSTEP_URLSESSION=OFF` disables it). The HTTPS
session transport uses libcurl's certificate checks. GNUstep Base builds
from a copied tree; the files patched for URLSession are refreshed on change,
and other vendored source edits require a fresh build directory.
libobjc2's robin-map dependency is taken from
`robin-map/` with `FETCHCONTENT_FULLY_DISCONNECTED`. A clean build of the committed tree under
`strace -f -e trace=connect` made no `AF_INET` or `AF_INET6` connection and took 38 s with
ccache disabled; adding the three libraries to an existing build directory took 21 to 31 s.
The build writes nothing outside the build directory, and the tests did not create `~/GNUstep`.

**System libcurl:** [`curl-8_18_0`](https://github.com/curl/curl/tree/curl-8_18_0)
(`2eebc58c4b8d68c98c8344381a9f6df4cca838fd`), Ubuntu
`libcurl4-openssl-dev`/`libcurl4t64` `8.18.0-1ubuntu2.8` verified. The
extracted amd64 dev package had SHA-256
`eb12af8113f7fae1f13bd113c85a2d15047b33f9fec8c83ae34b94d7a94f55fe`.
The MIT-style curl license is in `/usr/share/doc/libcurl4t64/copyright`.
No libcurl source or binaries were copied into the repo or patched.

spdlog is a compiled static library with bundled fmt by default;
examples, tests, upstream benchmarks and installation are off. `LOGIC_USE_STD_FORMAT=ON`
selects spdlog's standard-format backend as an explicit comparison mode. Project warning flags
are target-local. Sanitizer builds instrument the project tests; the installed GoogleTest
library retains the flags it was built with.

Nothing in the project uses SDL since AppKit moved to GNUstep's X11 backend; the source is
kept until the project owner confirms that direction. `LOGIC_BUILD_SDL=ON` builds the shared
SDL library with Wayland enabled by default. X11, KMS/DRM, GPU, Vulkan, camera, joystick,
haptic, HID, sensor and power are off by default. SDL tests, test library, examples and installation are off. `SDL_AUDIO` and
`SDL_PIPEWIRE` are forced off. SDL still emits an internal dummy-driver definition when audio is
disabled; its generated header defines `SDL_AUDIO_DISABLED`. See the [verified host
configuration](../docs/setup/environment.md) for display dependencies.

For updates, resolve the stable tag to a commit, verify the archive and licenses, update this
record, then repeat the clean offline build and optional SDL build. Keep project configuration
in [CMakeLists.txt](CMakeLists.txt) rather than editing upstream build files.

## Adapted Darling source

* [`darling-libc/strtointeger.hpp`](darling-libc/strtointeger.hpp) adapts
  [`stdlib/FreeBSD/strtol.c`](https://github.com/darlinghq/darling-Libc/blob/47cb739db04b209e0f6d981dbaaadc3f685dc363/stdlib/FreeBSD/strtol.c)
  and [`strtoul.c`](https://github.com/darlinghq/darling-Libc/blob/47cb739db04b209e0f6d981dbaaadc3f685dc363/stdlib/FreeBSD/strtoul.c)
  from Darling Libc `47cb739db04b209e0f6d981dbaaadc3f685dc363`, pinned by CI
  parent `4e7da7330ff7192b940cebb001f46dfec4c7c1e0`. The shared parser uses
  C-locale whitespace, type-specific integer limits and the guest errno slot
  in place of Darwin's private locale and errno machinery. The wide forms use the
  prefix rule in [`locale/FreeBSD/wcstol.c`](https://github.com/darlinghq/darling-Libc/blob/47cb739db04b209e0f6d981dbaaadc3f685dc363/locale/FreeBSD/wcstol.c)
  from the same revision. Include the
  [Regents' three-clause BSD notice](darling-libc/INTEGER-CONVERSION-NOTICE)
  with binary distributions; it also records the source hashes.
* [`darling-libc/strtonum.hpp`](darling-libc/strtonum.hpp) adapts the range checks and error
  strings from [`stdlib/FreeBSD/strtonum.c`](https://github.com/darlinghq/darling-Libc/blob/47cb739db04b209e0f6d981dbaaadc3f685dc363/stdlib/FreeBSD/strtonum.c)
  at that same pin (SHA-256 `3f331196ffd43ea08ab20428e962fb5418ccc070665879f96ed57c5668275220`).
  It uses the C-locale parser with a local error slot; only failures change the caller's Darwin errno.
  Retain the included Unangst/Miller ISC notice with distributions.
* [`darling-libc/default_rune_locale.inc`](darling-libc/default_rune_locale.inc) supplies
  the Intel libSystem data export `__DefaultRuneLocale`. It adapts only the first
  initializer in Darling Libc's [`locale/FreeBSD/table.c`](https://github.com/darlinghq/darling-Libc/blob/47cb739db04b209e0f6d981dbaaadc3f685dc363/locale/FreeBSD/table.c#L46-L249).
  Darling CI revision `4e7da7330ff7192b940cebb001f46dfec4c7c1e0` pins that Libc
  revision; the project's Darling revision `57ba2a9be62e15e241233c1b78aac842edc3ea5c`
  pins Libc `c0cd6950468ffbc0b29ef37322badee49da61054` with the identical source
  file (SHA-256 `4f5a005cdd7617f02895f7e83af1ead1d63d52788d4aaa4fe67e86f9338ac33e`).
  The excerpt uses C++ field names, spells out the eight magic bytes, evaluates the
  Darwin classification masks, retains both case tables and explicitly initializes
  the empty tail. `compat/darwin` declares the x86_64 layout independently. No Darwin
  headers, conversion routines or extended locale object are needed by the build.
  The source retains the Regents' three-clause BSD notice (clauses 1, 2 and 4).
  Include [`darling-libc/NOTICE`](darling-libc/NOTICE) with binary distributions.
* [`QuartzCore/CAShapeLayer.m`](https://github.com/darlinghq/darling-cocotron/blob/fea5f3222081461c7af4520ec1304a4f7a5ccf88/QuartzCore/CAShapeLayer.m),
  Darling Cocotron commit `fea5f3222081461c7af4520ec1304a4f7a5ccf88`: GPL-3.0-or-later,
  copyright Lubos Dolezel (2019). The copy-on-assignment path and retained color
  setters were adapted in [`compat/appkit/gnustep/quartz_core.m`](../compat/appkit/gnustep/quartz_core.m)
  with the original notice. The port uses GNUstep `NSBezierPath` and `NSColor`
  handles and does not bring in Darling's renderer or its dependencies.
* [`src/frameworks/CoreServices/src/CarbonCore/UnicodeUtilities.cpp`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/CoreServices/src/CarbonCore/UnicodeUtilities.cpp),
  Darling commit `57ba2a9be62e15e241233c1b78aac842edc3ea5c`: GPL-3.0-or-later,
  copyright Lubos Dolezel (2013). The direct-character translation behavior
  is adapted with its notice in
  [`compat/appkit/gnustep/keyboard_layout.m`](../compat/appkit/gnustep/keyboard_layout.m).
   The port uses registered snapshots with fixed bounds and imports neither
   the offset-based decoder nor the collation code.
* [`WKUserScript.m`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/WebKit/src/WKUserScript.m)
  and [`WKWebViewConfiguration.m`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/WebKit/src/WKWebViewConfiguration.m),
  Darling commit `57ba2a9be62e15e241233c1b78aac842edc3ea5c`: GPL-3.0-or-later,
  copyright Lubos Dolezel (2017). Their lifetime and copy behavior for the
  needed properties were adapted in [`compat/appkit/gnustep/webkit.m`](../compat/appkit/gnustep/webkit.m)
  with the original notice. The port drops the other configuration properties
  and the dependency on Darling's WebKit facade and forwarding helpers.
* [`HIServices/src/Processes.cpp`](https://github.com/darlinghq/darling/blob/57ba2a9be62e15e241233c1b78aac842edc3ea5c/src/frameworks/ApplicationServices/HIServices/src/Processes.cpp),
  Darling commit `57ba2a9be62e15e241233c1b78aac842edc3ea5c`: GPL-3.0-or-later,
  copyright Lubos Dolezel (2012–2013). PID and PSN checks and output handling
  were adapted in [`compat/application_services/application_services_image.cpp`](../compat/application_services/application_services_image.cpp)
  with the original notice. The port drops Darling's LaunchServices,
  CoreFoundation and CoreGraphics dependencies.
