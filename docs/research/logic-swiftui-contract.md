# MASwiftUtilities: the SwiftUI boundary in Logic 10.8 (5895)

**Result:** the Intel utility dylib imports 88 distinct strong SwiftUI symbols:
55 data targets and 33 callable targets. One of the latter is a no-argument
getter, `UnitPoint.center`. The consumer reads two scalar doubles after a call
to its stub. An Intel Swift guest now calls this getter through the normal
SwiftUI host image in `macho-run`, checks `(0.5, 0.5)` and returns to the
launcher. Both chained and classic fixups passed. A separate pinned-source
host probe supplied the value reference. Unmodified Logic gets past discovery
of SwiftUI and stops at Darwin `libswiftCore.dylib`, before binding or startup.

## Audit the private image

`MASwiftUtilities.framework/Versions/A/MASwiftUtilities` in the supplied app:
universal file SHA-256 `79c6ce4ffda689cd24a765b637da0e31a6af98e551a84b46d226f9b757542f72`;
x86_64 UUID `708ab4a6-60d2-32a6-80cf-010becdd0272`, slice offset 16384,
size 230032. Its sixth load is a regular load of
`/System/Library/Frameworks/SwiftUI.framework/Versions/A/SwiftUI`. The image
has 546 import records, 594 binds and 417 rebases in all. The 88 ordinal-6
records have `weak_import = 0`; each has exactly one `__DATA_CONST,__got` bind
with zero addend. The 33 callable slots also match the 33 SwiftUI targets of
RIP-relative jumps in `__TEXT,__stubs`. Import-table indices below are zero-based. They identify the
exact manglings, including overloaded and underscored names, on **this image**.
They do not count dynamic calls or establish which UI is used at startup.

To regenerate the index, strength and exact Mach-O name for every row, with
LLVM 21.1.8 and the project inspector:

```sh
image="$app/Contents/Frameworks/MASwiftUtilities.framework/Versions/A/MASwiftUtilities"
macho-inspect --fixups "$image"
llvm-objdump-21 --macho --arch=x86_64 --chained-fixups "$image" | awk '
    /^dyld chained import\[/ {i=$0; sub(/^.*\[/,"",i); sub(/\].*$/,"",i)}
    $1=="lib_ordinal" {ui=($3==6 && $4=="(SwiftUI)")}
    $1=="weak_import" {weak=$3}
    ui && $1=="name_offset" {name=$4; gsub(/[()]/,"",name); print i,weak,name}'
llvm-objdump-21 --macho --arch=x86_64 --dyld-info "$image" |
    awk '$5=="bind" && $7=="SwiftUI" {print $1,$2,$3,$6,$8}'
```

### All 88 imports by ABI role

