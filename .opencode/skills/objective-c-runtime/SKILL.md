---
name: objective-c-runtime
description: Investigate Objective-C runtime metadata, class/metaclass lookup, selectors, dispatch, forwarding and ownership when the runtime milestone needs a specific behavior.
---

1. Isolate one message send or runtime query. Identify the object, class/metaclass,
   selector, method type encoding, properties and expected implementation. Distinguish
   compiler-emitted metadata from the public runtime API that queries it.
2. For Intel macOS, establish the actual message-send prototype, return convention
   and `self`/`_cmd` handling. Probe instance, class, inherited and missing-method
   paths separately. A selector identifies a name, not a complete typed signature;
   property metadata alone doesn't establish accessor behavior.
3. Test ownership across the call and autorelease-pool boundaries; distinguish
   `nil` messaging, dynamic resolution and forwarding. Test cache invalidation or
   concurrency only where the requested mutation/lookup contract depends on it.
4. Compare a minimal reference program on the target macOS runtime with the Linux
   adapter; record runtime/compiler versions and unobserved paths. A GNU runtime
   result is not proof of Apple's ABI. Keep future runtime work out of loader setup.

References: [Apple Objective-C runtime](https://developer.apple.com/documentation/objectivec),
[Apple objc4 source](https://github.com/apple-oss-distributions/objc4) and
[Clang ARC semantics](https://clang.llvm.org/docs/AutomaticReferenceCounting.html).
