// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/nib_archive.hpp>
#include <logic_compat/byte_range.hpp>

#include <algorithm>
#include <bit>
#include <cstring>
#include <optional>

namespace logic_compat::appkit
{
namespace
{

constexpr std::string_view magic = "NIBArchive";
constexpr std::size_t header_size = magic.size() + 10 * sizeof(std::uint32_t);
constexpr std::uint32_t max_entries = 1'000'000;

class Reader
{
  public:
    Reader(std::span<const std::byte> bytes, std::size_t offset) : bytes_(bytes), offset_(offset)
    {
    }

    [[nodiscard]] std::optional<std::span<const std::byte>> take(std::size_t size)
    {
        if (!byte_range_fits(bytes_.size(), offset_, size))
        {
            return std::nullopt;
        }
        offset_ += size;
        return bytes_.subspan(offset_ - size, size);
    }

    template <typename Integer> [[nodiscard]] std::optional<Integer> little()
    {
        const auto raw = take(sizeof(Integer));
        if (!raw)
        {
            return std::nullopt;
        }
        std::uint64_t value = 0;
        for (std::size_t index = 0; index < sizeof(Integer); ++index)
        {
            value |= std::to_integer<std::uint64_t>((*raw)[index]) << (8 * index);
        }
        return static_cast<Integer>(value);
    }

    // Seven bits per byte, least significant first; the last byte has bit 7 set.
    [[nodiscard]] std::optional<std::uint32_t> varint()
    {
        std::uint64_t value = 0;
        for (unsigned shift = 0; shift < 35; shift += 7)
        {
            const auto byte = little<std::uint8_t>();
            if (!byte)
            {
                return std::nullopt;
            }
            value |= std::uint64_t{*byte & 0x7fU} << shift;
            if ((*byte & 0x80) != 0)
            {
                return value <= 0xffffffffU ? std::optional(static_cast<std::uint32_t>(value))
                                            : std::nullopt;
            }
        }
        return std::nullopt;
    }

