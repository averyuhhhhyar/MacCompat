// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/gnu/runtime_api.hpp>

namespace logic_compat::objc::gnu
{

inline ::id retained_string(const char* text)
{
    const auto cls = lookup_class("NSString");
    return message<::id>(::objc_alloc(cls), "initWithUTF8String:", text);
}

inline ::id retained_error(::id domain, long code)
{
    const auto cls = lookup_class("NSError");
    return message<::id>(::objc_alloc(cls), "initWithDomain:code:userInfo:", domain, code, ::id{});
}

} // namespace logic_compat::objc::gnu
