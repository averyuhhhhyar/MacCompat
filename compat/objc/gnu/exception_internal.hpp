// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/gnu/runtime_api.hpp>

#include <cstdint>
#include <typeinfo>
#include <unwind.h>

namespace logic_compat::objc::darwin
{
[[nodiscard]] ::id object_from_guest_throw(const std::type_info* type, void* payload) noexcept;

extern "C" _Unwind_Reason_Code catchall_personality(int, _Unwind_Action, std::uint64_t,
                                                    _Unwind_Exception*,
                                                    _Unwind_Context*) asm("__gxx_personality_v0");
} // namespace logic_compat::objc::darwin
