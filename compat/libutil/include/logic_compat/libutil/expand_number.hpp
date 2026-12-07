// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace logic_compat::libutil
{

// Intel Darwin uint64_t is unsigned long long. On failure only guest errno changes.
[[nodiscard]] int expand_number(const char* input, unsigned long long* output) noexcept;

} // namespace logic_compat::libutil
