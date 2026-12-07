// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace logic_compat::runtime
{

void unfair_lock_lock(void* lock) noexcept;
void unfair_lock_unlock(void* lock) noexcept;

} // namespace logic_compat::runtime
