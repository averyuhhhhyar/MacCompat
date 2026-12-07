// SPDX-License-Identifier: GPL-3.0-or-later
#include "text_field_alignment.hpp"

#include <bit>

namespace logic_compat::objc::gnu
{

extern "C"
{
    SEL logic_compat_text_field_get_alignment;
    SEL logic_compat_text_field_set_alignment;
}

namespace
{

Class text_field;
IMP native_get;
IMP native_set;

// Intel macOS uses right=1, center=2; GNUstep uses center=1, right=2.
long translate_alignment(long value)
{
    switch (value)
    {
    case 1:
        return 2;
    case 2:
        return 1;
    default:
        return value;
    }
}

long get_alignment(id receiver, SEL selector)
{
    using Getter = long (*)(id, SEL);
    return translate_alignment(std::bit_cast<Getter>(native_get)(receiver, selector));
}

void set_alignment(id receiver, SEL selector, long value)
{
    using Setter = void (*)(id, SEL, long);
    std::bit_cast<Setter>(native_set)(receiver, selector, translate_alignment(value));
}

} // namespace

void prepare_text_field_alignment()
{
    text_field = lookup_class("NSTextField");
    logic_compat_text_field_get_alignment = sel_registerName("alignment");
    logic_compat_text_field_set_alignment = sel_registerName("setAlignment:");
    native_get = method_getImplementation(
        class_getInstanceMethod(text_field, logic_compat_text_field_get_alignment));
    native_set = method_getImplementation(
        class_getInstanceMethod(text_field, logic_compat_text_field_set_alignment));
}

IMP text_field_alignment_imp(id receiver, SEL selector, IMP resolved)
{
    const bool getter = selector == logic_compat_text_field_get_alignment && resolved == native_get;
    const bool setter = selector == logic_compat_text_field_set_alignment && resolved == native_set;
    if (getter || setter)
    {
        // Other NSControls inherit the same IMPs. Overrides on a guest subclass
        // keep their Darwin arguments and results until they actually call super.
        for (auto cls = object_getClass(receiver); cls; cls = class_getSuperclass(cls))
        {
            if (cls == text_field)
            {
                return getter ? implementation(&get_alignment) : implementation(&set_alignment);
            }
        }
    }
    return resolved;
}

extern "C" IMP logic_compat_objc_lookup_alignment(id* receiver, SEL selector)
{
    const auto resolved = objc_msg_lookup2(receiver, selector);
    return text_field_alignment_imp(*receiver, selector, resolved);
}

} // namespace logic_compat::objc::gnu
