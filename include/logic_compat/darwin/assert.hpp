// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

extern "C" [[noreturn]] void logic_compat_darwin_assert_rtn(const char* function, const char* file,
                                                            int line,
                                                            const char* expression) noexcept;
