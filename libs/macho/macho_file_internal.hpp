// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

namespace logic_compat::macho::detail
{

std::expected<std::vector<std::byte>, ParseError> read_macho_file(const std::filesystem::path& path,
                                                                  const Options& options);

} // namespace logic_compat::macho::detail
