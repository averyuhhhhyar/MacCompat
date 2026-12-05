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
// opcode decoder: two length bytes split the rest into data-slot contents and
// the rebase, bind and lazy-bind tables.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* input, std::size_t size)
{
    constexpr std::uint64_t base = 0x1'0000'0000;
    std::vector<std::byte> image(linkedit_offset + 3 * table_capacity);
    std::size_t command = 32;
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
    segment("__DATA", base + data_offset, 0x2000, data_offset, data_size, 3);
    segment("__LINKEDIT", base + 0x3000, 0x1000, linkedit_offset, 3 * table_capacity, 1);
    for (int index = 0; index < 3; ++index)
    {
        put(image, command, 0x0c);
        put(image, command + 4, 32);
        put(image, command + 8, 24);
        image[command + 24] = std::byte{'a'};
        command += 32;
    }
    std::span<const std::uint8_t> rest(input, size);
    const auto take = [&](std::size_t limit)
    {
        const auto part = rest.first(std::min(limit, rest.size()));
        rest = rest.subspan(part.size());
        return part;
    };
    const auto lengths = take(2);
    const auto slots = take(data_size);
    std::ranges::copy(std::as_bytes(slots), image.begin() + data_offset);
    put(image, command, 0x80000022);
    put(image, command + 4, 48);
    // Rebase, bind and lazy-bind fields; the weak-bind field between them stays empty.
    constexpr std::array<std::size_t, 3> fields{0, 1, 3};
    for (std::size_t index = 0; index < fields.size(); ++index)
    {
        const auto limit =
            index < lengths.size() ? std::size_t{lengths[index]} * 4 : table_capacity;
        const auto opcodes = take(std::min(limit, table_capacity));
        const auto offset = linkedit_offset + index * table_capacity;
        std::ranges::copy(std::as_bytes(opcodes), image.begin() + offset);
        put(image, command + 8 + fields[index] * 8, offset);
        put(image, command + 12 + fields[index] * 8, opcodes.size());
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
