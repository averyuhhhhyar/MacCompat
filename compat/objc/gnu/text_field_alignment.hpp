// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/gnu/runtime_api.hpp>

namespace logic_compat::objc::gnu
{

void prepare_text_field_alignment();
[[nodiscard]] IMP text_field_alignment_imp(id receiver, SEL selector, IMP resolved);

} // namespace logic_compat::objc::gnu
