// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "macho_file_internal.hpp"

#include <logic_compat/macho/mapping.hpp>

namespace logic_compat::macho::detail
{

struct ImageQueries
{
    const std::byte* header = nullptr;
    std::vector<const Segment*> segments;
    std::vector<const Section*> named_sections;
    std::vector<const Section*> symbol_sections;
    // Indices into the immutable mapped nlist, ordered by section, value and tie preference.
    std::vector<u32> symbols;
    const std::byte* nlist = nullptr;
    const char* strings = nullptr;
};

// The index borrows segment and section records from the retained inspection.
[[nodiscard]] auto prepare_image_queries(const Inspection& image, const ImageSource& source,
                                         const MappedImage& mapping, u64& remaining_metadata)
    -> std::expected<ImageQueries, ParseError>;

} // namespace logic_compat::macho::detail
