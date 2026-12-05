// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_objc_fixture.h"

extern MaccompatClass objc_allocateClassPair(MaccompatClass, const char*, size_t);
extern void objc_registerClassPair(MaccompatClass);
extern id objc_getClass(const char*);
extern MaccompatSelector sel_registerName(const char*);
extern signed char class_addMethod(MaccompatClass, MaccompatSelector, MaccompatObjcImp,
                                   const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);
extern void objc_disposeClassPair(MaccompatClass);
extern id objc_autorelease(id);
extern id objc_retain(id);
extern void objc_release(id);
extern id objc_initWeak(id* slot, id value);
extern void objc_copyWeak(id* destination, id* source);
extern void objc_moveWeak(id* destination, id* source);
extern void objc_destroyWeak(id* slot);
extern id objc_loadWeakRetained(id* slot);
extern void maccompat_assign_strong(id* slot, id value);
extern void maccompat_assign_weak(id* slot, id replacement);
extern signed char maccompat_fixture_try_send(MaccompatObject, MaccompatSelector,
                                              MaccompatObjcWord*);
extern MaccompatObjcWord send_word(id receiver, SEL selector) __asm__("_objc_msgSend");

struct MaccompatObjcFixtureResult maccompat_fixture_objc_result;
static MaccompatSelector expected_cmd;
static MaccompatSelector release_selector;
static MaccompatObject live[MaccompatPoolObjectCount];
static MaccompatObject counted_object;
static MaccompatSelector dealloc_selector;

static MaccompatObjcWord fixture_answer(MaccompatObject self, MaccompatSelector command)
{
    return self == live[MaccompatPoolOuter] && command == expected_cmd
               ? MACCOMPAT_FIXTURE_OBJC_VALUE
               : 0;
}

static void enqueue(enum MaccompatPoolObject index)
{
    const id result = objc_autorelease((id)live[index]);
    maccompat_fixture_objc_result.autorelease_identity &= live[index] && result == (id)live[index];
}

static void fixture_release(MaccompatObject self, MaccompatSelector command)
{
    const int position = maccompat_fixture_objc_result.release_count++;
    if (position < MaccompatPoolObjectCount)
    {
        maccompat_fixture_objc_result.release_order[position] = -1;
    }
    for (int index = 0; index < MaccompatPoolObjectCount; ++index)
    {
        if (self && self == live[index])
        {
            if (position < MaccompatPoolObjectCount && command == release_selector)
            {
                maccompat_fixture_objc_result.release_order[position] = index;
            }
            live[index] = NULL;
            if (index == MaccompatPoolSecond)
            {
                enqueue(MaccompatPoolReentrant);
            }
            object_dispose(self);
            return;
        }
    }
}

static void counted_dealloc(MaccompatObject self, MaccompatSelector command)
{
    ++maccompat_fixture_objc_result.dealloc_count;
    maccompat_fixture_objc_result.dealloc_arguments_matched =
        self == counted_object && command == dealloc_selector;
}

static MaccompatObjcWord counted_answer(MaccompatObject self, MaccompatSelector command)
{
    return self == counted_object && command == expected_cmd ? MACCOMPAT_FIXTURE_OBJC_VALUE : 0;
}

static int run_counted_case(void)
{
    static const char name[] = "MaccompatFixtureCounted";
    const MaccompatClass cls = objc_allocateClassPair(NULL, name, 0);
    dealloc_selector = sel_registerName("dealloc");
    if (!cls ||
        !class_addMethod(cls, dealloc_selector, (MaccompatObjcImp)counted_dealloc, "v16@0:8") ||
        !class_addMethod(cls, expected_cmd, (MaccompatObjcImp)counted_answer, "Q16@0:8"))
    {
        return 0;
    }
    objc_registerClassPair(cls);
    counted_object = class_createInstance(cls, 0);
    if (!counted_object)
    {
        return 0;
    }
    @autoreleasepool
    {
        maccompat_fixture_objc_result.retain_identity =
            objc_retain((id)counted_object) == (id)counted_object;
        maccompat_fixture_objc_result.counted_autorelease_identity =
            objc_autorelease((id)counted_object) == (id)counted_object;
    }
    maccompat_fixture_objc_result.deallocs_after_pop = maccompat_fixture_objc_result.dealloc_count;
    objc_disposeClassPair(cls);
    maccompat_fixture_objc_result.counted_class_survived = objc_getClass(name) == (id)cls;
    if (maccompat_fixture_objc_result.deallocs_after_pop ||
        !maccompat_fixture_objc_result.counted_class_survived)
    {
        return 0;
    }
    maccompat_fixture_objc_result.retained_value = send_word((id)counted_object, (SEL)expected_cmd);
    objc_release((id)counted_object);
    counted_object = NULL;
    objc_disposeClassPair(cls);
    maccompat_fixture_objc_result.counted_class_removed = !objc_getClass(name);
    return maccompat_fixture_objc_result.counted_class_removed;
}

static id strong_slot;
static id old_object;
static id replacement_object;

