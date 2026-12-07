# Intel CoreTransferable data exports

`Transferable.swift` builds for the **Darwin guest**, using the guest Swift runtime. Its supported path is `NSItemProvider.register` for a model whose `transferRepresentation` is directly a `DataRepresentation(exportedContentType:exporting:)`. Registration records the type identifier and retains the autoclosure and exporter; a later request invokes them and delivers data or the thrown error. Other representations are unsupported and fail explicitly. There is no file, proxy, tuple, import, interprocess transfer, or private representation-decomposition support.

The normal Linux build does not require a Swift toolchain or Apple SDK. To build this optional guest image with a local macOS 14.5 SDK, set `SWIFT_FRONTEND` to a compatible `swift-frontend` (tested with 5.10.1), `LD64` to `ld64.lld` (tested with 21), and `SDKROOT` to the SDK path. `SWIFT_RESOURCE_DIR` can override the frontend's target resource directory. Run:

```sh
bash compat/coretransferable/build-guest.sh "$PWD/build/guest/coretransferable"
```

Place the resulting `CoreTransferable` at `System/Library/Frameworks/CoreTransferable.framework/Versions/A/CoreTransferable` under the trial provider root. File discovery does not establish that the guest Swift runtime can initialize. No SDK or prebuilt runtime is bundled.

The [Intel Swift fixture](../../tests/fixtures/coretransferable/) is compiled against the SDK's CoreTransferable declarations independently of the provider. Its Objective-C driver expects the registered identifier `public.plain-text`, loads bytes `4d 41`, and checks the missing-type error on a different receiver. `USE_COMPAT_RECEIVER` is for the isolated Darling run using `compat/item_provider/item_provider.m`; do not install those methods over native Apple Foundation. The normal runtime's GNUstep receiver is exercised separately by `ctest -R '^foundation\.item-provider-data$' -V` in a guest-fixtures build.
