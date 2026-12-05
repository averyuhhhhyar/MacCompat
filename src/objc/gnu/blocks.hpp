// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

namespace logic_compat::objc::gnu
{

// The libSystem block symbols: the three block classes and the copy, release
// and captured-variable helpers of the Apple block ABI. Blocks are objects of
// classes registered with the GNU runtime, so they can be messaged.
[[nodiscard]] std::span<const macho::HostSymbol> block_symbols();

// _Block_copy, also exported from libobjc as objc_retainBlock.
void* block_copy(const void* block);

} // namespace logic_compat::objc::gnu
