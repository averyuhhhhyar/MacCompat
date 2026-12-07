// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/runtime/bundle.hpp>

namespace logic_compat::bundle_detail
{
// The opener borrows the bundle directory and returns an owned descriptor or -1 with errno set.
using OpenPlist = int (*)(int directory) noexcept;

[[nodiscard]] auto read_bundle_info(const std::filesystem::path& canonical_executable,
                                    OpenPlist open_plist)
    -> std::expected<std::optional<BundleInfo>, std::string>;
} // namespace logic_compat::bundle_detail
