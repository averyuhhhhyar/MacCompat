# GNUstep Calculator on the Intel guest runtime

This is an optional, source-built GUI comparison using [GNUstep Calculator at
`33ee754`](https://github.com/gnustep/tests-examples/tree/33ee754736e5df3c019b0b5d70970c646e8d92ba/gui/Calculator).
Its Objective-C source is GPL-2.0-or-later and remains in the upstream archive.
The headers here declare the Intel interfaces used by those three source files;
they provide neither a framework implementation nor a general macOS SDK.

From the project root, use a GNUstep GUI build with the guest fixture tools
enabled (see the [project build instructions](../../../README.md#try-hello-app-on-your-desktop)).
Obtain the [source archive](https://codeload.github.com/gnustep/tests-examples/tar.gz/33ee754736e5df3c019b0b5d70970c646e8d92ba)
separately; neither configuration nor CTest downloads it. Set `ARCHIVE` to
the downloaded file and `BUILD` to your build directory, e.g. `build/dev`.

```sh
out=build/calculator-guest
sh tests/fixtures/gnustep-calculator/build.sh "$ARCHIVE" "$BUILD" "$out"
```

The guest requires an x86_64 CPU with SSE4.1. Run each executable from a
graphical session, using the ordinary launcher:

```sh
LOGIC_COMPAT_HOME="$PWD/$out/home" "$BUILD/bin/macho-run" "$out/Calculator-fixup_chains"
```

Click **2**, **+**, **3**, **=**. Verify that the display changes from **0**
to **5** and that both digits appear at the right edge of the display. Open
the application menu and select **Quit**; the launcher should exit with
status 0. Repeat with `Calculator-no_fixup_chains`. This exercises
guest code, AppKit drawing, input and normal termination. It is independent
of the SwiftUI Hello App and of Logic Pro validation.