  private:
    std::span<const std::byte> bytes_;
    std::size_t offset_;
};

std::string_view text(std::span<const std::byte> bytes)
{
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

} // namespace

const NibValue* NibObject::find(std::string_view key) const
{
    const auto value = std::ranges::find(values, key, &NibValue::key);
    return value == values.end() ? nullptr : &*value;
}

std::expected<NibArchive, std::string> parse_nib_archive(std::vector<std::byte> bytes)
{
    NibArchive archive;
    archive.bytes_ = std::move(bytes);
    const std::span<const std::byte> file(archive.bytes_);
    if (file.size() < header_size || text(file.first(magic.size())) != magic)
    {
        return std::unexpected("not a NIBArchive file");
    }
    Reader header(file, magic.size());
    const auto format = *header.little<std::uint32_t>();
    static_cast<void>(header.little<std::uint32_t>());
    struct Table
    {
        std::uint32_t count;
        std::uint32_t offset;
    };
    Table tables[4];
    for (auto& table : tables)
    {
        table = {*header.little<std::uint32_t>(), *header.little<std::uint32_t>()};
        if (table.count > max_entries || table.offset < header_size || table.offset > file.size())
        {
            return std::unexpected("NIBArchive table count or offset is out of range");
        }
    }
    if (format != 1)
    {
        return std::unexpected("unsupported NIBArchive format version");
    }
    const auto [object_table, key_table, value_table, class_table] = tables;

    std::vector<std::string_view> classes;
    // Per class, the range of its fallback class indexes in fallback_indexes.
    struct Range
    {
        std::size_t first;
        std::size_t count;
    };
    std::vector<Range> fallback_ranges;
    std::vector<std::uint32_t> fallback_indexes;
    Reader class_reader(file, class_table.offset);
    for (std::uint32_t index = 0; index < class_table.count; ++index)
    {
        const auto length = class_reader.varint();
        const auto fallbacks = length ? class_reader.varint() : std::nullopt;
        if (!fallbacks || *fallbacks > max_entries - fallback_indexes.size())
        {
            return std::unexpected("truncated NIBArchive class table");
        }
        fallback_ranges.push_back({fallback_indexes.size(), *fallbacks});
        for (std::uint32_t fallback = 0; fallback < *fallbacks; ++fallback)
        {
            const auto class_index = class_reader.little<std::uint32_t>();
            if (!class_index)
            {
                return std::unexpected("truncated NIBArchive class table");
            }
            fallback_indexes.push_back(*class_index);
        }
        const auto name = class_reader.take(*length);
        if (!name || name->empty() || name->back() != std::byte{0} ||
            std::ranges::count(*name, std::byte{0}) != 1)
        {
            return std::unexpected("invalid NIBArchive class name");
        }
        classes.push_back(text(name->first(name->size() - 1)));
    }
    for (const auto class_index : fallback_indexes)
    {
        if (class_index >= classes.size())
        {
            return std::unexpected("invalid NIBArchive fallback class");
        }
        archive.fallback_class_names_.push_back(classes[class_index]);
    }
    std::vector<std::string_view> keys;
    Reader key_reader(file, key_table.offset);
    for (std::uint32_t index = 0; index < key_table.count; ++index)
    {
        const auto length = key_reader.varint();
        const auto key = length ? key_reader.take(*length) : std::nullopt;
        if (!key)
        {
            return std::unexpected("truncated NIBArchive key table");
        }
        keys.push_back(text(*key));
    }

    using Type = NibValue::Type;
    Reader value_reader(file, value_table.offset);
    archive.values_.reserve(value_table.count);
    for (std::uint32_t index = 0; index < value_table.count; ++index)
    {
        const auto key = value_reader.varint();
        const auto type = key ? value_reader.little<std::uint8_t>() : std::nullopt;
        if (!type || *key >= keys.size() || *type > static_cast<std::uint8_t>(Type::object))
        {
            return std::unexpected("invalid NIBArchive value key or type");
        }
        NibValue value{keys[*key], static_cast<Type>(*type)};
        bool complete = true;
        const auto integer = [&]<typename Integer>(std::type_identity<Integer>)
        {
            const auto raw = value_reader.little<Integer>();
            complete = raw.has_value();
            value.integer = raw.value_or(0);
        };
        switch (value.type)
        {
        case Type::int8:
            integer(std::type_identity<std::int8_t>{});
            break;
        case Type::int16:
            integer(std::type_identity<std::int16_t>{});
            break;
        case Type::int32:
            integer(std::type_identity<std::int32_t>{});
            break;
        case Type::int64:
            integer(std::type_identity<std::int64_t>{});
            break;
        case Type::boolean_false:
        case Type::boolean_true:
            value.integer = value.type == Type::boolean_true;
            break;
        case Type::float32:
        {
            const auto raw = value_reader.little<std::uint32_t>();
            complete = raw.has_value();
            value.real = std::bit_cast<float>(raw.value_or(0));
            break;
        }
        case Type::float64:
        {
            const auto raw = value_reader.little<std::uint64_t>();
            complete = raw.has_value();
            value.real = std::bit_cast<double>(raw.value_or(0));
            break;
        }
        case Type::data:
        {
            const auto length = value_reader.varint();
            const auto data = length ? value_reader.take(*length) : std::nullopt;
            complete = data.has_value();
            value.data = data.value_or(std::span<const std::byte>{});
            break;
        }
        case Type::null:
            break;
        case Type::object:
        {
            const auto reference = value_reader.little<std::uint32_t>();
            complete = reference && *reference < object_table.count;
            value.integer = reference.value_or(0);
            break;
        }
        }
        if (!complete)
        {
            return std::unexpected("truncated NIBArchive value or dangling object reference");
        }
        archive.values_.push_back(value);
    }

    Reader object_reader(file, object_table.offset);
    const std::span<const NibValue> values(archive.values_);
    for (std::uint32_t index = 0; index < object_table.count; ++index)
    {
        const auto class_index = object_reader.varint();
        const auto first = class_index ? object_reader.varint() : std::nullopt;
        const auto count = first ? object_reader.varint() : std::nullopt;
        if (!count || *class_index >= classes.size() || *first > values.size() ||
            *count > values.size() - *first)
        {
            return std::unexpected("invalid NIBArchive object record");
        }
        const auto [fallback_first, fallback_count] = fallback_ranges[*class_index];
        archive.objects_.push_back(
            {classes[*class_index],
             std::span(archive.fallback_class_names_).subspan(fallback_first, fallback_count),
             values.subspan(*first, *count)});
    }
    if (archive.objects_.empty())
    {
        return std::unexpected("NIBArchive has no root object");
    }
    return archive;
}

} // namespace logic_compat::appkit
