# Intel Charts construction

`Chart.swift` is a Darwin guest library. It implements the first `Chart.init(content:)` call seen in Logic 10.8's plug-in GUI framework. The initializer evaluates a nonescaping builder and stores its result. The zero-argument builder produces `BuilderEmpty`; the library supplies its Swift metadata and `ChartContent` witness table. The `.log` scale value can be passed as an optional using normal Swift value witnesses. This does not implement a logarithmic axis transform.

The chart is not a `SwiftUI.View` provider. Axis modifiers, chart proxies, coordinate queries, graph layout, and drawing are unsupported. The content protocol preserves the layout and render method requirements; calling their unimplemented defaults fails explicitly. The provider exports eight of the guest's 52 required names, so installing it alone cannot bind `MAPlugInGUISwift`.

The normal Linux build needs no Swift compiler or macOS SDK. To build this optional framework locally, set `SWIFT_FRONTEND` to a Darwin-capable Swift frontend (tested with 5.10.1), `SDKROOT` to a local macOS 14.5 SDK, and `LD64` to `ld64.lld` (tested with LLVM 21). If the compiler's Darwin resource files are outside its default directory, set `SWIFT_RESOURCE_DIR` as well. From the repository root:

```sh
bash compat/charts/build-guest.sh "$PWD/build/guest/charts"
```

The output `Charts` belongs at `System/Library/Frameworks/Charts.framework/Versions/A/Charts` inside the guest provider root. It depends on the Darwin Swift core and libSystem. Do not substitute Linux Swift libraries for them.

**Test:** additionally set `CLANG` to a Darwin-capable Clang and `DARLING` to a local Darling launcher whose guest distribution contains the Intel Swift runtime and lacks Charts. The fixture runner needs Linux `bwrap` and a writable, disk-backed temporary directory. It builds classic and chained clients, tests a missing-framework control and expects 73 from each client after installing the provider in a disposable prefix:

```sh
bash tests/fixtures/charts-content/run-darling.sh
```

The test compiles its client against construction declarations and builder bodies from a hash-checked **SDK interface**, not against the implementation. `sdk-module.sh` omits the unrelated SwiftUI conformance and type eraser on Linux; `build-client.sh` links against the SDK's Charts text stub. The tests exercise empty content, exactly-once evaluation, ownership across a chart copy and optional scale transport. They do not render a chart or compare its pixels to macOS.
