// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "intel_tlv_layout.hpp"
#include "intel_tlv_storage.hpp"

#include <logic_compat/macho/fixups.hpp>

#include <memory>

namespace logic_compat::macho::detail
{

[[nodiscard]] auto plan_intel_tlv(const Inspection& image, const MappedImage& mapping,
                                  const ChainedFixups& fixups, u64& remaining_metadata)
    -> std::expected<std::optional<IntelTlvLayout>, ParseError>;

[[nodiscard]] auto install_intel_tlv(const IntelTlvLayout& layout)
    -> std::unique_ptr<IntelTlvStorage>;

} // namespace logic_compat::macho::detail
