// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace logic_compat::macho
{

enum class ErrorCode
{
    io,
    not_mach_o,
    malformed,
    unsupported_architecture,
    unsupported_byte_order,
    unsupported_mapping,
    mapping_failed,
    unsupported_fixups,
    unsupported_exports,
    unsupported_binding,
    unresolved_symbol,
    missing_dependency,
    unsupported_dependency,
    dependency_cycle,
    dependency_limit,
    unsupported_initializer,
    unsupported_entry_point,
    unsupported_objc_metadata
};

struct ParseError
{
    ErrorCode code;
    std::uint64_t offset;
    std::string message;
};

struct Architecture
{
    std::uint32_t cpu_type;
    std::uint32_t cpu_subtype;
    std::string name;
};

struct SliceInfo
{
    Architecture architecture;
    std::uint64_t offset;
    std::uint64_t size;
};

struct Section
{
    std::string name;
    std::string segment_name;
    std::uint64_t address;
    std::uint64_t size;
    std::uint32_t file_offset;
    std::uint32_t alignment;
    std::uint32_t relocation_offset;
    std::uint32_t relocation_count;
    std::uint32_t flags;
    bool has_file_contents;
};

struct Segment
{
    std::string name;
    std::uint64_t virtual_address;
    std::uint64_t virtual_size;
    std::uint64_t file_offset;
    std::uint64_t file_size;
    std::uint32_t maximum_protection;
    std::uint32_t initial_protection;
    std::vector<Section> sections;
    std::uint32_t flags = 0;
};

struct DynamicLibrary
{
    std::string path;
    std::string kind;
    std::uint32_t timestamp = 0;
    std::uint32_t current_version = 0;
    std::uint32_t compatibility_version = 0;
};

struct Symbol
{
    std::string name;
    std::uint8_t type;
    std::uint8_t section;
    std::uint16_t description;
    std::uint64_t value;
};

struct BuildVersion
{
    std::uint32_t platform;
    std::uint32_t minimum_os;
    std::uint32_t sdk;
};

struct CodeSignature
{
    std::uint32_t file_offset;
    std::uint32_t size;
};

struct LinkEditData
{
    std::uint32_t file_offset;
    std::uint32_t size;
};

// Offsets are slice-relative. A zero size means the table is absent.
struct DyldInfo
{
    LinkEditData rebase;
    LinkEditData bind;
    LinkEditData weak_bind;
    LinkEditData lazy_bind;
    LinkEditData exports;
};

struct Inspection
{
    std::string container_kind;
    std::string file_type;
    Architecture architecture;
    std::uint64_t slice_offset;
    std::uint64_t slice_size;
    std::uint32_t flags;
    std::uint32_t load_command_count;
    std::vector<std::uint32_t> unknown_required_commands;
    std::vector<SliceInfo> slices;
    std::vector<Segment> segments;
    std::vector<DynamicLibrary> dynamic_libraries;
    std::vector<Symbol> symbols;
    std::uint32_t symbol_count;
    bool symbols_truncated;
    std::vector<BuildVersion> build_versions;
    bool has_main_entry_point;
    std::uint64_t main_entry_point;
    bool has_code_signature;
    CodeSignature code_signature;
    std::optional<std::array<std::byte, 16>> uuid;
    std::vector<std::string> run_paths;
    std::optional<LinkEditData> chained_fixups;
    // From LC_DYLD_EXPORTS_TRIE, or the non-empty export table of LC_DYLD_INFO.
    std::optional<LinkEditData> exports_trie;
    std::optional<DyldInfo> dyld_info;
    std::optional<std::string> dynamic_linker;
    bool has_legacy_initializer = false;
    std::uint64_t main_stack_size = 0;
    bool has_thread_entry = false;
};

struct Options
{
    bool collect_symbols = false;
    std::size_t maximum_symbols = 1000;
    std::optional<std::uint64_t> maximum_file_bytes = std::nullopt;
};

[[nodiscard]] std::expected<Inspection, ParseError>
inspect_bytes(const std::vector<std::byte>& bytes, Options options = {});

[[nodiscard]] std::expected<Inspection, ParseError> inspect_file(const std::filesystem::path& path,
                                                                 Options options = {});

} // namespace logic_compat::macho
