// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace logic_compat::appkit
{

// One coded key and value of an object in a compiled nib.
struct NibValue
{
    enum class Type : std::uint8_t
    {
        int8,
        int16,
        int32,
        int64,
        boolean_false,
        boolean_true,
        float32,
        float64,
        data,
        null,
        object
    };

    std::string_view key;
    Type type;
    // The integer, the boolean as 0 or 1, or the referenced object's index.
    std::int64_t integer = 0;
    double real = 0;
    std::span<const std::byte> data = {};
};

struct NibObject
{
    std::string_view class_name;
    std::span<const NibValue> values;

    [[nodiscard]] const NibValue* find(std::string_view key) const;
};

// The object table of a NIBArchive file (the format ibtool writes for macOS
// 10.13 and later). Object 0 is the archive root. Views borrow from the
// archive, which owns a copy of the file.
class NibArchive
{
  public:
    [[nodiscard]] std::span<const NibObject> objects() const noexcept
    {
        return objects_;
    }

  private:
    friend std::expected<NibArchive, std::string> parse_nib_archive(std::vector<std::byte>);
    std::vector<std::byte> bytes_;
    std::vector<NibValue> values_;
    std::vector<NibObject> objects_;
};

// Validates every count, offset, index and reference; an object reference
// always names an existing object. Does not interpret classes or keys.
[[nodiscard]] std::expected<NibArchive, std::string>
parse_nib_archive(std::vector<std::byte> bytes);

} // namespace logic_compat::appkit
