# Intel `UnitPoint.center` getter

`logic_swiftui` implements `_$s7SwiftUI9UnitPointV6centerACvgZ` for an
x86_64 Linux host. The getter takes no arguments and returns a normalized
point by value. Each `double` occupies its own eightbyte in the System V
aggregate return convention: `x` in `%xmm0`, `y` in `%xmm1`. This matches
the two scalar spills following the call at `0xd2e6` in the Intel slice of
MASwiftUtilities. There is no Swift object, allocation or metadata result.

The expected value is `(0.5, 0.5)`, the center in Apple's normalized
[`UnitPoint` coordinate space](https://developer.apple.com/documentation/swiftui/unitpoint).
The [host probe](../../tests/fixtures/swiftui-unitpoint/run-pinned.sh) checks both
coordinates against a separately compiled getter from
[OpenSwiftUI's `UnitPoint.swift`](https://github.com/OpenSwiftUIProject/OpenSwiftUI/blob/0f791a97a64ac82ded659fd5475876a25e2d6001/Sources/OpenSwiftUICore/Layout/Geometry/UnitPoint.swift#L141)
(MIT, copyright 2023–2025 Kyle-Ye). This revision is pinned by
[darling-swift](https://github.com/darlinghq/darling-swift/blob/bdbb128bf285736857aa7405caa584f5ec021b3a/overlays/OpenSwiftUI/pins.cmake).
The implementation here is independent: it imports no upstream code and
requires neither a Swift toolchain nor a Swift runtime. The ABI check is
specific to this getter; it does not establish a general Swift calling convention.
