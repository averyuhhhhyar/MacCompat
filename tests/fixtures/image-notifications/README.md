# Intel Objective-C load-image notifications

The observer dylib compiles Swift 6.3.3's [`ImageInspectionMachO.cpp`](../../../third_party/swift-image-inspection/)
unchanged. Its initializer calls all five upstream lookup initializers. They register
their own callbacks through the guest libobjc import. Project consumers check the
header against `dladdr`, section sizes and contents, including the optional second
dynamic replacement section. They do not install metadata in a Swift runtime.

`early.dylib` has no Objective-C classes. Its image-info marker and its protocol
record pointing at `E11Replayable` come from the Swift compiler. `unmarked.dylib`
has Swift sections alone and must not reach a consumer. The executable delivers
the second set of sections. The callback checks its rewritten selector reference,
and `+[NotificationProbe load]` checks that all five consumers already ran.
An exit handler registers another observer before launch teardown completes.

`Pure.s` is the assembly output for the adjacent project-owned Swift source, so
the fixture needs neither a Swift toolchain nor an Apple SDK at build time. To
regenerate it with the Swift.org 6.3.3 release frontend:

```sh
swift-frontend -target x86_64-apple-macosx13.0 -parse-as-library -parse-stdlib -O \
    -disable-all-autolinking -disable-implicit-concurrency-module-import \
    -disable-implicit-string-processing-module-import -module-name E11Probe \
    -emit-assembly Pure.swift -o Pure.s
```

The host tests use the same bound files for ordered replay, registration racing a
commit, and relaunch after both rejection and normal teardown. The custom
`__DATA_OTHER,__objc_imageinfo` image is visible to existing observers only.
Apple documents serialization under the runtime lock and warns against reentry;
same-thread nested registration here is a MacCompat extension. It replays
synchronously, and future deliveries follow completed registration order.
