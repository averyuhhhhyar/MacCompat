// SPDX-License-Identifier: GPL-3.0-or-later
#include "elf_exports.hpp"

#include <cstring>
#include <fstream>
#include <iterator>
#include <span>

#include <elf.h>

namespace logic_compat::runtime
{
namespace
{

// A bounds-checked view of `count` records at `offset`, or empty.
template <typename Record>
std::span<const Record> records(std::span<const char> file, std::uint64_t offset,
                                std::uint64_t count)
{
    if (offset > file.size() || count > (file.size() - offset) / sizeof(Record) ||
        (reinterpret_cast<std::uintptr_t>(file.data()) + offset) % alignof(Record) != 0)
    {
        return {};
    }
    return {reinterpret_cast<const Record*>(file.data() + offset), count};
}

} // namespace

std::vector<std::string> elf_exported_symbols(const std::filesystem::path& library)
{
    std::ifstream input(library, std::ios::binary);
    const std::vector<char> contents{std::istreambuf_iterator<char>(input), {}};
    const std::span<const char> file(contents);
    const auto headers = records<Elf64_Ehdr>(file, 0, 1);
    if (headers.empty() || std::memcmp(headers[0].e_ident, ELFMAG, SELFMAG) != 0 ||
        headers[0].e_ident[EI_CLASS] != ELFCLASS64 || headers[0].e_shentsize != sizeof(Elf64_Shdr))
    {
        return {};
    }
    const auto sections = records<Elf64_Shdr>(file, headers[0].e_shoff, headers[0].e_shnum);
    std::vector<std::string> names;
    for (const auto& section : sections)
    {
        if (section.sh_type != SHT_DYNSYM || section.sh_link >= sections.size())
        {
            continue;
        }
        const auto symbols =
            records<Elf64_Sym>(file, section.sh_offset, section.sh_size / sizeof(Elf64_Sym));
        const auto& table = sections[section.sh_link];
        const auto strings = records<char>(file, table.sh_offset, table.sh_size);
        for (const auto& symbol : symbols)
        {
            const auto type = ELF64_ST_TYPE(symbol.st_info);
            const auto binding = ELF64_ST_BIND(symbol.st_info);
            if (symbol.st_shndx == SHN_UNDEF || symbol.st_name >= strings.size() ||
                (type != STT_FUNC && type != STT_OBJECT && type != STT_GNU_IFUNC) ||
                (binding != STB_GLOBAL && binding != STB_WEAK) ||
                ELF64_ST_VISIBILITY(symbol.st_other) != STV_DEFAULT)
            {
                continue;
            }
            const auto* const name = strings.data() + symbol.st_name;
            const auto length = ::strnlen(name, strings.size() - symbol.st_name);
            if (length != 0 && length != strings.size() - symbol.st_name)
            {
                names.emplace_back(name, length);
            }
        }
    }
    return names;
}

} // namespace logic_compat::runtime
