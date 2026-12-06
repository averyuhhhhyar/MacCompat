# SwiftUI visible text probe

`VisibleText.swift` asks a SwiftUI `App` to present one `Text` in a
`WindowGroup`. The acceptance observation is the legible string **MacCompat
guest label 5895** in the window's content area. The source supplies neither a
window title nor a drawing callback. For a source-to-pixels control, change
`5895` to `5896`, rebuild, and observe the new label in the same place. Record
the guest executable digest and a capture of each window. A loader exit code,
an empty window or a `UnitPoint.center` result does not verify this probe.

## Build and compare

On a Mac with Xcode and a macOS SDK supporting an Intel macOS 13.5 deployment
target, from the repository root:

```sh
mkdir -p build/swiftui-visible
xcrun --sdk macosx swiftc -parse-as-library -target x86_64-apple-macosx13.5 \
    tests/fixtures/swiftui-visible/VisibleText.swift -o build/swiftui-visible/VisibleText
file build/swiftui-visible/VisibleText
otool -L build/swiftui-visible/VisibleText
./build/swiftui-visible/VisibleText
```

Run the native comparison in a graphical login that can execute Intel macOS
programs. Then copy just that guest executable to `build/swiftui-visible/VisibleText`
in a Linux checkout. In a graphical session using its GUI-enabled launcher:

```sh
sha256sum build/swiftui-visible/VisibleText
build/dev/bin/macho-run build/swiftui-visible/VisibleText
```

Both runs require a window to be observed; close it after recording the label.
On Linux the guest's actual load commands and imports must resolve, including
the Swift runtime and a SwiftUI implementation supporting `App`, the scene,
`Text`, and presentation. Building against an SDK supplies compile/link inputs,
not that runtime implementation. Inspect the binary produced by the chosen
toolchain rather than inferring its dependency list from the source.

## Baseline (4ff3436, x86_64 Linux)

Swift 6.3.3 `swiftc -frontend -parse` accepted the source. Native Linux
type-checking reported `no such module 'SwiftUI'`. The Intel macOS build
command with local `swiftc` in place of `xcrun --sdk macosx swiftc` exited 1:
`unable to load standard library for target 'x86_64-apple-macosx13.5'`.
No `xcrun` or macOS SDK was found here. No guest executable, native comparison
or SwiftUI rendering result was produced.

Separately, the GUI-enabled baseline `macho-run` on the unmodified main from
the user-supplied Logic image
exited 1 under Xvfb. The bundle plist identified 10.8 (5895); main executable
SHA-256 `6eeea23b153e51cd104a5ebfb63d92733fa3a8b83568abcca118e4c6bec0c1c4`.
Discovery stopped at `MASwiftUtilities: missing dependency
/System/Library/Frameworks/SwiftUI.framework/Versions/A/SwiftUI` before
binding or guest entry. The Intel `MASwiftUtilities` image has 88 strong
SwiftUI imports: 55 data targets and 33 callable targets. All must bind;
their presence does not show which calls execute at startup.
A later discovery or binding error on the same executable is evidence of
launcher progress; only visible guest view content establishes rendering.

## Getter-only provider comparison

With the Darwin standard library and the declaration-only SwiftUI module
used to compile `CenterGuest.swift`, Intel type-checking of `VisibleText.swift`
reaches `import SwiftUI` but fails on `App`, `Scene`, `WindowGroup` and `Text`.
There is no view executable or pixel result from that check either.

With the integrated launcher the **same Logic executable** exited 1 at
`MASwiftUtilities: missing dependency /usr/lib/swift/libswiftCore.dylib`.
This is still during discovery, before binding. The generated Intel `SwiftUI.tbd`
had one export, `_$s7SwiftUI9UnitPointV6centerACvgZ`. Two smaller checks
isolate what is missing even without asking Logic or `WindowGroup` to start:

* With a Swift 6.3.3 host module built from the pinned `UnitPoint` excerpt,
  `let _: UnitPoint = .center` type-checked. `func label() -> some View {
  Text("5895") }` in the same module search path failed to find `View` and
  `Text`. The module provides a geometry value, not a view value.
* For the Intel guest, the following **link-only** check references the
  `Text: View` protocol witness table which Logic actually imports. Against
  the integrated stub, `ld64.lld-21` exited 1: `undefined symbol:
  _$s7SwiftUI4TextVAA4ViewAAWP`. This checks an ABI prerequisite, not the
  entire compiler-generated import set of the unbuilt app.

```sh
# STUBS: output directory of the integrated objc-fixture-test --stubs
out=build/swiftui-visible
mkdir -p "$out"
printf '%s\n' '.text' '.globl _main' '_main:' 'retq' '.data' \
    '.quad _$s7SwiftUI4TextVAA4ViewAAWP' | \
    clang-21 -target x86_64-apple-macos13 -x assembler -c -o "$out/witness.o" -
ld64.lld-21 -arch x86_64 -platform_version macos 13 13 -fixup_chains -e _main \
    -o "$out/witness" "$out/witness.o" "$STUBS/SwiftUI.tbd" "$STUBS/libSystem.B.dylib.tbd"
```

The pinned OpenSwiftUI source separates these stages: the macOS app delegate
passes a scene's view to `NSHostingController`; `NSHostingView<Content: View>`
creates a `ViewGraph` and uses `DisplayList.ViewRenderer` with an AppKit
platform definition. The Linux `runApp` branch instead selects a stdout
renderer. Neither path ran here. Sending the getter's two coordinates to an
independent drawing callback would bypass view construction, layout and
display-list generation. There is no SwiftUI-produced window capture from
either launcher run.
