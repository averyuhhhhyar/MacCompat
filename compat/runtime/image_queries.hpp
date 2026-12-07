// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

namespace logic_compat::runtime
{

[[nodiscard]] std::byte* guest_getsectiondata(const void* header, const char* segment,
                                              const char* section, u64* size) noexcept;
[[nodiscard]] int guest_dladdr(const void* address, macho::ImageAddressInfo* info) noexcept;

[[nodiscard]] std::byte* query_section(const macho::BoundGraph& graph, const void* header,
                                       const char* segment, const char* section,
                                       u64* size) noexcept;
[[nodiscard]] int query_address(const macho::BoundGraph& graph, const void* address,
                                macho::ImageAddressInfo* info) noexcept;
} // namespace logic_compat::runtime
