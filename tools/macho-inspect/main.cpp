// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>
#include <logic_compat/macho/exports.hpp>
#include <logic_compat/macho/fixups.hpp>
#include <logic_compat/macho/inspector.hpp>
#include <logic_compat/platform.hpp>

#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{

void print_usage()
{
    std::cout << "Usage: macho-inspect [--symbols] [--fixups] [--exports] FILE\n"
              << "Inspect a little-endian Intel x86_64 Mach-O binary without executing it.\n";
}

std::optional<std::vector<std::byte>> read_file(const std::string& path)
{
    std::ifstream input(path, std::ios::binary);
    const std::vector<char> contents{std::istreambuf_iterator<char>(input),
                                     std::istreambuf_iterator<char>()};
    if (!input)
    {
        logic_compat::log_error("{}: cannot read file", path);
        return std::nullopt;
    }
    const auto bytes = std::as_bytes(std::span{contents});
    return std::vector<std::byte>{bytes.begin(), bytes.end()};
}

// Locations and rebase targets are printed relative to the image base.
bool print_fixups(const std::string& path)
{
    const auto bytes = read_file(path);
    if (!bytes)
    {
        return false;
    }
    const auto fixups = logic_compat::macho::inspect_fixups(*bytes);
    if (!fixups)
    {
        logic_compat::log_error("{} at offset {}: {}", path, fixups.error().offset,
                                fixups.error().message);
        return false;
    }
    std::cout << "Fixups: " << fixups->rebases.size() << " rebases, " << fixups->binds.size()
              << " binds, " << fixups->imports.size() << " imports\n"
              << std::hex;
    for (const auto& rebase : fixups->rebases)
    {
        std::cout << "  rebase 0x" << rebase.location << " -> 0x" << rebase.target;
        if (rebase.high8 != 0)
        {
            std::cout << " high8 0x" << static_cast<unsigned>(rebase.high8);
        }
        std::cout << '\n';
    }
    for (const auto& bind : fixups->binds)
    {
        const auto& import = fixups->imports[bind.import_index];
        std::cout << (import.coalesced ? "  weak-bind 0x" : "  bind 0x") << bind.location
                  << std::dec << " ordinal " << import.library_ordinal
                  << (import.weak_import ? " weak " : " ") << import.symbol << " addend "
                  << import.addend + bind.inline_addend << '\n'
                  << std::hex;
    }
    for (const auto& name : fixups->strong_definition_markers)
    {
        std::cout << "  strong definition " << name << '\n';
    }
    std::cout << std::dec;
    return true;
}

// Keeps a name from the image on one output line.
std::string escaped(std::string_view text)
{
    constexpr std::string_view digits = "0123456789abcdef";
    std::string result;
    for (const unsigned char byte : text)
    {
        if (byte < 0x20 || byte == 0x7f || byte == '\\')
        {
            result += {'\\', 'x', digits[byte >> 4], digits[byte & 0xf]};
        }
        else
        {
            result += static_cast<char>(byte);
        }
    }
    return result;
}

// Values are image offsets, except absolute values.
bool print_exports(const std::string& path)
{
    using logic_compat::macho::ExportKind;
    const auto bytes = read_file(path);
    if (!bytes)
    {
        return false;
    }
    const auto exports = logic_compat::macho::list_exports(*bytes);
    if (!exports)
    {
        logic_compat::log_error("{} at offset {}: {}", path, exports.error().offset,
                                exports.error().message);
        return false;
    }
    std::cout << "Exports: " << exports->size() << '\n';
    for (const auto& [name, symbol] : *exports)
    {
        std::cout << "  " << escaped(name);
        if (symbol.kind == ExportKind::reexport)
        {
            std::cout << " re-export " << escaped(symbol.imported_name) << " ordinal "
                      << symbol.library_ordinal;
        }
        else
        {
            std::cout << " 0x" << std::hex << symbol.value;
            if (symbol.resolver_offset)
            {
                std::cout << " resolver 0x" << *symbol.resolver_offset;
            }
            std::cout << std::dec
                      << (symbol.kind == ExportKind::absolute              ? " absolute"
                          : symbol.kind == ExportKind::thread_local_symbol ? " thread-local"
                                                                           : "");
        }
        std::cout << (symbol.weak_definition ? " weak\n" : "\n");
    }
    return true;
}

