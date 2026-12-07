// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace logic_compat::darwin
{

// Intel static, process-private objects. Results are Darwin pthread error numbers.
[[nodiscard]] int mutex_lock(void* mutex) noexcept;
[[nodiscard]] int mutex_unlock(void* mutex) noexcept;
[[nodiscard]] int condition_wait_nocancel(void* condition, void* mutex) noexcept;
[[nodiscard]] int condition_broadcast(void* condition) noexcept;

} // namespace logic_compat::darwin
