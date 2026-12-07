# SwiftUI Hello App

[HelloWorldApp.swift](HelloWorldApp.swift) is the supplied SwiftUI app. The separate
[Objective-C Hello App build](build.sh) compiles `main.m` against
AppKit. Its button and alert exercise a different implementation; passing that
test does not establish that SwiftUI can present this scene or update its state.

## Native reference and Intel guest

From the repository root on a Mac with Xcode and a macOS SDK that supports
Intel macOS 13, build the native reference and the Intel guest:

```sh
src=tests/fixtures/hello-app/HelloWorldApp.swift
out=build/swiftui-hello
mkdir -p "$out"
xcrun --sdk macosx swiftc -parse-as-library -target "$(uname -m)-apple-macosx13.0" \
    "$src" -o "$out/HelloWorldApp-native"
xcrun --sdk macosx swiftc -parse-as-library -target x86_64-apple-macosx13.0 \
    "$src" -o "$out/HelloWorldApp-intel"
file "$out/HelloWorldApp-intel"
"$out/HelloWorldApp-native"
```

Use a graphical login for the native reference. For the compatibility check,
copy `HelloWorldApp-intel` to the same output path on Linux and run
`build/dev/bin/macho-run build/swiftui-hello/HelloWorldApp-intel` with the
GUI-enabled launcher. Apply the same acceptance steps to both:

1. Observe a **Hello App** window with a **Say Hello** button and no alert.
   The content area is 300 × 150 points, excluding window decorations; dragging
   the window edge should not enlarge the fixed-size content.
2. Click **Say Hello**. A **Hello, World!** alert appears with an **OK** action.
3. Click **OK**. The alert disappears and the original window remains usable.
   Click **Say Hello** again, dismiss the second alert with **OK**, and verify
   the same window is usable with no alert visible.

## Linux compiler result

From the repository root, set `STDLIB` to `stdlib-modules` from the
[pinned Darling Swift tree](https://github.com/darlinghq/darling-swift/tree/bdbb128bf285736857aa7405caa584f5ec021b3a).
The Intel `Swift.swiftinterface` used here has SHA-256
`42b87b60eb505ac92d78e4e538d774686dad204a8f33d4e4a70df32ac71fc772`.

```sh
src=tests/fixtures/hello-app/HelloWorldApp.swift
swiftc -frontend -parse "$src"
swiftc -frontend -typecheck -target x86_64-apple-macosx13.0 -parse-as-library \
    -disable-implicit-concurrency-module-import -disable-implicit-string-processing-module-import \
    -module-cache-path build/swiftui-hello/module-cache \
    -I "$STDLIB" -I tests/fixtures/swiftui_toolchain "$src"
```

Swift 6.3.3 parsed the source (exit 0). The Intel typecheck resolved the
SwiftUI import but failed (exit 1): the [fixture module](../swiftui_toolchain/SwiftUI.swiftmodule/x86_64-apple-macos.swiftinterface)
declares only `UnitPoint`. The compiler could not find `App`, `Scene`, `View`,
`WindowGroup` or `Button`, and reported `unknown attribute 'State'`. It also
diagnosed a missing `@main` entry function, immutable `self`, unresolved
`$showAlert`, and no contextual base for `.contentSize` or `.cancel`. This is
a declaration failure before linking. No native macOS build or GUI result
was observed on this Linux host.
