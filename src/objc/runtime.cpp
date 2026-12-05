// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/runtime.h>

#include <algorithm>
#include <array>
#include <string_view>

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
};

namespace
{

static_assert(sizeof(MaccompatObjcWord) == 8);
constinit std::array<MaccompatObjcClass, 16> classes{};
constinit std::array<MaccompatObjcSelector, 64> selectors{};
constinit std::array<MaccompatObjcObject, 64> objects{};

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
    slot->cls = cls;
    return &*slot;
}

MaccompatObject logic_compat_objc_dispose_object(MaccompatObject object)
{
    if (contains_handle(objects, object))
    {
        *object = {};
    }
    return nullptr;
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
