// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>
#include <logic_compat/objc/runtime.h>

namespace logic_compat::objc
{

// Before guest execution, registers an ivar-free root and optional local
// subclass and patches writable references. Returns the root handle.
// Call once per image. Dispose instances and classes, subclass first, before
// releasing the graph containing their code.
[[nodiscard]] std::expected<MaccompatClass, macho::ParseError>
register_image(const macho::BoundGraph& bound, std::size_t image_index);

} // namespace logic_compat::objc
