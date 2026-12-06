// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <unwind.h>

namespace logic_compat::objc::darwin
{
extern "C" _Unwind_Reason_Code catchall_personality(int, _Unwind_Action, std::uint64_t,
                                                    _Unwind_Exception*,
                                                    _Unwind_Context*) asm("__gxx_personality_v0");
}
