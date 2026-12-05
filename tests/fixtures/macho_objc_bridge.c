// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/objc_ownership_provider.h>
#include <logic_compat/runtime/objc_pool_provider.h>
#include <logic_compat/runtime/objc_provider.h>
#include <logic_compat/runtime/objc_weak_provider.h>

struct MaccompatObjcProvider maccompat_fixture_host_objc;
struct MaccompatObjcPoolProvider maccompat_host_objc_pool;
struct MaccompatObjcOwnershipProvider maccompat_host_objc_ownership;
struct MaccompatObjcWeakProvider maccompat_host_objc_weak;
void (*maccompat_host_move_weak)(MaccompatObject*, MaccompatObject*);
unsigned long _objc_empty_cache[2];

void* objc_autoreleasePoolPush(void)
{
    return maccompat_host_objc_pool.push();
}

void objc_autoreleasePoolPop(void* token)
{
    maccompat_host_objc_pool.pop(token);
}

MaccompatObject objc_autorelease(MaccompatObject object)
{
    return maccompat_host_objc_pool.autorelease(object);
}

MaccompatObject objc_retain(MaccompatObject object)
{
    if (!object)
    {
        return object;
    }
    if (!maccompat_host_objc_ownership.retain)
    {
        __builtin_trap();
    }
    return maccompat_host_objc_ownership.retain(object);
}

MaccompatClass objc_allocateClassPair(MaccompatClass superclass, const char* name, size_t extra)
{
    return maccompat_fixture_host_objc.allocate(superclass, name, extra);
}

void objc_registerClassPair(MaccompatClass cls)
{
    maccompat_fixture_host_objc.register_class(cls);
}

MaccompatObject objc_getClass(const char* name)
{
    return (MaccompatObject)maccompat_fixture_host_objc.get_class(name);
}

MaccompatSelector sel_registerName(const char* name)
{
    return maccompat_fixture_host_objc.selector(name);
}

signed char class_addMethod(MaccompatClass cls, MaccompatSelector selector, MaccompatObjcImp imp,
                            const char* types)
{
    return maccompat_fixture_host_objc.add_method(cls, selector, imp, types);
}

MaccompatObject class_createInstance(MaccompatClass cls, size_t extra)
{
    return maccompat_fixture_host_objc.create_instance(cls, extra);
}

MaccompatObject object_dispose(MaccompatObject object)
{
    return maccompat_fixture_host_objc.dispose_object(object);
}

void objc_disposeClassPair(MaccompatClass cls)
{
    maccompat_fixture_host_objc.dispose_class(cls);
}

signed char maccompat_fixture_try_send(MaccompatObject object, MaccompatSelector selector,
                                       MaccompatObjcWord* result)
{
    return maccompat_fixture_host_objc.try_send_word(object, selector, result);
}

#ifdef MACCOMPAT_FIXTURE_LOOKUP_MESSENGER
MaccompatObjcImp (*maccompat_host_lookup_super)(MaccompatObject, MaccompatClass, MaccompatSelector);

MaccompatObjcImp maccompat_fixture_lookup_imp(MaccompatObject object, MaccompatSelector selector)
{
    return maccompat_fixture_host_objc.lookup_imp(object, selector);
}

static MaccompatObjcImp require_imp(MaccompatObject object, MaccompatSelector selector)
{
    MaccompatObjcImp imp = maccompat_fixture_lookup_imp(object, selector);
    if (!imp)
    {
        __builtin_trap();
    }
    return imp;
}

MaccompatObject objc_alloc(MaccompatObject cls)
{
    if (!cls)
    {
        return cls;
    }
    const MaccompatSelector selector = sel_registerName("alloc");
    return ((MaccompatObject (*)(MaccompatObject, MaccompatSelector))require_imp(cls, selector))(
        cls, selector);
}

#else
MaccompatObjcWord objc_msgSend(MaccompatObject object, MaccompatSelector selector)
{
    MaccompatObjcWord result;
    if (!maccompat_fixture_try_send(object, selector, &result))
    {
        __builtin_trap();
    }
    return result;
}
#endif

void objc_release(MaccompatObject object)
{
    if (!object)
    {
        return;
    }
    if (!maccompat_host_objc_ownership.release)
    {
#ifdef MACCOMPAT_FIXTURE_LOOKUP_MESSENGER
        // Older launchers install only the method lookup bridge.
        const MaccompatSelector selector = sel_registerName("release");
        ((void (*)(MaccompatObject, MaccompatSelector))require_imp(object, selector))(object,
                                                                                      selector);
        return;
#else
        __builtin_trap();
#endif
    }
    maccompat_host_objc_ownership.release(object);
}

void objc_storeStrong(MaccompatObject* slot, MaccompatObject replacement)
{
    MaccompatObject previous = *slot;
    if (previous != replacement)
    {
        // The previous object's dealloc can read or overwrite this slot.
        *slot = objc_retain(replacement);
        objc_release(previous);
    }
}

MaccompatObject objc_initWeak(MaccompatObject* slot, MaccompatObject object)
{
    return maccompat_host_objc_weak.initialize(slot, object);
}

MaccompatObject objc_storeWeak(MaccompatObject* slot, MaccompatObject object)
{
    return maccompat_host_objc_weak.store(slot, object);
}

void objc_destroyWeak(MaccompatObject* slot)
{
    maccompat_host_objc_weak.destroy(slot);
}

MaccompatObject objc_loadWeakRetained(MaccompatObject* slot)
{
    return maccompat_host_objc_weak.load_retained(slot);
}

void objc_copyWeak(MaccompatObject* destination, MaccompatObject* source)
{
    if (destination == source)
    {
        __builtin_trap();
    }
    MaccompatObject held = objc_loadWeakRetained(source);
    objc_initWeak(destination, held);
    objc_release(held);
}

void objc_moveWeak(MaccompatObject* destination, MaccompatObject* source)
{
    maccompat_host_move_weak(destination, source);
}
