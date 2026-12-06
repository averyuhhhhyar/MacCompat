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

// Covers the file length, every container/header read, and the selected slice.
using SourceDigest = std::array<unsigned char, 32>;

[[nodiscard]] auto read_image_source(const std::filesystem::path& path, Options options,
                                     std::optional<u64> graph_slice_budget = std::nullopt,
                                     SourceDigest* digest = nullptr)
    -> std::expected<ImageSource, ParseError>;

} // namespace logic_compat::macho::detail