static void strong_dealloc(MaccompatObject self, MaccompatSelector command)
{
    struct MaccompatStrongSlotResult* result = &maccompat_fixture_objc_result.strong_slot;
    if (self && (id)self == old_object && command == dealloc_selector)
    {
        old_object = NULL;
        ++result->old_deallocs;
        result->old_saw_replacement = replacement_object && strong_slot == replacement_object;
        if (result->old_saw_replacement)
        {
            // Drop the creation reference while the replacement store is still in progress.
            objc_release(strong_slot);
        }
    }
    else if (self && (id)self == replacement_object && command == dealloc_selector)
    {
        replacement_object = NULL;
        ++result->replacement_deallocs;
        result->replacement_saw_nil = !strong_slot;
    }
    else
    {
        ++result->unexpected_deallocs;
    }
}

static MaccompatObjcWord strong_answer(MaccompatObject self, MaccompatSelector command)
{
    return (id)self == replacement_object && command == expected_cmd ? MACCOMPAT_FIXTURE_OBJC_VALUE
                                                                     : 0;
}

static MaccompatObjcWord live_replacement_value(void)
{
    const struct MaccompatStrongSlotResult* result = &maccompat_fixture_objc_result.strong_slot;
    if (result->old_deallocs != 1 || !result->old_saw_replacement || result->unexpected_deallocs ||
        !replacement_object || strong_slot != replacement_object)
    {
        return 0;
    }
    return send_word(strong_slot, (SEL)expected_cmd);
}

static int run_strong_slot_case(void)
{
    static const char name[] = "MaccompatFixtureStrongSlot";
    const MaccompatClass cls = objc_allocateClassPair(NULL, name, 0);
    if (!cls ||
        !class_addMethod(cls, dealloc_selector, (MaccompatObjcImp)strong_dealloc, "v16@0:8") ||
        !class_addMethod(cls, expected_cmd, (MaccompatObjcImp)strong_answer, "Q16@0:8"))
    {
        return 0;
    }
    objc_registerClassPair(cls);
    old_object = (id)class_createInstance(cls, 0);
    replacement_object = (id)class_createInstance(cls, 0);
    if (!old_object || !replacement_object || old_object == replacement_object)
    {
        return 0;
    }
    strong_slot = old_object; // Transfer the creation reference to the slot.
    struct MaccompatStrongSlotResult* result = &maccompat_fixture_objc_result.strong_slot;
    maccompat_assign_strong(&strong_slot, replacement_object);
    result->value_after_replacement = live_replacement_value();
    if (!result->value_after_replacement)
    {
        return 0;
    }
    maccompat_assign_strong(&strong_slot, strong_slot);
    result->value_after_self_assignment = live_replacement_value();
    if (!result->value_after_self_assignment)
    {
        return 0;
    }
    maccompat_assign_strong(&strong_slot, (id)0);
    objc_disposeClassPair(cls);
    return !strong_slot && !objc_getClass(name);
}

static id expected_weak_dealloc;

static void weak_dealloc(MaccompatObject self, MaccompatSelector command)
{
    struct MaccompatWeakSlotResult* result = &maccompat_fixture_objc_result.weak_slot;
    ++result->deallocs;
    if (!self || (id)self != expected_weak_dealloc || command != dealloc_selector)
    {
        ++result->unexpected_deallocs;
    }
}

static int run_weak_slot_case(void)
{
    static const char name[] = "MaccompatFixtureWeakSlot";
    const MaccompatClass cls = objc_allocateClassPair(NULL, name, 0);
    if (!cls || !class_addMethod(cls, dealloc_selector, (MaccompatObjcImp)weak_dealloc, "v16@0:8"))
    {
        return 0;
    }
    objc_registerClassPair(cls);
    const id old = (id)class_createInstance(cls, 0);
    const id replacement = (id)class_createInstance(cls, 0);
    if (!old || !replacement || old == replacement)
    {
        return 0;
    }

    struct MaccompatWeakSlotResult* result = &maccompat_fixture_objc_result.weak_slot;
    id slot;
    id witness;
    objc_initWeak(&slot, (id)0);
    const id initial_witness = objc_initWeak(&witness, old);
    maccompat_assign_weak(&slot, old);
    result->both_saw_old = initial_witness == old && witness == old && slot == old;
    maccompat_assign_weak(&slot, replacement);
    if (!result->both_saw_old || witness != old || slot != replacement || result->deallocs)
    {
        goto done;
    }

    expected_weak_dealloc = old;
    objc_release(old);
    expected_weak_dealloc = NULL;
    result->deallocs_after_old_release = result->deallocs;
    result->witness_cleared = !witness;
    if (result->deallocs != 1 || result->unexpected_deallocs || slot != replacement)
    {
        goto done;
    }

    const id held = objc_loadWeakRetained(&slot);
    result->loaded_replacement = held == replacement;
    if (!result->loaded_replacement)
    {
        goto done;
    }
    objc_release(replacement);
    result->retained_load_kept_replacement = result->deallocs == 1 && slot == held;
    if (!result->retained_load_kept_replacement)
    {
        goto done;
    }
    expected_weak_dealloc = held;
    objc_release(held);
    expected_weak_dealloc = NULL;
    result->replacement_cleared = !slot && !objc_loadWeakRetained(&slot);
    if (!result->witness_cleared || !result->replacement_cleared || result->deallocs != 2 ||
        result->unexpected_deallocs)
    {
        goto done;
    }

    const MaccompatObject disposable = class_createInstance(cls, 0);
    if (disposable)
    {
        maccompat_assign_weak(&slot, (id)disposable);
        maccompat_assign_weak(&witness, (id)disposable);
        const int both_saw_disposable = slot == (id)disposable && witness == (id)disposable;
        object_dispose(disposable);
        result->disposed_pair_cleared = both_saw_disposable && !slot && !witness;
    }
done:
    objc_destroyWeak(&slot);
    objc_destroyWeak(&witness);
    objc_disposeClassPair(cls);
    return result->disposed_pair_cleared && !objc_getClass(name);
}

