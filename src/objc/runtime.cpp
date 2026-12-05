// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/runtime.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string_view>
#include <utility>

namespace
{

using Name = std::array<char, 128>;
using WordMethod = MaccompatObjcWord (*)(MaccompatObject, MaccompatSelector);

struct Method
{
    MaccompatSelector selector = nullptr;
    MaccompatObjcImp implementation = nullptr;
    std::string_view encoding;
};

using MethodTable = std::array<Method, 16>;

std::string_view bounded_name(const char* name)
{
    if (name)
    {
        for (std::size_t length = 0; length < Name{}.size(); ++length)
        {
            if (name[length] == '\0')
            {
                return {name, length};
            }
        }
    }
    return {};
}

} // namespace

struct MaccompatObjcClass
{
    Name name{};
    bool registered = false;
    MaccompatClass superclass = nullptr;
    MethodTable methods{};
    MethodTable class_methods{};
};

struct MaccompatObjcSelector
{
    Name name{};
};

struct MaccompatObjcObject
{
    MaccompatClass cls = nullptr;
    std::size_t owners = 0;
};

namespace
{

static_assert(sizeof(MaccompatObjcWord) == 8);
constinit std::array<MaccompatObjcClass, 16> classes{};
constinit std::array<MaccompatObjcSelector, 64> selectors{};
constinit std::array<MaccompatObjcObject, 64> objects{};

struct WeakReferrer
{
    MaccompatObject* slot;
    MaccompatObject referent;
};

constinit std::array<WeakReferrer, 256> weak_referrers{};

template <typename Record, std::size_t Count>
bool contains_handle(const std::array<Record, Count>& table, const Record* handle)
{
    return std::ranges::any_of(table,
                               [handle](const Record& record)
                               {
                                   return &record == handle;
                               });
}

bool valid_class(MaccompatClass cls)
{
    return contains_handle(classes, cls) && cls->name.front() != '\0';
}

bool valid_selector(MaccompatSelector selector)
{
    return contains_handle(selectors, selector) && selector->name.front() != '\0';
}

bool add_method(MethodTable& methods, MaccompatSelector selector, MaccompatObjcImp method,
                const char* types)
{
    static constexpr std::array<std::string_view, 14> encodings{
        "Q@:",
        "Q16@0:8",
        "v16@0:8",
        "v24@0:8@16",
        "c16@0:8",
        "c24@0:8@16",
        "@16@0:8",
        "S16@0:8",
        "@68@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16Q48Q56c64",
        "v20@0:8c16",
        "v48@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16",
        "{CGRect={CGPoint=dd}{CGSize=dd}}16@0:8",
        "{CGRect={CGPoint=dd}{CGSize=dd}}28@0:8i16d20",
        "^{CGContext=}16@0:8"};
    const auto encoding = std::ranges::find(encodings, bounded_name(types));
    if (!valid_selector(selector) || !method || encoding == encodings.end() ||
        std::ranges::find(methods, selector, &Method::selector) != methods.end())
    {
        return false;
    }
    const auto slot = std::ranges::find(methods, MaccompatSelector{}, &Method::selector);
    if (slot == methods.end())
    {
        return false;
    }
    *slot = {selector, method, *encoding};
    return true;
}

const Method* find_method(MaccompatObject object, MaccompatSelector selector,
                          MaccompatClass lexical_class = nullptr)
{
    auto cls = reinterpret_cast<MaccompatClass>(object);
    const bool class_send = valid_class(cls) && cls->registered;
    if (!class_send)
    {
        cls = contains_handle(objects, object) ? object->cls : nullptr;
    }
    if (lexical_class)
    {
        if (!logic_compat_objc_is_subclass(cls, lexical_class))
        {
            return nullptr;
        }
        cls = lexical_class->superclass;
    }
    for (; cls; cls = cls->superclass)
    {
        const auto& methods = class_send ? cls->class_methods : cls->methods;
        const auto method = std::ranges::find(methods, selector, &Method::selector);
        if (method != methods.end())
        {
            return &*method;
        }
    }
    return nullptr;
}

[[noreturn]] void ownership_error(const char* reason)
{
    std::fprintf(stderr, "Objective-C ownership: %s\n", reason);
    std::abort();
}

bool counted_instance(MaccompatObject object)
{
    const auto cls = reinterpret_cast<MaccompatClass>(object);
    if (!object || (valid_class(cls) && cls->registered))
    {
        return false;
    }
    if (!contains_handle(objects, object) || !object->cls)
    {
        ownership_error("invalid or disposed instance");
    }
    if (object->owners == 0)
    {
        ownership_error("ownership operation during dealloc");
    }
    return true;
}

const Method* ownership_method(MaccompatObject object, std::string_view name)
{
    const auto selector = std::ranges::find_if(selectors,
                                               [name](const auto& entry)
                                               {
                                                   return name == entry.name.data();
                                               });
    return selector == selectors.end() ? nullptr : find_method(object, &*selector);
}

void invoke_ownership_method(MaccompatObject object, const Method& method) noexcept
{
    if (method.encoding != "v16@0:8")
    {
        ownership_error("release and dealloc require encoding v16@0:8");
    }
    using VoidMethod = void (*)(MaccompatObject, MaccompatSelector);
    reinterpret_cast<VoidMethod>(method.implementation)(object, method.selector);
}

enum class WeakStorage
{
    fresh,
    initialized
};

auto find_weak_referrer(MaccompatObject* slot, WeakStorage storage = WeakStorage::initialized)
{
    if (!slot || reinterpret_cast<std::uintptr_t>(slot) % alignof(MaccompatObject) != 0)
    {
        ownership_error("null or misaligned weak slot");
    }
    const auto entry = std::ranges::find(weak_referrers, slot, &WeakReferrer::slot);
    if (storage == WeakStorage::fresh)
    {
        if (entry != weak_referrers.end())
        {
            ownership_error("weak slot already registered");
        }
    }
    else if (*slot != (entry == weak_referrers.end() ? nullptr : entry->referent))
    {
        ownership_error("weak slot value does not match registration");
    }
    return entry;
}

void require_default_weak_ownership(MaccompatObject object)
{
    for (const auto* name : {"retain", "release", "autorelease", "retainCount", "_tryRetain",
                             "_isDeallocating", "allowsWeakReference", "retainWeakReference"})
    {
        if (ownership_method(object, name))
        {
            ownership_error("weak reference unsupported for custom ownership");
        }
    }
}

MaccompatObject assign_weak(MaccompatObject* slot, MaccompatObject value, WeakStorage storage)
{
    auto entry = find_weak_referrer(slot, storage);
    if (value)
    {
        if (!counted_instance(value))
        {
            ownership_error("weak reference requires an instance");
        }
        require_default_weak_ownership(value);
        if (entry == weak_referrers.end())
        {
            entry = std::ranges::find(weak_referrers, nullptr, &WeakReferrer::slot);
            if (entry == weak_referrers.end())
            {
                ownership_error("weak referrer capacity exhausted");
            }
        }
        *entry = {slot, value};
    }
    else if (entry != weak_referrers.end())
    {
        *entry = {};
    }
    *slot = value;
    return value;
}

void recycle_instance(MaccompatObject object)
{
    for (auto& entry : weak_referrers)
    {
        if (entry.referent == object)
        {
            if (*entry.slot != object)
            {
                ownership_error("weak slot value does not match registration");
            }
            *entry.slot = nullptr;
            entry = {};
        }
    }
    *object = {};
}

} // namespace

