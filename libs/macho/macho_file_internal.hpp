// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

namespace logic_compat::macho::detail
{

[[nodiscard]] auto read_macho_file(const std::filesystem::path& path, const Options& options)
    -> std::expected<std::vector<std::byte>, ParseError>;

} // namespace logic_compat::macho::detail
