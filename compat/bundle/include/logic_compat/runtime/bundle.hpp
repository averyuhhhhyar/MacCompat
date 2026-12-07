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
    std::optional<std::string> display_name;
    std::optional<std::string> main_storyboard;
};

// Returns the Contents directory for a canonical .app/Contents/MacOS executable.
[[nodiscard]] auto bundle_contents(const std::filesystem::path& canonical_executable)
    -> std::optional<std::filesystem::path>;

// Returns no info for an executable outside an .app's Contents/MacOS.
[[nodiscard]] auto bundle_info(const std::filesystem::path& canonical_executable)
    -> std::expected<std::optional<BundleInfo>, std::string>;
} // namespace logic_compat
