// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string_view>

namespace logic_compat::runtime
{

// CFStringEncoding is a 32-bit value on Intel macOS.
inline constexpr std::uint32_t cf_string_encoding_invalid = 0xFFFFFFFFU;

// Maps a charset name to a CFStringEncoding, ignoring ASCII case. Covers the
// Unicode forms, ISO 8859 parts, Windows code pages named with "windows-" or
// "cp", and a fixed list of web charsets. Other names, including aliases
// macOS resolves through ICU, give cf_string_encoding_invalid.
[[nodiscard]] std::uint32_t cf_string_encoding_from_iana_name(std::string_view name) noexcept;

// CFStringConvertEncodingToNSStringEncoding: the sixteen encodings with small
// NSStringEncoding values, otherwise the encoding with bit 31 set.
[[nodiscard]] unsigned long ns_string_encoding_from_cf(std::uint32_t encoding) noexcept;

} // namespace logic_compat::runtime
