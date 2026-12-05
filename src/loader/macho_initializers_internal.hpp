// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>
#include <logic_compat/macho/fixups.hpp>

namespace logic_compat::macho::detail
{

std::expected<void, ParseError> append_initializers(std::vector<Initializer>& plan,
                                                    std::size_t image_index,
                                                    const Inspection& image,
                                                    const MappedImage& mapping,
                                                    const ChainedFixups& fixups);

} // namespace logic_compat::macho::detail
