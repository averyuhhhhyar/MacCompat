// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>
#include <logic_compat/objc/runtime.h>

#include <array>
#include <span>

namespace logic_compat::objc
{

struct ImportedClass
{
    std::size_t provider_index;
    std::string_view name;
};

// Before guest execution, registers an ivar-free root and optional local
// subclass and patches writable references. Returns the root handle.
// Only the listed providers and already-registered class names can satisfy
// external references. Keep those classes alive while the image uses them.
// Call once per image. Dispose instances and classes, subclass first, before
// releasing the graph containing their code.
[[nodiscard]] std::expected<MaccompatClass, macho::ParseError>
register_image(const macho::BoundGraph& bound, std::size_t image_index);
[[nodiscard]] std::expected<MaccompatClass, macho::ParseError>
register_image(const macho::BoundGraph& bound, std::size_t image_index,
               std::span<const ImportedClass> imported_classes);

// Includes all guest classes in allocation order (unused entries are null).
// Dispose in reverse order before releasing the graph or its host superclass.
using ImageClasses = std::array<MaccompatClass, 2>;
[[nodiscard]] std::expected<ImageClasses, macho::ParseError>
register_image_classes(const macho::BoundGraph& bound, std::size_t image_index,
                       std::span<const ImportedClass> imported_classes);
void dispose_image_classes(const ImageClasses& classes);

} // namespace logic_compat::objc
