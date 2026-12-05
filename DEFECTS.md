# Known defects and compatibility limits

This is the current ledger of known gaps and deliberate compatibility limits.
The [loader baseline](docs/research/loader-baseline.md) records what was tested;
the [Darling reuse notes](docs/research/darling-reuse.md) record provenance.
Fixture success does not imply an application can run.

| Area | Open defect or limit |
|---|---|
| Logic Pro 10.8 | The supplied executable, a framework, and a plug-in have been inspected statically. Logic has not started on Linux; its runtime dependency set, graphics requirements, and plug-in behavior are unverified. |
| Mach-O loading | Modern Intel chained fixups and exports cover controlled images. Legacy dyld-info opcodes, shared-cache images, protected segments, special binding ordinals, and re-export traversal are unsupported. |
| Dependency resolution | The bounded loader supports stable acyclic graphs with `@loader_path`, `@rpath`, and `@executable_path` when a main executable is present. Upward/re-export edges, weak missing libraries, and application-wide library search policy are incomplete. Path containment is not a sandbox. |
| Guest startup | `macho-run` starts ColorWindow on the host stack without a test harness. It requires an explicit compatibility root with the three supported providers and an empty initializer plan. Initializer execution is still fixture-only. Darwin bootstrap, system dyld and general process termination are unsupported; unmodified macOS app and Logic Pro startup are unverified. |
| Darwin services | `getpid` and `write` are host-backed fixture adapters. General syscall dispatch, Mach IPC, guest threads, descriptor virtualization, and cancellation remain open. The write adapter translates common errors and maps unknown host errors to Darwin `EIO`. |
| Objective-C | Bounded class metadata and direct imports of explicitly registered AppKit classes are covered. Weak class imports, cross-image inheritance, general metaclass objects, ARC, autorelease, forwarding, categories, protocols, and `+load` are unsupported. |
| CoreFoundation strings | Immutable strings support UTF-8 and the default allocator only, up to 1 MiB of input. Constant strings, other encodings, public `CFRetain`, and Objective-C bridging are unsupported. |
| CoreFoundation run loop | Only one version-0 source in default mode, same-thread signaling and stopping, and runs up to one second are covered. Other modes, timers, observers, nested runs, cross-thread wakeups, Mach sources, and context ownership hooks are unsupported. |
| Foundation and GUI | A single guest window supports deferred creation, delegated close, and non-repeating Space down. One borrowed `NSView` supports whole-view invalidation and deferred `drawRect:` with a callback-scoped graphics context. CoreGraphics supports opaque integral rectangle fills only. Foundation, general events, focus negotiation, launch and termination, notifications, view hierarchy and layout, general CoreGraphics state and drawing, and text input remain unsupported. Xvfb verifies both guest frames and server-delivered key and close events; physical input and window-manager policy are unverified. |
| SDL X11 leak diagnostics | With SDL dynamically loading and unloading X11, LeakSanitizer reports X11 input-method and scale allocations at exit. The verified [Xvfb sanitizer run](docs/research/loader-baseline.md#intel-window-lifecycle-fixture) uses `SDL_X11_SHARED=OFF`; the dynamically loaded configuration still fails leak checking. |
| Audio and plug-ins | Deferred until the GUI/runtime foundation is working. No Core Audio, MIDI, or Audio Unit behavior has been verified. |

Update the matching row when a limitation changes, with a link to the test or
research evidence. Keep unverified macOS behavior marked as such.
