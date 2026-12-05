// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>
#include <logic_compat/objc/runtime.h>

namespace logic_compat::objc
{

// Before guest execution, registers one ivar-free root class and patches the
// writable selector references and the optional reference to the local class.
// Call once per image. Dispose all instances
// and the returned class before releasing the graph containing its code.
[[nodiscard]] std::expected<MaccompatClass, macho::ParseError>
register_image(const macho::BoundGraph& bound, std::size_t image_index);

} // namespace logic_compat::objc
