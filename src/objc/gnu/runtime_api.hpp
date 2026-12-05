// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The one place that includes the vendored GNUstep runtime's (libobjc2) C API.
// Its headers use C's _Atomic(T), which <stdatomic.h> provides in C++23, and
// its secondary headers rely on types that <objc/runtime.h> declares.
#include <stdatomic.h>

#include <objc/runtime.h>

#include <objc/blocks_runtime.h>
#include <objc/hooks.h>
#include <objc/message.h>
#include <objc/objc-arc.h>

#include <cstddef>

extern "C"
{
    // Entry points the Objective-C compiler calls that no public header declares.
    id objc_getProperty(id self, SEL command, std::ptrdiff_t offset, BOOL atomic);
    void objc_setProperty(id self, SEL command, std::ptrdiff_t offset, id value, BOOL atomic,
                          BOOL should_copy);
    void objc_setProperty_atomic(id self, SEL command, id value, std::ptrdiff_t offset);
    void objc_setProperty_nonatomic(id self, SEL command, id value, std::ptrdiff_t offset);
    void objc_setProperty_atomic_copy(id self, SEL command, id value, std::ptrdiff_t offset);
    void objc_setProperty_nonatomic_copy(id self, SEL command, id value, std::ptrdiff_t offset);
    void objc_copyPropertyStruct(void* destination, void* source, std::ptrdiff_t size, BOOL atomic,
                                 BOOL strong);
    id objc_alloc(Class cls);
    id objc_alloc_init(Class cls);
    void objc_enumerationMutation(id object);
    int objc_sync_enter(id object);
    int objc_sync_exit(id object);
    void _Block_object_assign(void* destination, const void* object, int flags);
    void _Block_object_dispose(const void* object, int flags);
    // The block classes, which follow the Apple block ABI.
    extern struct objc_class _NSConcreteStackBlock;
    extern struct objc_class _NSConcreteGlobalBlock;
    extern struct objc_class _NSConcreteMallocBlock;
}

namespace logic_compat::objc::gnu
{

// The class registered under name, or null. Does not trigger class loading hooks.
[[nodiscard]] inline Class lookup_class(const char* name)
{
    return reinterpret_cast<Class>(objc_lookUpClass(name));
}

[[nodiscard]] inline id as_object(Class cls)
{
    return reinterpret_cast<id>(cls);
}

// Sends a message with the given C signature through the runtime's lookup.
template <typename Result, typename... Arguments>
Result message(id receiver, SEL selector, Arguments... arguments)
{
    const auto implementation = reinterpret_cast<void (*)()>(objc_msg_lookup(receiver, selector));
    return reinterpret_cast<Result (*)(id, SEL, Arguments...)>(implementation)(receiver, selector,
                                                                               arguments...);
}

template <typename Result, typename... Arguments>
Result message(id receiver, const char* selector, Arguments... arguments)
{
    return message<Result, Arguments...>(receiver, sel_registerName(selector), arguments...);
}

template <typename Function> [[nodiscard]] IMP implementation(Function* function)
{
    return reinterpret_cast<IMP>(reinterpret_cast<void (*)()>(function));
}

} // namespace logic_compat::objc::gnu
