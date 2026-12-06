// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

namespace logic_compat::macho::detail
{

struct ImageSource
{
    // Only the selected slice is retained. Inspection offsets still refer to the container.
    std::vector<std::byte> slice;
    Inspection inspection;
};

[[nodiscard]] auto read_image_source(const std::filesystem::path& path, Options options,
                                     std::optional<u64> graph_slice_budget = std::nullopt)
    -> std::expected<ImageSource, ParseError>;

} // namespace logic_compat::macho::detail
