// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/exports.hpp>

#include <algorithm>
#include <cstring>
#include <functional>
#include <ranges>
#include <span>
#include <string_view>

namespace
{

constexpr std::size_t trie_offset = 80;

void put(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value)
{
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

bool same(const logic_compat::macho::Export& left, const logic_compat::macho::Export& right)
{
    return left.kind == right.kind && left.weak_definition == right.weak_definition &&
           left.value == right.value && left.resolver_offset == right.resolver_offset &&
           left.library_ordinal == right.library_ordinal &&
           left.imported_name == right.imported_name;
}

} // namespace

// The first byte gives the length of a name to look up, which follows it. The
// rest is the export trie of an image with one dependency. A trie that lists
// must agree with lookup on every name tried.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* input, std::size_t size)
{
    using namespace logic_compat::macho;
    std::span<const std::uint8_t> rest(input, size);
    std::string_view name;
    if (!rest.empty())
    {
        const auto length = std::min<std::size_t>(rest.front() % 64, rest.size() - 1);
        name = {reinterpret_cast<const char*>(rest.data()) + 1, length};
        rest = rest.subspan(1 + length);
    }

    std::vector<std::byte> image(trie_offset + rest.size());
    put(image, 0, 0xfeedfacf);
    put(image, 4, 0x01000007);
    put(image, 8, 3);
    put(image, 12, 6);
    put(image, 16, 2);
    put(image, 20, trie_offset - 32);
    put(image, 32, 0x0c);
    put(image, 36, 32);
    put(image, 40, 24);
    image[56] = std::byte{'a'};
    put(image, 64, 0x80000033);
    put(image, 68, 16);
    put(image, 72, trie_offset);
    put(image, 76, static_cast<std::uint32_t>(rest.size()));
    std::ranges::copy(std::as_bytes(rest), image.begin() + trie_offset);

    const auto found = lookup_export(image, name);
    const auto listed = list_exports(image);
    if (!listed)
    {
        return 0;
    }
    const auto sorted = std::ranges::adjacent_find(*listed, std::ranges::greater_equal{},
                                                   &NamedExport::name) == listed->end();
    const auto entry = std::ranges::find(*listed, name, &NamedExport::name);
    const auto valid_name = name.find('\0') == std::string_view::npos;
    if (!sorted || (valid_name && (!found || found->has_value() != (entry != listed->end()))) ||
        (entry != listed->end() && !same(**found, entry->symbol)))
    {
        __builtin_trap();
    }
    for (const auto& [listed_name, symbol] : *listed | std::views::take(64))
    {
        const auto again = lookup_export(image, listed_name);
        if (!again || !*again || !same(**again, symbol))
        {
            __builtin_trap();
        }
    }
    return 0;
}
