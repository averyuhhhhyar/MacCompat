// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <array>
#include <cstddef>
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
    unsupported_objc_metadata,
    unsupported_unwind
};

struct ParseError
{
    ErrorCode code;
    u64 offset;
    std::string message;
};

struct Architecture
{
    u32 cpu_type;
    u32 cpu_subtype;
    std::string name;
};

struct SliceInfo
{
    Architecture architecture;
    u64 offset;
    u64 size;
};

struct Section
{
    std::string name;
    std::string segment_name;
    u64 address;
    u64 size;
    u32 file_offset;
    u32 alignment;
    u32 relocation_offset;
    u32 relocation_count;
    u32 flags;
    bool has_file_contents;
};

struct Segment
{
    std::string name;
    u64 virtual_address;
    u64 virtual_size;
    u64 file_offset;
    u64 file_size;
    u32 maximum_protection;
    u32 initial_protection;
    std::vector<Section> sections;
    u32 flags = 0;
};

struct DynamicLibrary
{
    std::string path;
    std::string kind;
    u32 timestamp = 0;
    u32 current_version = 0;
    u32 compatibility_version = 0;
};

struct Symbol
{
    std::string name;
    u8 type;
    u8 section;
    u16 description;
    u64 value;
};

struct BuildVersion
{
    u32 platform;
    u32 minimum_os;
    u32 sdk;
};

struct CodeSignature
{
    u32 file_offset;
    u32 size;
};

struct LinkEditData
{
    u32 file_offset;
    u32 size;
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
    u64 slice_offset;
    u64 slice_size;
    u32 flags;
    u32 load_command_count;
    std::vector<u32> unknown_required_commands;
    std::vector<SliceInfo> slices;
    std::vector<Segment> segments;
    std::vector<DynamicLibrary> dynamic_libraries;
    std::vector<Symbol> symbols;
    u32 symbol_count;
    bool symbols_truncated;
    std::vector<BuildVersion> build_versions;
    bool has_main_entry_point;
    u64 main_entry_point;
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
    u64 main_stack_size = 0;
    bool has_thread_entry = false;
};

struct Options
{
    bool collect_symbols = false;
    usize maximum_symbols = 1000;
    std::optional<u64> maximum_file_bytes = std::nullopt;
};

[[nodiscard]] auto inspect_bytes(const std::vector<std::byte>& bytes, Options options = {})
    -> std::expected<Inspection, ParseError>;

// Opens only regular files for reading; requires /proc/thread-self/fd.
[[nodiscard]] auto inspect_file(const std::filesystem::path& path, Options options = {})
    -> std::expected<Inspection, ParseError>;

} // namespace logic_compat::macho
