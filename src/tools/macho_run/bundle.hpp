// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace logic_compat
{
// Returns no class for a standalone executable. Bundle metadata errors are explicit failures.
[[nodiscard]] std::expected<std::optional<std::string>, std::string>
bundle_principal_class(const std::filesystem::path& canonical_executable);
} // namespace logic_compat
