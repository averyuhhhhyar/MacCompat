// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace logic_compat::runtime
{

// Names of the functions and data objects a native shared library exports
// with default visibility. Empty if the file cannot be read as 64-bit ELF.
[[nodiscard]] std::vector<std::string> elf_exported_symbols(const std::filesystem::path& library);

} // namespace logic_compat::runtime
