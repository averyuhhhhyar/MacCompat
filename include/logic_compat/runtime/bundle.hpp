// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace logic_compat
{
struct BundleInfo
{
    // The .app directory.
    std::filesystem::path bundle_path;
    std::string principal_class;
    // NSMainNibFile, a resource name without extension.
    std::optional<std::string> main_nib;
};

// Returns no info for an executable outside an .app's Contents/MacOS.
[[nodiscard]] std::expected<std::optional<BundleInfo>, std::string>
bundle_info(const std::filesystem::path& canonical_executable);

// As bundle_info, for the fixture launcher: a main nib is an error.
// Returns no class for a standalone executable. Bundle metadata errors are explicit failures.
[[nodiscard]] std::expected<std::optional<std::string>, std::string>
bundle_principal_class(const std::filesystem::path& canonical_executable);
} // namespace logic_compat
