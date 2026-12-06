// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <span>
#include <type_traits>

namespace logic_compat
{

// The caller supplies a checked field. Its address need not be aligned for Integer.
template <std::integral Integer>
    requires(!std::same_as<Integer, bool> && std::same_as<Integer, std::remove_cv_t<Integer>>)
[[nodiscard]] auto decode_integer(std::span<const std::byte, sizeof(Integer)> field,
                                  std::endian order) noexcept -> Integer
{
    static_assert(std::endian::native == std::endian::little ||
                  std::endian::native == std::endian::big);
    Integer value;
    std::memcpy(&value, field.data(), sizeof(value));
    return order == std::endian::native ? value : std::byteswap(value);
}

} // namespace logic_compat
