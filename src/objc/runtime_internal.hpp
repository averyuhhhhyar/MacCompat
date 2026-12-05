// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

namespace logic_compat::objc::detail
{

bool add_class_method(MaccompatClass cls, MaccompatSelector selector, MaccompatObjcImp method,
                      const char* types);

} // namespace logic_compat::objc::detail
