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
    MaccompatObject logic_compat_objc_dispose_object(MaccompatObject object);
    // Each thread supports 64 live boundaries and 1024 pending releases across its pools.
    // Pop drains the selected boundary and all younger ones in LIFO order. Tokens are
    // opaque, thread-affine and single-use. Pop all boundaries before thread exit.
    void* logic_compat_objc_pool_push(void);
    void logic_compat_objc_pool_pop(void* token);
    // Returns object unchanged; nil needs no pool. Every other enqueue requires a live
    // pool and schedules one v16@0:8 release. Release callbacks may enqueue and use
    // balanced pools of their own. Invalid tokens, capacity exhaustion, missing typed
    // release and non-nil enqueue outside a pool abort. Registry access remains serial.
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