MaccompatClass logic_compat_objc_allocate(MaccompatClass superclass, const char* name,
                                          size_t extra_bytes)
{
    const auto text = bounded_name(name);
    if ((superclass && !valid_class(superclass)) || extra_bytes != 0 || text.empty() ||
        std::ranges::any_of(classes,
                            [text](const auto& cls)
                            {
                                return text == cls.name.data();
                            }))
    {
        return nullptr;
    }
    const auto slot = std::ranges::find_if(classes,
                                           [](const auto& cls)
                                           {
                                               return !cls.name.front();
                                           });
    if (slot == classes.end())
    {
        return nullptr;
    }
    std::ranges::copy(text, slot->name.begin());
    slot->superclass = superclass;
    return &*slot;
}

void logic_compat_objc_register(MaccompatClass cls)
{
    if (valid_class(cls) && (!cls->superclass || cls->superclass->registered))
    {
        cls->registered = true;
    }
}

MaccompatClass logic_compat_objc_get_class(const char* name)
{
    const auto text = bounded_name(name);
    const auto slot = std::ranges::find_if(classes,
                                           [text](const auto& cls)
                                           {
                                               return cls.registered && text == cls.name.data();
                                           });
    return slot == classes.end() ? nullptr : &*slot;
}

signed char logic_compat_objc_is_subclass(MaccompatClass cls, MaccompatClass ancestor)
{
    if (!valid_class(cls) || !cls->registered || !ancestor)
    {
        return 0;
    }
    for (; cls; cls = cls->superclass)
    {
        if (cls == ancestor)
        {
            return 1;
        }
    }
    return 0;
}

MaccompatSelector logic_compat_objc_selector(const char* name)
{
    const auto text = bounded_name(name);
    if (text.empty())
    {
        return nullptr;
    }
    const auto slot =
        std::ranges::find_if(selectors,
                             [text](const auto& selector)
                             {
                                 return !selector.name.front() || text == selector.name.data();
                             });
    if (slot == selectors.end())
    {
        return nullptr;
    }
    std::ranges::copy(text, slot->name.begin());
    return &*slot;
}

signed char logic_compat_objc_add_method(MaccompatClass cls, MaccompatSelector selector,
                                         MaccompatObjcImp method, const char* types)
{
    return valid_class(cls) && add_method(cls->methods, selector, method, types) ? 1 : 0;
}

signed char logic_compat_objc_add_class_method(MaccompatClass cls, MaccompatSelector selector,
                                               MaccompatObjcImp method, const char* types)
{
    return valid_class(cls) && add_method(cls->class_methods, selector, method, types) ? 1 : 0;
}

