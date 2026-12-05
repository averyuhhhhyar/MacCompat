// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string_view>

namespace logic_compat
{

[[nodiscard]] constexpr std::string_view host_os_name()
{
#if defined(__linux__)
    return "Linux";
#elif defined(__APPLE__)
    return "macOS";
#else
    return "unknown";
#endif
}

[[nodiscard]] constexpr std::string_view host_architecture_name()
{
#if defined(__x86_64__)
    return "x86_64";
#elif defined(__aarch64__)
    return "aarch64";
#else
    return "unknown";
#endif
}

} // namespace logic_compat
