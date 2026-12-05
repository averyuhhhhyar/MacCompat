// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace logic_compat::test
{

// Writes NIBArchive files for tests, in the layout ibtool produces.
class NibBuilder
{
  public:
    struct Reference
    {
        std::uint32_t object;
    };
    struct Nil
    {
    };
    using Value = std::variant<bool, std::int32_t, double, std::string, Reference, Nil>;
    struct Field
    {
        std::string key;
        Value value;
    };

    // Returns the object's index. References may name later objects.
    std::uint32_t add(std::string class_name, std::vector<Field> fields)
    {
        objects_.push_back({std::move(class_name), std::move(fields)});
        return static_cast<std::uint32_t>(objects_.size() - 1);
    }

    // For graphs with cycles: an object whose fields are supplied later.
    std::uint32_t declare(std::string class_name)
    {
        return add(std::move(class_name), {});
    }

    void define(std::uint32_t object, std::vector<Field> fields)
    {
        objects_.at(object).fields = std::move(fields);
    }

    // Records that objects of class_name may be decoded as fallback instead.
    void add_fallback(std::string class_name, std::string fallback)
    {
        fallbacks_.push_back({std::move(class_name), std::move(fallback)});
    }

    [[nodiscard]] std::vector<std::byte> build() const
    {
        std::vector<std::string> keys;
        std::vector<std::string> classes;
        const auto index_of = [](std::vector<std::string>& table, const std::string& name)
        {
            for (std::size_t index = 0; index < table.size(); ++index)
            {
                if (table[index] == name)
                {
                    return static_cast<std::uint32_t>(index);
                }
            }
            table.push_back(name);
            return static_cast<std::uint32_t>(table.size() - 1);
        };
        std::string object_bytes;
        std::string value_bytes;
        std::uint32_t value_count = 0;
        for (const auto& object : objects_)
        {
            varint(object_bytes, index_of(classes, object.class_name));
            varint(object_bytes, value_count);
            varint(object_bytes, static_cast<std::uint32_t>(object.fields.size()));
            for (const auto& field : object.fields)
            {
                ++value_count;
                varint(value_bytes, index_of(keys, field.key));
                if (const auto* flag = std::get_if<bool>(&field.value))
                {
                    value_bytes += static_cast<char>(*flag ? 5 : 4);
                }
                else if (const auto* integer = std::get_if<std::int32_t>(&field.value))
                {
                    value_bytes += '\x02';
                    raw(value_bytes, *integer);
                }
                else if (const auto* real = std::get_if<double>(&field.value))
                {
                    value_bytes += '\x07';
                    raw(value_bytes, *real);
                }
                else if (const auto* text = std::get_if<std::string>(&field.value))
                {
                    value_bytes += '\x08';
                    varint(value_bytes, static_cast<std::uint32_t>(text->size()));
                    value_bytes += *text;
                }
                else if (const auto* reference = std::get_if<Reference>(&field.value))
                {
                    value_bytes += '\x0a';
                    raw(value_bytes, reference->object);
                }
                else
                {
                    value_bytes += '\x09';
                }
            }
        }
        std::string key_bytes;
        for (const auto& key : keys)
        {
            varint(key_bytes, static_cast<std::uint32_t>(key.size()));
            key_bytes += key;
        }
        std::vector<std::vector<std::uint32_t>> class_fallbacks(classes.size());
        for (const auto& [name, fallback] : fallbacks_)
        {
            const auto fallback_index = index_of(classes, fallback);
            class_fallbacks.resize(classes.size());
            class_fallbacks[index_of(classes, name)].push_back(fallback_index);
        }
        std::string class_bytes;
        for (std::size_t index = 0; index < classes.size(); ++index)
        {
            const auto& name = classes[index];
            varint(class_bytes, static_cast<std::uint32_t>(name.size() + 1));
            varint(class_bytes, static_cast<std::uint32_t>(class_fallbacks[index].size()));
            for (const auto fallback : class_fallbacks[index])
            {
                raw(class_bytes, fallback);
            }
            class_bytes += name;
            class_bytes += '\0';
        }
        std::string file = "NIBArchive";
        const std::uint32_t header_size = 50;
        const auto table = [&](std::size_t count, std::size_t offset)
        {
            raw(file, static_cast<std::uint32_t>(count));
            raw(file, static_cast<std::uint32_t>(offset));
        };
        raw(file, std::uint32_t{1});
        raw(file, std::uint32_t{10});
        std::size_t offset = header_size;
        table(objects_.size(), offset);
        offset += object_bytes.size();
        table(keys.size(), offset);
        offset += key_bytes.size();
        table(value_count, offset);
        offset += value_bytes.size();
        table(classes.size(), offset);
        file += object_bytes + key_bytes + value_bytes + class_bytes;
        const auto* const first = reinterpret_cast<const std::byte*>(file.data());
        return {first, first + file.size()};
    }

    // Seven bits per byte, least significant first; the last byte has bit 7 set.
    static void varint(std::string& out, std::uint32_t value)
    {
        for (; value > 0x7f; value >>= 7)
        {
            out += static_cast<char>(value & 0x7f);
        }
        out += static_cast<char>(value | 0x80);
    }

    template <typename Scalar> static void raw(std::string& out, Scalar value)
    {
        char bytes[sizeof(Scalar)];
        std::memcpy(bytes, &value, sizeof(Scalar));
        out.append(bytes, sizeof(Scalar));
    }

  private:
    struct Object
    {
        std::string class_name;
        std::vector<Field> fields;
    };
    std::vector<Object> objects_;
    std::vector<std::pair<std::string, std::string>> fallbacks_;
};

} // namespace logic_compat::test
