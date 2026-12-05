// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/gnu/runtime_api.hpp>

namespace logic_compat::runtime
{

inline ::id retained_string(const char* text)
{
    const auto cls = objc::gnu::lookup_class("NSString");
    return objc::gnu::message<::id>(::objc_alloc(cls), "initWithUTF8String:", text);
}

inline ::id retained_error(::id domain, long code)
{
    const auto cls = objc::gnu::lookup_class("NSError");
    return objc::gnu::message<::id>(::objc_alloc(cls), "initWithDomain:code:userInfo:", domain,
                                    code, ::id{});
}

} // namespace logic_compat::runtime