Classified from the **provider ordinal and the full demangled name**
(`swift-demangle --compact`), including indices 18, 20 and 116 whose manglings
do not start with the module name. The operators are from the
[Swift ABI grammar](https://github.com/swiftlang/swift/blob/swift-6.1.3-RELEASE/docs/ABI/Mangling.rst).
Names within each row follow index order.

The [per-symbol inventory](probes/maswiftutilities-swiftui.tsv) includes the
full mangling, bind-site address and outer demangle-tree kind. Regenerate it
using `swift-demangle` and compare it with the checked-in file. Both 6.1.3
and 6.3.3 produced the same 88 rows. A separate comparison against LLVM
matched all 594 slot/ordinal/symbol/weak/addend tuples and 417 slot/target pairs:

```bash
(
    set -o pipefail
    macho-inspect --fixups "$image" |
        python3 scripts/swiftui-imports.py "$DEMANGLE" |
        diff -u docs/research/probes/maswiftutilities-swiftui.tsv -
)
```

| Role | Count | Import indices | What is requested |
|---|---:|---|---|
| Nominal type descriptor (`Mn`) | 25 | 24, 44, 45, 46, 48, 50, 54, 55, 62, 64, 66, 67, 69, 71, 73, 74, 76, 79, 88, 92, 94, 99, 102, 106, 107 | `_ShapeView`, `_OffsetEffect`, `_StrokedShape`, `GeometryReader`, `BackgroundStyle`, `ModifiedContent`, `_RotationEffect`, `_OverlayModifier`, `_BackgroundModifier`, `_ConditionalContent.Storage`, `_ConditionalContent`, `_ViewModifier_Content`, `_BackgroundStyleModifier`, `_PreferenceActionModifier`, `_PreferenceWritingModifier`, `_InsettableBackgroundShapeModifier`, `_EnvironmentBackgroundStyleModifier`, `Text`, `Color`, `State`, `AnyView`, `Binding`, `Material`, `Rectangle._Inset`, `Rectangle` |
| Direct type metadata (`N`) | 1 | 95 | `AnyView` metadata address point |
| Protocol descriptor (`Mp`) | 3 | 26, 36, 81 | `ViewModifier`, `PreferenceKey`, `View` |
| Protocol conformance descriptor (`Mc`) | 9 | 47, 51, 56, 63, 68, 70, 72, 75, 77 | `GeometryReader: View`, conditional `ModifiedContent: View`, `_OverlayModifier: ViewModifier`, `_BackgroundModifier: ViewModifier`, `_ViewModifier_Content: View`, and `_BackgroundStyleModifier`, `_PreferenceActionModifier`, `_InsettableBackgroundShapeModifier`, `_EnvironmentBackgroundStyleModifier` conforming to `ViewModifier` |
| Protocol witness table (`WP`) | 4 | 43, 53, 78, 93 | `_OffsetEffect` and `_RotationEffect` as `ViewModifier`; `Text` and `AnyView` as `View` |
| Protocol requirements base (`TL`) | 1 | 52 | `PreviewProvider` |
| Associated type descriptor (`Tl`) | 3 | 18, 20, 116 | `ViewModifier.Body`, `PreferenceKey.Value`, `PreviewProvider.Previews` |
| Associated conformance descriptor (`Tn`) | 1 | 30 | `ViewModifier.Body: View` |
| Method requirement descriptor (`Tq`) | 8 | 27–29, 31, 37–40 | `ViewModifier`: `_makeView`, `_makeViewList`, `_viewListCount`, `body(content:)`; `PreferenceKey`: `defaultValue`, `_isReadableByHost`, `_includesRemovedValues`, `reduce` |
| Type metadata accessor (`Ma`; callable) | 4 | 49, 60, 98, 101 | `ModifiedContent`, `LocalizedStringKey.StringInterpolation`, `Binding`, `Material` |
| Initializer | 7 | 25, 59, 61, 65, 80, 89, 96 | `StrokeStyle` (six arguments), interpolation capacity/count, `LocalizedStringKey(stringInterpolation:)`, `_ConditionalContent(storage:)`, localized `Text` with table/bundle/comment, `State(wrappedValue:)`, type-erasing `AnyView.init` |
| Getter (including subscript) | 12 | 35, 41, 42, 86, 87, 90, 97, 100, 103–105, 108 | `GeometryProxy.size`, the two `PreferenceKey` extension flags (readable by host / includes removed values), `Color.cyan`, `.clear`, `State.wrappedValue`, `Binding[dynamicMember:]` with a writable key path, `Material.ultraThick`, `Alignment.top`, `.center`, `.leading`, `UnitPoint.center` |
| Setter | 1 | 91 | `State.wrappedValue` |
| Other method / extension entry point | 9 | 32–34, 57, 58, 82–85 | `ViewModifier` extension `_makeView`, `_makeViewList`, `_viewListCount`; interpolation `appendInterpolation(String)` and `appendLiteral`; `View` extension `background(_:alignment:)`, `_printChanges()`, `onPreferenceChange(_:perform:)`, `modifier(_:)` |

For example, index 27 describes a requirement while 32 is a function. Index
94 describes `AnyView`, 95 is its metadata, 93 is its witness table, and 96
constructs a value. A table of functions returning zero cannot satisfy these
distinct uses. Generic accessors and conformances also require the metadata and
protocol identities of their actual type arguments.

## Pinned Darling sources

The [Darling parent](https://github.com/darlinghq/darling/tree/57ba2a9be62e15e241233c1b78aac842edc3ea5c)
pins `src/external/swift` to [`darling-swift@bdbb128bf285736857aa7405caa584f5ec021b3a`](https://github.com/darlinghq/darling-swift/tree/bdbb128bf285736857aa7405caa584f5ec021b3a/overlays/OpenSwiftUI).
The optional `openswiftui.cmake` target compiles an actual framework. Its
`stage/stage-as-swiftui.py` combines `OpenSwiftUI` and `OpenSwiftUICore` under
the `SwiftUI` ABI name. `AUTO` requires a suitable Swift toolchain, a single
64-bit slice and cached sources. The flat link, four companion dylibs
(Logging, OpenObservation, OpenAttributeGraph, OpenRenderBox), system overlays,
Swift runtime and Darling SDK are properties of **that** build. The post-link
allowlist still lists three missing Foundation date-format keys. Empty build-time
link stubs for other frameworks are not implementations of any SwiftUI import.

`overlays/OpenSwiftUI/pins.cmake` records these inputs exactly:

| Input | Revision |
|---|---|
| OpenSwiftUI | `0f791a97a64ac82ded659fd5475876a25e2d6001` |
| OpenAttributeGraph | `1d8e762338d6447c0b8c98cd08ccf1efca981e82` |
| OpenRenderBox | `ab24fe2b42de832b4d0eecd0d395d303b884eaf1` |
| OpenObservation | `51c52f318eb3278b1eaa8b724f50d1af9f9f8bae` |
| OpenCoreGraphics | `df5ab4c4dcd0afc8fde978f6a0ad5228bb8aee17` |
| swift-log | `9c6fb14227f55d8f711ce3847dc2f419fb0ecacb` |
| Swift runtime headers | `064859e41d68596f486c5d724401cb370f260409` (6.3.3) |

I applied the 22 OpenSwiftUI patches in filename order to the named upstream
tree in scratch and ran Darling's stager: **896 Swift files**. The following
distinctions come from checking those staged files, not from naming a stub
after an imported symbol:

| Files relative to staged `OpenSwiftUICore/` | What is there |
|---|---|
| `Layout/Geometry/UnitPoint.swift`, `Layout/Alignment/AlignmentGuide.swift`, `Render/GeometryEffect/RotationEffect.swift` | Real normalized point constants, alignment guide pairs and a rotation using an anchor projected into the view's size. `Alignment.center` is a different type from `UnitPoint.center`. |
| `Shape/StrokeStyle.swift`, `Graphic/Color/SystemColors.swift`, `View/Text/Localized/Text+Localized.swift` | Stroke initializer stores its six fields; cyan has a system-color provider, clear uses a resolved color; string interpolation reserves space, appends literals/arguments and feeds localized text storage. None of this alone verifies drawing or localization on this host. |
| `Data/Preference/{PreferenceKey,PreferenceActionModifier}.swift`, `Layout/Geometry/GeometryReader.swift` | The two default preference flags actually return `false`. Preference actions use graph attributes and a stored binder; proxy size reads a live size attribute or returns zero when absent. An unconditional zero size would change this behavior. |
| `Data/State/State.swift`, `Data/Binding/Binding.swift`, `View/DynamicView/AnyView.swift` | State reads or writes an installed location; a write without a location returns. Dynamic-member bindings project a key path; `AnyView` retains type-erased storage. These are concrete behaviors, not evidence of compatible ownership/layout in MacCompat. |
| `Modifier/{ViewModifier,CustomViewModifier}.swift`, `Modifier/ViewModifier/{BackgroundModifier,OverlayModifier}.swift`, `View/ConditionalContent.swift` | Modified content stores the value and modifier, the background/overlay construct view graph outputs, and conditional storage is inspected when building a view. These need generated Swift metadata, value operations and conformances. |
| `Shape/ShapeStyle/Material.swift` and the full staged tree | `Material.ID.ultraThick` is an enum case. No `Material.ultraThick` getter declaration was found. The foreground material style's `_apply` explicitly calls `_openSwiftUIUnimplementedFailure()`. `PreviewProvider` occurs only in a doc comment in `Binding.swift`: no protocol declaration to generate indices 52 and 116. |

Darling's OpenAttributeGraph patches replace upstream TODOs in the graph
context/attribute implementation and adjust dependency evaluation; its control
patches also contain purpose-built AppKit stand-ins. The upstream guest smoke
test makes views/gestures and compares colors/alignment; it does not call the
getter under test here. No full Darling/Apple framework was built or run in
this audit. In particular, having a corresponding declaration in source is
not a count of exports in a linked Mach-O framework. The pinned upstream
`openswiftui_prerequisites.sh` and `openswiftui_check_undefined.sh` both passed
locally (configuration and name-check tests using stand-ins).

**Provenance:** no upstream or Apple source is checked in by this probe. The
[exact `UnitPoint.swift`](https://github.com/OpenSwiftUIProject/OpenSwiftUI/blob/0f791a97a64ac82ded659fd5475876a25e2d6001/Sources/OpenSwiftUICore/Layout/Geometry/UnitPoint.swift#L72-L141)
has no file-local license notice; the [upstream license](https://github.com/OpenSwiftUIProject/OpenSwiftUI/blob/0f791a97a64ac82ded659fd5475876a25e2d6001/LICENSE)
is MIT, copyright 2023–2025 Kyle-Ye. Blob `1cd488e4732ea4c342ee143be5a08f63583883d9`
is unchanged by Darling's patches and staging. The probe checks its SHA-256 and
keeps the upstream license with the temporary excerpt. The `darling-swift`
overlay pin/build/stage files above have no file-local grant; that repository's
`LICENSE.txt` is Apache-2.0 with Swift Runtime Library Exception. The parent
Darling GPL license is not a substitute for either license. Other pinned
libraries listed above were not imported or compiled for this probe.

## Why this getter, and how to run the probe

For the Intel slice, the import chain is:

| Consumer evidence (unslid VM address) | Observation |
|---|---|
| Import 108 → `__DATA_CONST,__got` `0x20398` | Strong ordinal 6, zero addend, `_$s7SwiftUI9UnitPointV6centerACvgZ` |
| `__TEXT,__stubs` `0x1a6f8` | Indirect jump through `0x1a6fe + 0x5c9a = 0x20398` |
| `__TEXT,__text` `0xd2e6` (function starts at `0xcf60`) | Direct call to `0x1a6f8`. At `0xd2eb` and `0xd2f0` the caller spills the low 64 bits of `xmm0` and `xmm1` separately. It later writes the two doubles to adjacent scalar fields. |

The `SizeDebugModifier: ViewModifier` conformance at `0x1c130` identifies
`body(content:)` through the requirement at `0x1c16c`. Its witness at `0xd520`
jumps to the body at `0xc6e0`, which calls the helper at `0xcf60`. Before
asking for `center`, the helper constructs interpolated `Text`, calls
`Material.ultraThick` at `0xd238`, and uses Material's copy and destroy value
witnesses. After the center call it stores the returned doubles at offsets 8
and 16 of a `_RotationEffect`, after the angle (`−π/2`). This is a real use
of both coordinates, but no execution of this Logic body has been observed.
All 88 SwiftUI imports must bind before startup, including the two preview
descriptors that were not seen on this path.

Verify the chain with the bind command above and, locally:

```sh
llvm-objdump-21 --macho --arch=x86_64 --section=__TEXT,__stubs "$image" | grep '1a6f8:'
llvm-objdump-21 --macho --arch=x86_64 -d "$image" | grep -A2 'callq.*0x1a6f8'
```

The call site supplies the result convention; it does not supply the numeric
values. Apple's [UnitPoint documentation](https://developer.apple.com/documentation/swiftui/unitpoint)
defines the center at half the size on both axes. The pinned source stores `x`
then `y` as `CGFloat` and initializes both to `0.5`. No view graph, object
identity, retained object or error return is required to read this constant.
The caller alone, given two equal coordinates, could not distinguish their order.

With a local checkout/archive of the pinned OpenSwiftUI tree, on x86_64 Linux:

```sh
CC=/usr/bin/gcc SWIFTC=swiftc tests/fixtures/swiftui-unitpoint/run-pinned.sh "$openswiftui"
```

[`run-pinned.sh`](../../tests/fixtures/swiftui-unitpoint/run-pinned.sh) needs
no private image or network. It compiles only the frozen type's fields, their
initializer and the real `center` declaration from the hash-checked file, using
host Foundation/Swift. A separately compiled [C caller](../../tests/fixtures/swiftui-unitpoint/center.c)
names the Swift getter directly and checks each return lane. With Swift 6.1.3
and GCC 15.2.0 (also Clang 21.1.8): **`UnitPoint.center: x=0.5 y=0.5`, exit 0**.
The [persistent Swift 6.3.3 toolchain](../setup/environment.md#swift-compiler-and-package-manager)
gave the same values with GCC.
In scratch, replacing just the first component with `1` gave exit 1; replacing
just the second with `-1` gave exit 2. Those controls exercise the caller, not
the pinned implementation. An Intel Mach-O compile of the C caller also
produced the exact undefined getter name above. The same caller can test the
real system framework on Intel macOS; that comparison has **not** been run here:

```sh
clang -arch x86_64 tests/fixtures/swiftui-unitpoint/center.c -framework SwiftUI -o check-center
./check-center
```

**Mach-O guest execution.** A [separately linked assembly caller](../../tests/fixtures/swiftui-unitpoint/guest-caller.s)
binds the exact symbol from a private `@loader_path/CenterProbe.dylib` and
compares both registers with the binary64 representation of `0.5`. The
research-only provider uses Clang `swiftcall` and a two-double result. The
guest returned 0; substituting `0.25` for the second coordinate returned 22.
Both results were observed with chained and classic fixups. Nothing was
registered at the system framework's install name. With absolute tool paths
and a GUI build configured with compiled guest fixtures:

```sh
stubs=$(mktemp -d)
"$BUILD/bin/objc-fixture-test" --stubs "$stubs"
xvfb-run -a sh tests/fixtures/swiftui-unitpoint/run-guest.sh \
    "$BUILD/bin/macho-run" "$CLANG" "$LD64" "$stubs/libSystem.B.dylib.tbd"
```

**Boundary of the original controls:** the pinned implementation executed as
host ELF. The assembly Mach-O guest tested the return ABI against a fixture
implementation. Still missing: an observed native macOS getter result, a full
Darwin SwiftUI and matching Swift runtime/overlays,
the other 87 symbols (including the two preview descriptors and material
getter above), and ABI/behavior checks for their metadata identity, value
witnesses, generics, ownership, graph updates and rendering. No application
code executed in the probe. The [existing graph inventory](loader-baseline.md#logic-dependency-discovery-on-linux)
also identifies independent blockers beyond this image.

## Swift guest through the framework provider

[`CenterGuest.swift`](../../tests/fixtures/swiftui_toolchain/CenterGuest.swift)
imports a declaration-only module and compiles with a Linux-hosted Swift 6.3.3
frontend targeting `x86_64-apple-macosx13.0`. `UnitPoint` is modeled here only
as a frozen pair of binary64 coordinates; the module contains no getter body.
The sole undefined symbol in the optimized object is the real getter. There
is a direct `callq` relocation followed by comparisons of both returned lanes;
no Darwin Swift runtime is linked for this scalar-only guest.

The generated SwiftUI text stub has the framework install name and one export;
the implementation that actually executes is the C++ getter in the launcher's
host image. In both `-fixup_chains` and `-no_fixup_chains` runs, GDB stopped
inside `logic_compat::swiftui::unit_point_center`; after `finish`,
`$xmm0.v2_double[0]` and `$xmm1.v2_double[0]` were each `0.5`. Continuing
resumed the Swift guest checks and the launcher reported `guest main returned 73`.
With the same consumer object relinked to a private negative-control dylib,
changing only `x` produced status 21; changing only `y` produced status 22.
The **same executables** against launcher `4ff3436` exited 1 with `missing
dependency /System/Library/Frameworks/SwiftUI.framework/Versions/A/SwiftUI`.
Neither run needed a proprietary SDK or an installed Apple framework.

Reproduce with the [GNUstep guest fixture build](../setup/environment.md),
LLVM's Mach-O linker, and the `stdlib-modules` directory of the pinned
Darling Swift tree above. Only its `Swift.swiftmodule/x86_64-apple-macos.swiftinterface`
file is needed (SHA-256 `42b87b60eb505ac92d78e4e538d774686dad204a8f33d4e4a70df32ac71fc772`).
The build and tests do not fetch it. With `$BUILD` set to the configured build directory:

```sh
frontend="$(dirname "$(realpath "$(command -v swiftc)")")/swift-frontend"
cmake -S . -B "$BUILD" -DLOGIC_TEST_GUEST_INITIALIZERS=ON -DLOGIC_GNUSTEP=ON \
    -DLOGIC_FIXTURE_SWIFT_FRONTEND="$frontend" \
    -DLOGIC_FIXTURE_SWIFT_STDLIB="$darling_swift/stdlib-modules"
cmake --build "$BUILD" --target macho-run macho-inspect objc-fixture-test
ctest --test-dir "$BUILD" -R '^swiftui\.unitpoint-center$' -V
```

The [visible `Text` probe](../../tests/fixtures/swiftui-visible/README.md)
records the separate compile-time and runtime requirements for an actual view.
There is no SwiftUI window or rendering result yet.

## Darwin Swift core runtime

On the unmodified Logic 10.8 executable (build 5895), discovery finds the
one-getter SwiftUI host image and next fails in `MASwiftUtilities` at
`/usr/lib/swift/libswiftCore.dylib`, before binding or any guest code.
A private inspection of the actual `libswiftCore.dylib` LFS object from the
[pinned Darling Swift tree](https://github.com/darlinghq/darling-swift/tree/bdbb128bf285736857aa7405caa584f5ec021b3a)
verified the pointer's SHA-256
`30b5c17c4605133b01d265bdd5801b9eec43a3a751f0951a49c3dda23c34348a`.
Its 8,848,144-byte Intel slice has the requested install name. LLVM's exports
trie contains all 370 distinct names the utility imports from Swift core.
That is a name match, not a functioning runtime: the dylib itself links
`libc++.1.dylib`, `libSystem.B.dylib` and `libobjc.A.dylib`. Against the
generated GUI stubs, `scripts/missing-imports.py` reports 20, 110 and 23
missing strong names respectively. The comparison counts explicit stub
exports; some Objective-C functions may be available through a dynamic
resolver. In a separate discovery probe, an Intel Swift function computing
`String(value).utf8.count` imported five symbols, including `Int32` metadata
and its `CustomStringConvertible` witness. Its private link stub pointed to
`@loader_path/libswiftCore.dylib`, a byte-identical copy of the pinned LFS
object. With that file present the loader stopped **inside that dylib** at
`missing dependency /usr/lib/libc++.1.dylib`. This is a different executable
from Logic. No runtime binary was installed, committed or executed.

The [libc++ follow-up](swift-core-libcxx.md) traces those 20 imports and
reruns the guest with both the libc++ and libc++abi files present.
