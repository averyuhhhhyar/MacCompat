// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>
#include <logic_compat/macho/inspector.hpp>
#include <logic_compat/platform.hpp>

#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace
{

void print_usage()
{
    std::cout << "Usage: macho-inspect [--symbols] FILE\n"
              << "Inspect a little-endian Intel x86_64 Mach-O binary without executing it.\n";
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

    auto inspection =
        logic_compat::macho::inspect_file(file_path, {.collect_symbols = include_symbols});
    if (!inspection)
    {
        logic_compat::log_error("{} at offset {}: {}", file_path, inspection.error().offset,
                                inspection.error().message);
        return EXIT_FAILURE;
    }

    print_inspection(*inspection);
    return EXIT_SUCCESS;
}
