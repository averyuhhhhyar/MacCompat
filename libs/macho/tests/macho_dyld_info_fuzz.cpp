// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/fixups.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <string_view>

namespace
{

constexpr std::size_t data_offset = 0x1000;
constexpr std::size_t data_size = 256;
constexpr std::size_t linkedit_offset = 0x2000;
constexpr std::size_t table_capacity = 0x400;

void put(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value,
         std::size_t width = 4)
{
    std::memcpy(bytes.data() + offset, &value, width);
}

} // namespace

// Wraps the input in a valid three-dependency image so mutations reach the
// opcode decoder: three length bytes and a section count split the rest into
// data-slot contents, four-byte section descriptors and the rebase, bind,
// weak-bind and lazy-bind tables. A descriptor gives a section's start around
// __DATA, its size, its type and owning segment, and its name.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* input, std::size_t size)
{
    constexpr std::uint64_t base = 0x1'0000'0000;
    constexpr std::array<std::string_view, 4> section_names{"__la_symbol_ptr", "__objc_classrefs",
                                                            "__data", "__got"};
    std::vector<std::byte> image(linkedit_offset + 4 * table_capacity);
    std::span<const std::uint8_t> rest(input, size);
    const auto take = [&](std::size_t limit)
    {
        const auto part = rest.first(std::min(limit, rest.size()));
        rest = rest.subspan(part.size());
        return part;
    };
    const auto lengths = take(4);
    const auto slots = take(data_size);
    const auto descriptors = take(lengths.size() == 4 ? (lengths[3] & 0x0fU) * 4 : 0);
    std::size_t command = 32;
    // Appends the described sections of one segment to the command just written.
    const auto sections = [&](std::string_view owner, bool in_text)
    {
        const auto header = command - 72;
        std::uint32_t count = 0;
        for (std::size_t at = 0; at + 4 <= descriptors.size(); at += 4)
        {
            const auto descriptor = descriptors.subspan(at, 4);
            if (((descriptor[2] & 0x80) != 0) != in_text)
            {
                continue;
            }
            const auto name = section_names[descriptor[3] % section_names.size()];
            std::memcpy(image.data() + command, name.data(), name.size());
            std::memcpy(image.data() + command + 16, owner.data(), owner.size());
            put(image, command + 32,
                base + data_offset +
                    static_cast<std::uint64_t>(static_cast<std::int8_t>(descriptor[0]) * 4),
                8);
            put(image, command + 40, descriptor[1] == 0xff ? ~std::uint64_t{0} : descriptor[1], 8);
            put(image, command + 48, data_offset);
            put(image, command + 64, descriptor[2] & 0x0fU);
            command += 80;
            ++count;
        }
        put(image, header + 4, 72 + 80 * count);
        put(image, header + 64, count);
    };
    const auto segment = [&](std::string_view name, std::uint64_t address, std::uint64_t vm_size,
                             std::uint64_t file_offset, std::uint64_t file_size,
                             unsigned protection)
    {
        put(image, command, 0x19);
        put(image, command + 4, 72);
        std::memcpy(image.data() + command + 8, name.data(), name.size());
        put(image, command + 24, address, 8);
        put(image, command + 32, vm_size, 8);
        put(image, command + 40, file_offset, 8);
        put(image, command + 48, file_size, 8);
        put(image, command + 56, protection);
        put(image, command + 60, protection);
        command += 72;
    };
    segment("__PAGEZERO", 0, base, 0, 0, 0);
    segment("__TEXT", base, 0x1000, 0, 0x1000, 5);
    sections("__TEXT", true);
    segment("__DATA", base + data_offset, 0x2000, data_offset, data_size, 3);
    sections("__DATA", false);
    segment("__LINKEDIT", base + 0x3000, 0x1000, linkedit_offset, 4 * table_capacity, 1);
    for (int index = 0; index < 3; ++index)
    {
        put(image, command, 0x0c);
        put(image, command + 4, 32);
        put(image, command + 8, 24);
        image[command + 24] = std::byte{'a'};
        command += 32;
    }
    std::ranges::copy(std::as_bytes(slots), image.begin() + data_offset);
    put(image, command, 0x80000022);
    put(image, command + 4, 48);
    for (std::size_t index = 0; index < 4; ++index)
    {
        const auto limit =
            index < 3 && index < lengths.size() ? std::size_t{lengths[index]} * 4 : table_capacity;
        const auto opcodes = take(std::min(limit, table_capacity));
        const auto offset = linkedit_offset + index * table_capacity;
        std::ranges::copy(std::as_bytes(opcodes), image.begin() + offset);
        put(image, command + 8 + index * 8, offset);
        put(image, command + 12 + index * 8, opcodes.size());
    }
    command += 48;
    put(image, 0, 0xfeedfacf);
    put(image, 4, 0x01000007);
    put(image, 8, 3);
    put(image, 12, 6);
    put(image, 16, 8);
    put(image, 20, command - 32);
    static_cast<void>(logic_compat::macho::inspect_fixups(image));
    return 0;
}