static int run_weak_transfer_case(void)
{
    static const char name[] = "MaccompatFixtureWeakTransfer";
    const MaccompatClass cls = objc_allocateClassPair(NULL, name, 0);
    if (!cls)
    {
        return 0;
    }
    objc_registerClassPair(cls);
    const id original = (id)class_createInstance(cls, 0);
    const MaccompatObject disposable = class_createInstance(cls, 0);
    if (!original || !disposable || original == (id)disposable)
    {
        return 0;
    }

    struct MaccompatWeakTransferResult* result = &maccompat_fixture_objc_result.weak_transfer;
    id source;
    id copied;
    id moved;
    objc_initWeak(&source, original);
    objc_copyWeak(&copied, &source);
    result->copy_preserved_source = source == original && copied == original;
    maccompat_assign_weak(&source, (id)disposable);
    result->copy_survived_reassignment = source == (id)disposable && copied == original;

    objc_moveWeak(&moved, &source);
    result->move_cleared_source = moved == (id)disposable && !source;
    maccompat_assign_weak(&source, original);
    object_dispose(disposable);
    result->disposal_cleared_only_moved = !moved && source == original && copied == original;
    objc_release(original);
    result->release_cleared_copy_and_reused_source = !copied && !source;

    objc_destroyWeak(&moved);
    objc_destroyWeak(&copied);
    objc_destroyWeak(&source);
    objc_disposeClassPair(cls);
    return result->copy_preserved_source && result->copy_survived_reassignment &&
           result->move_cleared_source && result->disposal_cleared_only_moved &&
           result->release_cleared_copy_and_reused_source && !objc_getClass(name);
}

int maccompat_fixture_objc_run(void)
{
    static const char name[] = "MaccompatFixtureRoot";
    const MaccompatClass cls = objc_allocateClassPair(NULL, name, 0);
    const MaccompatSelector selector = sel_registerName("answer");
    const MaccompatSelector missing = sel_registerName("missing");
    if (!cls || !selector || !missing || objc_getClass(name) ||
        selector != sel_registerName("answer") || selector == missing ||
        @encode(MaccompatObjcWord)[0] != 'Q')
    {
        return 0;
    }
    const MaccompatObjcImp method = (MaccompatObjcImp)fixture_answer;
    maccompat_fixture_objc_result.signature_rejected =
        !class_addMethod(cls, missing, method, "d16@0:8");
    release_selector = sel_registerName("release");
    if (!class_addMethod(cls, selector, method, "Q16@0:8") ||
        !class_addMethod(cls, release_selector, (MaccompatObjcImp)fixture_release, "v16@0:8"))
    {
        return 0;
    }
    objc_registerClassPair(cls);
    if (objc_getClass(name) != (id)cls)
    {
        return 0;
    }
    for (int index = 0; index < MaccompatPoolObjectCount; ++index)
    {
        live[index] = class_createInstance(cls, 0);
        if (!live[index])
        {
            return 0;
        }
    }
    const MaccompatObject outer = live[MaccompatPoolOuter];
    expected_cmd = selector;
    maccompat_fixture_objc_result.value = send_word((id)outer, (SEL)selector);
    MaccompatObjcWord untouched = 123;
    maccompat_fixture_objc_result.missing_rejected =
        !maccompat_fixture_try_send(outer, missing, &untouched) && untouched == 123;
    @autoreleasepool
    {
        maccompat_fixture_objc_result.autorelease_identity = objc_autorelease((id)0) == (id)0;
        enqueue(MaccompatPoolOuter);
        @autoreleasepool
        {
            enqueue(MaccompatPoolFirst);
            enqueue(MaccompatPoolSecond);
            maccompat_fixture_objc_result.releases_before_pop =
                maccompat_fixture_objc_result.release_count;
        }
        maccompat_fixture_objc_result.inner_release_count =
            maccompat_fixture_objc_result.release_count;
        if (live[MaccompatPoolOuter])
        {
            maccompat_fixture_objc_result.outer_value =
                send_word((id)live[MaccompatPoolOuter], (SEL)selector);
        }
    }
    objc_disposeClassPair(cls);
    return !objc_getClass(name) && run_counted_case() && run_strong_slot_case() &&
           run_weak_slot_case() && run_weak_transfer_case();
}