MaccompatObject logic_compat_objc_create_instance(MaccompatClass cls, size_t extra_bytes)
{
    if (!valid_class(cls) || !cls->registered || extra_bytes != 0)
    {
        return nullptr;
    }
    const auto slot = std::ranges::find(objects, MaccompatClass{}, &MaccompatObjcObject::cls);
    if (slot == objects.end())
    {
        return nullptr;
    }
    *slot = {cls, 1};
    return &*slot;
}

MaccompatObject logic_compat_objc_dispose_object(MaccompatObject object)
{
    if (contains_handle(objects, object) && object->owners != 0)
    {
        recycle_instance(object);
    }
    return nullptr;
}

MaccompatObject logic_compat_objc_retain(MaccompatObject object)
{
    if (counted_instance(object))
    {
        if (ownership_method(object, "release") || ownership_method(object, "retain"))
        {
            ownership_error("retain unsupported for custom release or retain");
        }
        if (object->owners == std::numeric_limits<std::size_t>::max())
        {
            ownership_error("retain count overflow");
        }
        ++object->owners;
    }
    return object;
}

void logic_compat_objc_release(MaccompatObject object)
{
    if (!counted_instance(object))
    {
        return;
    }
    if (const auto* release = ownership_method(object, "release"))
    {
        if (object->owners != 1)
        {
            ownership_error("custom release added to retained instance");
        }
        invoke_ownership_method(object, *release);
        return;
    }
    if (--object->owners == 0)
    {
        // Keep cls live through the callback: dispose must not make this slot reusable yet.
        if (const auto* dealloc = ownership_method(object, "dealloc"))
        {
            invoke_ownership_method(object, *dealloc);
        }
        recycle_instance(object);
    }
}

MaccompatObject logic_compat_objc_store_weak(MaccompatObject* slot, MaccompatObject value)
{
    return assign_weak(slot, value, WeakStorage::initialized);
}

MaccompatObject logic_compat_objc_init_weak(MaccompatObject* slot, MaccompatObject value)
{
    return assign_weak(slot, value, WeakStorage::fresh);
}

void logic_compat_objc_destroy_weak(MaccompatObject* slot)
{
    const auto entry = find_weak_referrer(slot);
    if (entry != weak_referrers.end())
    {
        *entry = {};
    }
}

void logic_compat_objc_move_weak(MaccompatObject* destination, MaccompatObject* source)
{
    if (destination == source)
    {
        ownership_error("weak move requires distinct slots");
    }
    const auto entry = find_weak_referrer(source);
    find_weak_referrer(destination, WeakStorage::fresh);
    if (entry != weak_referrers.end())
    {
        entry->slot = destination;
    }
    *destination = std::exchange(*source, nullptr);
}

MaccompatObject logic_compat_objc_load_weak_retained(MaccompatObject* slot)
{
    const auto entry = find_weak_referrer(slot);
    if (entry == weak_referrers.end() || entry->referent->owners == 0)
    {
        return nullptr;
    }
    require_default_weak_ownership(entry->referent);
    return logic_compat_objc_retain(entry->referent);
}

void logic_compat_objc_dispose_class(MaccompatClass cls)
{
    if (valid_class(cls) &&
        std::ranges::find(objects, cls, &MaccompatObjcObject::cls) == objects.end() &&
        std::ranges::find(classes, cls, &MaccompatObjcClass::superclass) == classes.end())
    {
        *cls = {};
    }
}

void logic_compat_objc_dispose_class_tree(MaccompatClass root)
{
    if (!valid_class(root))
    {
        return;
    }
    for (auto& cls : classes)
    {
        if (cls.superclass == root)
        {
            logic_compat_objc_dispose_class_tree(&cls);
        }
    }
    logic_compat_objc_dispose_class(root);
}

signed char logic_compat_objc_try_send_word(MaccompatObject object, MaccompatSelector selector,
                                            MaccompatObjcWord* result)
{
    if (!result || !valid_selector(selector))
    {
        return 0;
    }
    if (!object)
    {
        *result = 0;
        return 1;
    }
    const auto* method = find_method(object, selector);
    if (!method || (method->encoding != "Q@:" && method->encoding != "Q16@0:8"))
    {
        return 0;
    }
    *result = reinterpret_cast<WordMethod>(method->implementation)(object, selector);
    return 1;
}

MaccompatObjcImp logic_compat_objc_lookup_imp(MaccompatObject object, MaccompatSelector selector)
{
    const auto* method =
        object && valid_selector(selector) ? find_method(object, selector) : nullptr;
    return method ? method->implementation : nullptr;
}

MaccompatObjcImp logic_compat_objc_lookup_super_imp(MaccompatObject receiver,
                                                    MaccompatClass current,
                                                    MaccompatSelector selector)
{
    const auto* method =
        current && valid_selector(selector) ? find_method(receiver, selector, current) : nullptr;
    return method ? method->implementation : nullptr;
}

MaccompatObjcImp logic_compat_objc_lookup_typed_imp(MaccompatObject object,
                                                    MaccompatSelector selector, const char* types)
{
    const auto* method =
        object && valid_selector(selector) ? find_method(object, selector) : nullptr;
    return method && method->encoding == bounded_name(types) ? method->implementation : nullptr;
}
