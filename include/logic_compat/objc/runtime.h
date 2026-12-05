// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct MaccompatObjcClass* MaccompatClass;
    typedef struct MaccompatObjcObject* MaccompatObject;
    typedef struct MaccompatObjcSelector* MaccompatSelector;
    typedef unsigned long MaccompatObjcWord;
    typedef void (*MaccompatObjcImp)(void);

    // Bounded, serial runtime subset. A class with live instances or subclasses
    // cannot be disposed. Publish superclasses before subclasses.
    MaccompatClass logic_compat_objc_allocate(MaccompatClass superclass, const char* name,
                                              size_t extra_bytes);
    void logic_compat_objc_register(MaccompatClass cls);
    MaccompatClass logic_compat_objc_get_class(const char* name);
    // Includes the ancestor itself. Both classes must be registered.
    signed char logic_compat_objc_is_subclass(MaccompatClass cls, MaccompatClass ancestor);
    MaccompatSelector logic_compat_objc_selector(const char* name);
    signed char logic_compat_objc_add_method(MaccompatClass cls, MaccompatSelector selector,
                                             MaccompatObjcImp method, const char* types);
    signed char logic_compat_objc_add_class_method(MaccompatClass cls, MaccompatSelector selector,
                                                   MaccompatObjcImp method, const char* types);
    MaccompatObject logic_compat_objc_create_instance(MaccompatClass cls, size_t extra_bytes);
    // Explicit disposal ignores outstanding owners and skips dealloc. During a final
    // release the runtime reserves the slot until the dealloc callback returns.
    MaccompatObject logic_compat_objc_dispose_object(MaccompatObject object);
    // Serial registry ownership. Instances start at +1; retain returns its argument.
    // Nil and registered class handles are unchanged. Default release at zero sends
    // optional inherited -dealloc (v16@0:8) once, then disposes the instance.
    // An inherited or local -release (v16@0:8) instead manages its own lifetime.
    // Custom -retain dispatch is unsupported; retaining a custom-retain/release instance or
    // switching to custom release with outstanding extra retains aborts. Invalid
    // callback signatures, overflow, ownership during dealloc and detectable invalid
    // handles abort. A stale pointer cannot be distinguished after slot reuse.
    MaccompatObject logic_compat_objc_retain(MaccompatObject object);
    void logic_compat_objc_release(MaccompatObject object);
    // Serial weak storage: at most 256 non-nil slots across all default-owned instances.
    // Slots must be aligned, writable and kept at the same address until destroyed or
    // cleared. Init accepts fresh storage; store accepts nil or an existing registration.
    // Neither takes ownership. Invalid registrations, referents or capacity overflow abort.
    MaccompatObject logic_compat_objc_store_weak(MaccompatObject* slot, MaccompatObject value);
    MaccompatObject logic_compat_objc_init_weak(MaccompatObject* slot, MaccompatObject value);
    // Destroy unregisters without writing; the slot is then uninitialized.
    void logic_compat_objc_destroy_weak(MaccompatObject* slot);
    // Transfer registration to distinct fresh storage and leave the source nil.
    void logic_compat_objc_move_weak(MaccompatObject* destination, MaccompatObject* source);
    // Returns +1 or nil (including during dealloc). Disposal clears remaining slots.
    MaccompatObject logic_compat_objc_load_weak_retained(MaccompatObject* slot);
    // Each thread supports 64 live boundaries and 1024 pending releases across its pools.
    // Pop drains the selected boundary and all younger ones in LIFO order. Tokens are
    // opaque, thread-affine and single-use. Pop all boundaries before thread exit.
    void* logic_compat_objc_pool_push(void);
    void logic_compat_objc_pool_pop(void* token);
    // Returns object unchanged; nil needs no pool. Every other enqueue requires a live
    // pool and schedules one logic_compat_objc_release. Callbacks may enqueue and use
    // balanced pools of their own. Invalid tokens, capacity exhaustion and non-nil
    // enqueue outside a pool abort. Registry access remains serial.
    MaccompatObject logic_compat_objc_autorelease(MaccompatObject object);
    void logic_compat_objc_dispose_class(MaccompatClass cls);
    // Host root teardown after guest execution. Classes with live instances remain protected.
    void logic_compat_objc_dispose_class_tree(MaccompatClass root);

    // Supports a word return and only self/_cmd. Failure leaves *result unchanged.
    signed char logic_compat_objc_try_send_word(MaccompatObject object, MaccompatSelector selector,
                                                MaccompatObjcWord* result);
    // Returns the implementation for a supported method, or null. The caller
    // must use the method's actual calling convention.
    MaccompatObjcImp logic_compat_objc_lookup_imp(MaccompatObject object,
                                                  MaccompatSelector selector);
    // current is the owning live class for a class or metaclass superref. Lookup starts
    // at its superclass; nil, invalid ancestry and missing methods return null.
    MaccompatObjcImp logic_compat_objc_lookup_super_imp(MaccompatObject receiver,
                                                        MaccompatClass current,
                                                        MaccompatSelector selector);
    // Requires an exact match with the registered method type encoding.
    MaccompatObjcImp logic_compat_objc_lookup_typed_imp(MaccompatObject object,
                                                        MaccompatSelector selector,
                                                        const char* types);

#ifdef __cplusplus
}
#endif