void print_inspection(const logic_compat::macho::Inspection& inspection)
{
    std::cout << "Host: " << logic_compat::host_os_name() << " "
              << logic_compat::host_architecture_name() << '\n'
              << "Container: " << inspection.container_kind << '\n'
              << "Architecture: " << inspection.architecture.name << " (CPU type 0x" << std::hex
              << inspection.architecture.cpu_type << ", subtype 0x"
              << inspection.architecture.cpu_subtype << std::dec << ")\n"
              << "File type: " << inspection.file_type << '\n'
              << "Slice: offset " << inspection.slice_offset << ", size " << inspection.slice_size
              << " bytes\n"
              << "Load commands: " << inspection.load_command_count << '\n'
              << "Header flags: 0x" << std::hex << inspection.flags << std::dec << '\n';

    if (inspection.slices.size() > 1)
    {
        std::cout << "Universal slices:\n";
        for (const auto& slice : inspection.slices)
        {
            std::cout << "  " << slice.architecture.name << ": offset " << slice.offset << ", size "
                      << slice.size << " bytes\n";
        }
    }

    for (const auto& version : inspection.build_versions)
    {
        std::cout << "Build version: platform " << version.platform << ", minimum OS 0x" << std::hex
                  << version.minimum_os << ", SDK 0x" << version.sdk << std::dec << '\n';
    }

    if (inspection.has_main_entry_point)
    {
        std::cout << "Entry point image offset: 0x" << std::hex << inspection.main_entry_point
                  << std::dec << '\n';
    }

    if (inspection.uuid)
    {
        std::cout << "UUID: " << std::hex << std::setfill('0');
        for (std::size_t index = 0; index < inspection.uuid->size(); ++index)
        {
            if (index == 4 || index == 6 || index == 8 || index == 10)
            {
                std::cout << '-';
            }
            std::cout << std::setw(2) << std::to_integer<unsigned>((*inspection.uuid)[index]);
        }
        std::cout << std::dec << std::setfill(' ') << '\n';
    }

    if (!inspection.unknown_required_commands.empty())
    {
        std::cout << "Unknown required load commands:";
        for (const auto command : inspection.unknown_required_commands)
        {
            std::cout << " 0x" << std::hex << command << std::dec;
        }
        std::cout << '\n';
    }

    std::cout << "Segments:\n";
    for (const auto& segment : inspection.segments)
    {
        std::cout << "  " << segment.name << ": VM 0x" << std::hex << segment.virtual_address
                  << "+0x" << segment.virtual_size << ", file 0x" << segment.file_offset << "+0x"
                  << segment.file_size << std::dec << ", protections init/max "
                  << segment.initial_protection << '/' << segment.maximum_protection << '\n';
        for (const auto& section : segment.sections)
        {
            std::cout << "    " << section.segment_name << ',' << section.name << ": address 0x"
                      << std::hex << section.address << ", size 0x" << section.size << std::dec;
            if (!section.has_file_contents)
            {
                std::cout << " (zero-fill)";
            }
            std::cout << '\n';
        }
    }

    if (inspection.dynamic_linker)
    {
        std::cout << "Dynamic linker: " << *inspection.dynamic_linker << '\n';
    }
    std::cout << "Dynamic libraries:\n";
    for (const auto& library : inspection.dynamic_libraries)
    {
        std::cout << "  " << library.kind << ": " << library.path << " (current 0x" << std::hex
                  << library.current_version << ", compatibility 0x"
                  << library.compatibility_version << std::dec << ")\n";
    }
    if (!inspection.run_paths.empty())
    {
        std::cout << "Run paths:\n";
        for (const auto& path : inspection.run_paths)
        {
            std::cout << "  " << path << '\n';
        }
    }

    std::cout << "Symbols: " << inspection.symbol_count;
    if (inspection.symbols_truncated)
    {
        std::cout << " (display limited to " << inspection.symbols.size() << ')';
    }
    std::cout << '\n';
    for (const auto& symbol : inspection.symbols)
    {
        std::cout << "  " << symbol.name << " (type 0x" << std::hex
                  << static_cast<unsigned>(symbol.type) << ", section " << std::dec
                  << static_cast<unsigned>(symbol.section) << ", value 0x" << std::hex
                  << symbol.value << std::dec << ")\n";
    }

    if (inspection.has_code_signature)
    {
        std::cout << "Code-signature metadata: offset " << inspection.code_signature.file_offset
                  << ", size " << inspection.code_signature.size << " bytes (not verified)\n";
    }
    if (inspection.chained_fixups)
    {
        std::cout << "Chained fixups: offset " << inspection.chained_fixups->file_offset
                  << ", size " << inspection.chained_fixups->size << " bytes\n";
    }
    if (inspection.dyld_info)
    {
        const auto& info = *inspection.dyld_info;
        std::cout << "Dyld info: rebase " << info.rebase.size << ", bind " << info.bind.size
                  << ", weak bind " << info.weak_bind.size << ", lazy bind " << info.lazy_bind.size
                  << " bytes\n";
    }
    if (inspection.exports_trie)
    {
        std::cout << "Exports trie: offset " << inspection.exports_trie->file_offset << ", size "
                  << inspection.exports_trie->size << " bytes\n";
    }
}

} // namespace

int main(int argc, char** argv)
{
    logic_compat::initialize_logging();
    bool include_symbols = false;
    bool include_fixups = false;
    bool include_exports = false;
    std::string_view file_path;
    for (int index = 1; index < argc; ++index)
    {
        const std::string_view argument(argv[index]);
        if (argument == "--help" || argument == "-h")
        {
            print_usage();
            return EXIT_SUCCESS;
        }
        if (argument == "--symbols")
        {
            include_symbols = true;
        }
        else if (argument == "--fixups")
        {
            include_fixups = true;
        }
        else if (argument == "--exports")
        {
            include_exports = true;
        }
        else if (!argument.empty() && argument.front() == '-')
        {
            logic_compat::log_error("unknown option: {}", argument);
            print_usage();
            return EXIT_FAILURE;
        }
        else if (file_path.empty())
        {
            file_path = argument;
        }
        else
        {
            logic_compat::log_error("expected exactly one input file");
            print_usage();
            return EXIT_FAILURE;
        }
    }

    if (file_path.empty())
    {
        print_usage();
        return EXIT_FAILURE;
    }

    const auto inspection =
        logic_compat::macho::inspect_file(file_path, {.collect_symbols = include_symbols});
    if (!inspection)
    {
        logic_compat::log_error("{} at offset {}: {}", file_path, inspection.error().offset,
                                inspection.error().message);
        return EXIT_FAILURE;
    }

    print_inspection(*inspection);
    const std::string path(file_path);
    const auto fixups_printed = !include_fixups || print_fixups(path);
    const auto exports_printed = !include_exports || print_exports(path);
    return fixups_printed && exports_printed ? EXIT_SUCCESS : EXIT_FAILURE;
}
