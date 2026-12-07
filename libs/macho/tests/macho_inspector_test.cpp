// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/exports.hpp>
#include <logic_compat/macho/inspection_snapshot.hpp>
#include <logic_compat/macho/inspector.hpp>
#include <logic_compat/platform.hpp>

#include "../macho_exports_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <unistd.h>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* input, std::size_t size);

namespace
{

using logic_compat::macho::ErrorCode;
using logic_compat::macho::inspect_bytes;
using logic_compat::macho::Options;

constexpr std::uint32_t cpu_x86_64 = 0x01000007;
constexpr std::uint32_t cpu_arm64 = 0x0100000c;
constexpr std::size_t header_size = 32;
constexpr std::size_t segment_command_offset = header_size;
constexpr std::size_t segment_command_size = 152;
constexpr std::size_t dylib_command_offset = segment_command_offset + segment_command_size;
constexpr std::size_t dylib_command_size = 56;
constexpr std::size_t symtab_command_offset = dylib_command_offset + dylib_command_size;
constexpr std::size_t build_version_command_offset = symtab_command_offset + 24;
constexpr std::size_t signature_command_offset = build_version_command_offset + 24;
constexpr std::size_t dylib_name_offset = 24;
constexpr std::uint32_t lc_segment_64 = 0x19;
constexpr std::uint32_t lc_symtab = 0x02;
constexpr std::uint32_t lc_load_dylib = 0x0c;
constexpr std::uint32_t lc_load_dylinker = 0x0e;
constexpr std::uint32_t lc_build_version = 0x32;
constexpr std::uint32_t lc_code_signature = 0x1d;
constexpr std::uint32_t lc_uuid = 0x1b;
constexpr std::uint32_t lc_rpath = 0x8000001c;
constexpr std::uint32_t lc_dyld_exports_trie = 0x80000033;
constexpr std::uint32_t lc_dyld_chained_fixups = 0x80000034;
constexpr std::uint32_t section_zero_fill = 0x01;
constexpr std::string_view fixture_symbol_names{"\0_main\0_undefined\0", 18};

struct Fixture
{
    std::vector<std::byte> bytes;
    std::uint32_t symbol_offset;
    std::uint32_t string_offset;
    std::uint32_t signature_offset;
};

std::size_t aligned_size(std::size_t value, std::size_t alignment)
{
    return (value + alignment - 1) & ~(alignment - 1);
}

void put_u32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value)
{
    for (std::size_t index = 0; index < 4; ++index)
    {
        bytes[offset + index] = static_cast<std::byte>((value >> (index * 8)) & 0xff);
    }
}

void put_u64(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value)
{
    put_u32(bytes, offset, static_cast<std::uint32_t>(value));
    put_u32(bytes, offset + 4, static_cast<std::uint32_t>(value >> 32));
}

void put_be32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value)
{
    for (std::size_t index = 0; index < 4; ++index)
    {
        bytes[offset + index] = static_cast<std::byte>((value >> ((3 - index) * 8)) & 0xff);
    }
}

void put_be64(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value)
{
    put_be32(bytes, offset, static_cast<std::uint32_t>(value >> 32));
    put_be32(bytes, offset + 4, static_cast<std::uint32_t>(value));
}

void put_text(std::vector<std::byte>& bytes, std::size_t offset, std::string_view value)
{
    for (const char character : value)
    {
        bytes[offset++] = static_cast<std::byte>(static_cast<unsigned char>(character));
    }
}

Fixture make_thin(std::uint32_t cpu_type = cpu_x86_64, std::uint32_t cpu_subtype = 3)
{
    constexpr std::string_view library_path = "/usr/lib/libSystem.B.dylib";
    const auto dylib_command_bytes = aligned_size(dylib_name_offset + library_path.size() + 1, 8);
    const auto commands_size = segment_command_size + dylib_command_bytes + 24 + 24 + 16;
    const auto data_offset = header_size + commands_size;
    const auto symbol_offset = data_offset + 4;
    const auto string_offset = symbol_offset + 32;
    const auto signature_offset = string_offset + fixture_symbol_names.size();
    const auto file_size = signature_offset + 12;
    std::vector<std::byte> bytes(file_size);

    put_u32(bytes, 0, 0xfeedfacf);
    put_u32(bytes, 4, cpu_type);
    put_u32(bytes, 8, cpu_subtype);
    put_u32(bytes, 12, 2);
    put_u32(bytes, 16, 5);
    put_u32(bytes, 20, static_cast<std::uint32_t>(commands_size));
    put_u32(bytes, 24, 0x200000);
    put_u32(bytes, 28, 0);

    put_u32(bytes, segment_command_offset, lc_segment_64);
    put_u32(bytes, segment_command_offset + 4, segment_command_size);
    put_text(bytes, segment_command_offset + 8, "__TEXT");
    put_u64(bytes, segment_command_offset + 24, 0x100000000);
    put_u64(bytes, segment_command_offset + 32, file_size);
    put_u64(bytes, segment_command_offset + 40, 0);
    put_u64(bytes, segment_command_offset + 48, file_size);
    put_u32(bytes, segment_command_offset + 56, 5);
    put_u32(bytes, segment_command_offset + 60, 5);
    put_u32(bytes, segment_command_offset + 64, 1);
    put_u32(bytes, segment_command_offset + 68, 0);

    const auto section_offset = segment_command_offset + 72;
    put_text(bytes, section_offset, "__text");
    put_text(bytes, section_offset + 16, "__TEXT");
    put_u64(bytes, section_offset + 32, 0x100000000 + data_offset);
    put_u64(bytes, section_offset + 40, 4);
    put_u32(bytes, section_offset + 48, static_cast<std::uint32_t>(data_offset));
    put_u32(bytes, section_offset + 52, 2);
    put_u32(bytes, section_offset + 64, 0x80000400);

    put_u32(bytes, dylib_command_offset, lc_load_dylib);
    put_u32(bytes, dylib_command_offset + 4, static_cast<std::uint32_t>(dylib_command_bytes));
    put_u32(bytes, dylib_command_offset + 8, dylib_name_offset);
    put_u32(bytes, dylib_command_offset + 12, 1);
    put_u32(bytes, dylib_command_offset + 16, 0x10000);
    put_u32(bytes, dylib_command_offset + 20, 0x10000);
    put_text(bytes, dylib_command_offset + dylib_name_offset, library_path);

    put_u32(bytes, symtab_command_offset, lc_symtab);
    put_u32(bytes, symtab_command_offset + 4, 24);
    put_u32(bytes, symtab_command_offset + 8, static_cast<std::uint32_t>(symbol_offset));
    put_u32(bytes, symtab_command_offset + 12, 2);
    put_u32(bytes, symtab_command_offset + 16, static_cast<std::uint32_t>(string_offset));
    put_u32(bytes, symtab_command_offset + 20,
            static_cast<std::uint32_t>(fixture_symbol_names.size()));

    put_u32(bytes, build_version_command_offset, lc_build_version);
    put_u32(bytes, build_version_command_offset + 4, 24);
    put_u32(bytes, build_version_command_offset + 8, 1);
    put_u32(bytes, build_version_command_offset + 12, 0x000d0000);
    put_u32(bytes, build_version_command_offset + 16, 0x000e0000);
    put_u32(bytes, build_version_command_offset + 20, 0);

    put_u32(bytes, signature_command_offset, lc_code_signature);
    put_u32(bytes, signature_command_offset + 4, 16);
    put_u32(bytes, signature_command_offset + 8, static_cast<std::uint32_t>(signature_offset));
    put_u32(bytes, signature_command_offset + 12, 12);

    put_text(bytes, data_offset, "TEXT");
    put_u32(bytes, symbol_offset, 1);
    bytes[symbol_offset + 4] = std::byte{0x0f};
    bytes[symbol_offset + 5] = std::byte{1};
    put_u64(bytes, symbol_offset + 8, 0x100000000 + data_offset);
    put_u32(bytes, symbol_offset + 16, 7);
    bytes[symbol_offset + 20] = std::byte{0x01};
    put_text(bytes, string_offset, fixture_symbol_names);
    put_text(bytes, signature_offset, "SIGNATURE123");

    return {std::move(bytes), static_cast<std::uint32_t>(symbol_offset),
            static_cast<std::uint32_t>(string_offset),
            static_cast<std::uint32_t>(signature_offset)};
}

std::vector<std::byte> make_fat32(const Fixture& x86, const Fixture& arm)
{
    constexpr std::uint32_t x86_offset = 4096;
    constexpr std::uint32_t arm_offset = 8192;
    std::vector<std::byte> bytes(arm_offset + arm.bytes.size());
    put_be32(bytes, 0, 0xcafebabe);
    put_be32(bytes, 4, 2);
    put_be32(bytes, 8, cpu_x86_64);
    put_be32(bytes, 12, 3);
    put_be32(bytes, 16, x86_offset);
    put_be32(bytes, 20, static_cast<std::uint32_t>(x86.bytes.size()));
    put_be32(bytes, 24, 12);
    put_be32(bytes, 28, cpu_arm64);
    put_be32(bytes, 32, 0);
    put_be32(bytes, 36, arm_offset);
    put_be32(bytes, 40, static_cast<std::uint32_t>(arm.bytes.size()));
    put_be32(bytes, 44, 12);
    std::copy(x86.bytes.begin(), x86.bytes.end(), bytes.begin() + x86_offset);
    std::copy(arm.bytes.begin(), arm.bytes.end(), bytes.begin() + arm_offset);
    return bytes;
}

std::vector<std::byte> make_fat64(const Fixture& x86)
{
    constexpr std::uint64_t slice_offset = 4096;
    std::vector<std::byte> bytes(slice_offset + x86.bytes.size());
    put_be32(bytes, 0, 0xcafebabf);
    put_be32(bytes, 4, 1);
    put_be32(bytes, 8, cpu_x86_64);
    put_be32(bytes, 12, 3);
    put_be64(bytes, 16, slice_offset);
    put_be64(bytes, 24, x86.bytes.size());
    put_be32(bytes, 32, 12);
    put_be32(bytes, 36, 0);
    std::copy(x86.bytes.begin(), x86.bytes.end(), bytes.begin() + slice_offset);
    return bytes;
}

void expect_error(const std::vector<std::byte>& bytes, ErrorCode code)
{
    const auto result = inspect_bytes(bytes);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, code);
}

Fixture with_export_trie(const std::vector<unsigned char>& trie)
{
    auto fixture = make_thin();
    const auto offset = static_cast<std::uint32_t>(fixture.bytes.size());
    put_u32(fixture.bytes, signature_command_offset, lc_dyld_exports_trie);
    put_u32(fixture.bytes, signature_command_offset + 8, offset);
    put_u32(fixture.bytes, signature_command_offset + 12, static_cast<std::uint32_t>(trie.size()));
    for (const auto byte : trie)
    {
        fixture.bytes.push_back(static_cast<std::byte>(byte));
    }
    return fixture;
}

Fixture with_export_trie(std::initializer_list<unsigned char> trie)
{
    return with_export_trie(std::vector<unsigned char>(trie));
}

TEST(MachOExports, FindsExactSymbolsAndPrefixTerminalsInUniversalSlice)
{
    using logic_compat::macho::ExportKind;
    using logic_compat::macho::lookup_export;
    const auto bytes = make_fat64(with_export_trie({
        0,
        1,
        '_',
        'a',
        0,
        6, // Root.
        2,
        4,
        0x20,
        1,
        'b',
        0,
        13, // Weak _a, with a child.
        3,
        0,
        0x80,
        1,
        0, // Regular _ab at image offset 128.
    }));
    const auto prefix = lookup_export(bytes, "_a");
    ASSERT_TRUE(prefix) << prefix.error().message;
    ASSERT_TRUE(*prefix);
    EXPECT_EQ((*prefix)->kind, ExportKind::regular);
    EXPECT_TRUE((*prefix)->weak_definition);
    EXPECT_EQ((*prefix)->value, 32);

    const auto child = lookup_export(bytes, "_ab");
    ASSERT_TRUE(child) << child.error().message;
    ASSERT_TRUE(*child);
    EXPECT_FALSE((*child)->weak_definition);
    EXPECT_EQ((*child)->value, 128);

    for (const auto absent : {"_ax", "_", "_abc", ""})
    {
        const auto result = lookup_export(bytes, absent);
        ASSERT_TRUE(result) << result.error().message;
        EXPECT_FALSE(*result);
    }

    const auto listed = logic_compat::macho::list_exports(bytes);
    ASSERT_TRUE(listed) << listed.error().message;
    ASSERT_EQ(listed->size(), 2);
    EXPECT_EQ((*listed)[0].name, "_a");
    EXPECT_TRUE((*listed)[0].symbol.weak_definition);
    EXPECT_EQ((*listed)[0].symbol.value, 32);
    EXPECT_EQ((*listed)[1].name, "_ab");
    EXPECT_EQ((*listed)[1].symbol.value, 128);
}

// The shape address-ordered ld64 writes when _ab follows _abcd: the node named
// _ab is not terminal and its last edge, with an empty label, leads to _ab's
// terminal. _abxy, added later still, hangs below that terminal.
TEST(MachOExports, FindsPrefixSymbolBehindEmptyEdgeLabel)
{
    using logic_compat::macho::lookup_export;
    const auto bytes = with_export_trie({
                                            0, 1, '_',  'a', 'b', 0,   7,     // Root.
                                            0, 2, 'c',  'd', 0,   15,  0, 19, // _ab, not terminal.
                                            2, 0, 0x30, 0,                    // _abcd.
                                            2, 4, 0x20, 1,   'x', 'y', 0, 27, // Weak _ab.
                                            2, 0, 0x40, 0,                    // _abxy.
                                        })
                           .bytes;
    const std::vector<std::pair<std::string_view, std::uint64_t>> expected{
        {"_ab", 0x20}, {"_abcd", 0x30}, {"_abxy", 0x40}};
    for (const auto& [name, value] : expected)
    {
        const auto found = lookup_export(bytes, name);
        ASSERT_TRUE(found) << name << ": " << found.error().message;
        ASSERT_TRUE(*found) << name;
        EXPECT_EQ((*found)->value, value) << name;
        EXPECT_EQ((*found)->weak_definition, name == "_ab") << name;
    }
    for (const auto absent : {"_a", "_abc", "_abce", "_abcde", "_abx", "_abxz", "_abxyz", "_abz"})
    {
        const auto result = lookup_export(bytes, absent);
        ASSERT_TRUE(result) << absent << ": " << result.error().message;
        EXPECT_FALSE(*result) << absent;
    }

    const auto listed = logic_compat::macho::list_exports(bytes);
    ASSERT_TRUE(listed) << listed.error().message;
    ASSERT_EQ(listed->size(), expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        EXPECT_EQ((*listed)[index].name, expected[index].first);
        EXPECT_EQ((*listed)[index].symbol.value, expected[index].second);
    }
}

// Apple's sorted writer lays children out before their parents, so nearly every
// child offset points backwards. The bytes after the last node are padding.
TEST(MachOExports, ListsEachExportOnceInNameOrderWithBackwardChildOffsets)
{
    using logic_compat::macho::lookup_export;
    const auto bytes = with_export_trie({
                                            0, 1, '_',  0, 17,          // Root.
                                            3, 0, 0x80, 1, 0,           // _ab.
                                            2, 4, 0x20, 1, 'b', 0,   5, // Weak _a, with a child.
                                            0, 2, 'b',  0, 25,  'a', 0, 10, // _
                                            2, 0, 0x10, 0,                  // _b.
                                            0, 0, 0,
                                        })
                           .bytes;
    const auto listed = logic_compat::macho::list_exports(bytes);
    ASSERT_TRUE(listed) << listed.error().message;
    const std::vector<std::pair<std::string_view, std::uint64_t>> expected{
        {"_a", 0x20}, {"_ab", 0x80}, {"_b", 0x10}};
    ASSERT_EQ(listed->size(), expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        const auto& [name, symbol] = (*listed)[index];
        EXPECT_EQ(name, expected[index].first);
        EXPECT_EQ(symbol.value, expected[index].second);
        const auto found = lookup_export(bytes, name);
        ASSERT_TRUE(found) << name << ": " << found.error().message;
        ASSERT_TRUE(*found) << name;
        EXPECT_EQ((*found)->value, symbol.value) << name;
    }
    const auto empty = logic_compat::macho::list_exports(with_export_trie({}).bytes);
    ASSERT_TRUE(empty) << empty.error().message;
    EXPECT_TRUE(empty->empty());
}

TEST(MachOExports, ReportsReexportsResolverAbsoluteAndThreadLocalMetadata)
{
    using logic_compat::macho::ExportKind;
    using logic_compat::macho::lookup_export;
    const auto absolute = lookup_export(with_export_trie({0, 1, 'x', 0, 5, 11, 2, 0xff, 0xff, 0xff,
                                                          0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 1, 0})
                                            .bytes,
                                        "x");
    ASSERT_TRUE(absolute) << absolute.error().message;
    ASSERT_TRUE(*absolute);
    EXPECT_EQ((*absolute)->kind, ExportKind::absolute);
    EXPECT_EQ((*absolute)->value, UINT64_MAX);

    const auto thread_local_export =
        lookup_export(with_export_trie({0, 1, 'x', 0, 5, 2, 1, 7, 0}).bytes, "x");
    ASSERT_TRUE(thread_local_export) << thread_local_export.error().message;
    ASSERT_TRUE(*thread_local_export);
    EXPECT_EQ((*thread_local_export)->kind, ExportKind::thread_local_symbol);
    EXPECT_EQ((*thread_local_export)->value, 7);

    const auto resolver =
        lookup_export(with_export_trie({0, 1, 'x', 0, 5, 3, 0x10, 7, 9, 0}).bytes, "x");
    ASSERT_TRUE(resolver) << resolver.error().message;
    ASSERT_TRUE(*resolver);
    EXPECT_EQ((*resolver)->value, 7);
    EXPECT_EQ((*resolver)->resolver_offset, 9);

    for (const auto renamed : {false, true})
    {
        const auto fixture = renamed ? with_export_trie({0, 1, 'x', 0, 5, 4, 8, 1, 'y', 0, 0})
                                     : with_export_trie({0, 1, 'x', 0, 5, 3, 8, 1, 0, 0});
        const auto forwarded = lookup_export(fixture.bytes, "x");
        ASSERT_TRUE(forwarded) << forwarded.error().message;
        ASSERT_TRUE(*forwarded);
        EXPECT_EQ((*forwarded)->kind, ExportKind::reexport);
        EXPECT_EQ((*forwarded)->library_ordinal, 1);
        EXPECT_EQ((*forwarded)->imported_name, renamed ? "y" : "x");
    }
}

TEST(MachOExports, RejectsMalformedTrieNodesAndTerminals)
{
    using logic_compat::macho::lookup_export;
    const auto rejects = [](std::initializer_list<unsigned char> trie, std::string_view name)
    {
        const auto bytes = with_export_trie(trie).bytes;
        const auto result = lookup_export(bytes, name);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, ErrorCode::malformed) << result.error().message;
        const auto listed = logic_compat::macho::list_exports(bytes);
        ASSERT_FALSE(listed);
        EXPECT_EQ(listed.error().code, ErrorCode::malformed) << listed.error().message;
    };
    rejects({0x80}, "x");
    rejects({0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 2}, "x");
    rejects({2, 0, 1}, "x"); // Missing child count.
    rejects({0, 1, 'x'}, "x");
    rejects({0, 1, 'x', 0, 5}, "x"); // Child offset equals trie size.
    rejects({0, 1, 'x', 0, 0, 0, 0}, "x");
    rejects({0, 1, 'x', 0, 4, 0, 0}, "x"); // A child points into its own node.
    rejects({0, 1, 'x', 0, 5, 0, 1, 'y', 0, 10, 0, 1, 'z', 0, 5}, "xyz");
    rejects({0, 2, 'x', 0, 8, 'x', 0, 8, 0, 0}, "x");
    rejects({0, 1, 'x', 0, 5, 1, 0, 0}, "x"); // Address cannot read the child count.
    rejects({0, 1, 'x', 0, 5, 2, 0x10, 7, 0}, "x");
    rejects({0, 1, 'x', 0, 5, 3, 8, 2, 0, 0}, "x");
    rejects({0, 1, 'x', 0, 5, 3, 8, 1, 'y', 0}, "x"); // NUL outside terminal.
    rejects({0, 1, 'x', 0, 5, 3, 0, 7, 8, 0}, "x");
    rejects({0, 0xff, 'x', 0, 5, 2, 0, 1, 0}, "x"); // 255 edges declared, one present.
}

TEST(MachOExports, RejectsEmptyEdgeLabelsOutsideTheLd64Shape)
{
    using logic_compat::macho::lookup_export;
    const auto rejects = [](std::initializer_list<unsigned char> trie, std::string_view name)
    {
        const auto bytes = with_export_trie(trie).bytes;
        const auto result = lookup_export(bytes, name);
        ASSERT_FALSE(result) << name;
        EXPECT_EQ(result.error().code, ErrorCode::malformed) << result.error().message;
        EXPECT_EQ(result.error().message, "misplaced empty export edge label");
        const auto listed = logic_compat::macho::list_exports(bytes);
        ASSERT_FALSE(listed) << name;
        EXPECT_EQ(listed.error().code, ErrorCode::malformed) << listed.error().message;
    };
    // An edge after the empty label, which dyld's first-match walk never reaches.
    rejects({0, 1, 'x', 0, 5, 0, 2, 0, 12, 'c', 0, 16, 2, 0, 0x20, 0, 2, 0, 0x30, 0}, "xc");
    // From a terminal node: both nodes would export x.
    rejects({0, 1, 'x', 0, 5, 2, 0, 0x10, 1, 0, 11, 2, 0, 0x20, 0}, "x");
    // To a node without a terminal.
    rejects({0, 1, 'x', 0, 5, 0, 1, 0, 9, 0, 1, 'y', 0, 14, 2, 0, 0x20, 0}, "xy");
    // A chain: the second empty edge leaves a terminal node.
    rejects({0, 1, 'x', 0, 5, 0, 1, 0, 9, 2, 0, 0x10, 1, 0, 15, 2, 0, 0x20, 0}, "x");
    // A two-node loop.
    rejects({0, 1, 'x', 0, 5, 0, 1, 0, 9, 0, 1, 0, 5}, "x");

    const auto self_loop = with_export_trie({0, 1, 'x', 0, 5, 0, 1, 0, 5}).bytes;
    for (const auto name : {"x", "xy"})
    {
        const auto result = lookup_export(self_loop, name);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().message, "cyclic or overlapping export nodes");
    }
    EXPECT_FALSE(logic_compat::macho::list_exports(self_loop));
}

TEST(MachOExports, EndsWalksOfCyclicTriesWithinTheNameLength)
{
    using logic_compat::macho::lookup_export;
    // Root -> 5 -> 10 -> 5, every edge labelled "a".
    const auto loop = with_export_trie({0, 1, 'a', 0, 5, 0, 1, 'a', 0, 10, 0, 1, 'a', 0, 5}).bytes;
    for (const auto length : {std::size_t{3}, std::size_t{4096}})
    {
        const auto result = lookup_export(loop, std::string(length, 'a'));
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, ErrorCode::malformed);
        EXPECT_EQ(result.error().message, "cyclic or overlapping export nodes");
    }
    const auto too_long = lookup_export(loop, std::string(4097, 'a'));
    ASSERT_FALSE(too_long);
    EXPECT_EQ(too_long.error().code, ErrorCode::unsupported_exports);
    // The walk leaves the loop before it closes.
    const auto absent = lookup_export(loop, "ab");
    ASSERT_TRUE(absent) << absent.error().message;
    EXPECT_FALSE(*absent);
    const auto listed = logic_compat::macho::list_exports(loop);
    ASSERT_FALSE(listed);
    EXPECT_EQ(listed.error().message, "cyclic or overlapping export nodes");
}

TEST(MachOExports, BoundsLabelsAndNamesAt4096Bytes)
{
    using logic_compat::macho::list_exports;
    using logic_compat::macho::lookup_export;
    // Root -"aaa..."-> terminal -"b"-> terminal.
    const auto chain = [](std::size_t label_size)
    {
        std::vector<unsigned char> trie{0, 1};
        trie.insert(trie.end(), label_size, 'a');
        const auto first = label_size + 5;
        const auto second = first + 8;
        const auto low = [](std::size_t offset)
        {
            return static_cast<unsigned char>(0x80 | (offset & 0x7f));
        };
        const auto high = [](std::size_t offset)
        {
            return static_cast<unsigned char>(offset >> 7);
        };
        for (const auto byte : {0, int{low(first)}, int{high(first)}, 2, 0, 0x10, 1, int{'b'}, 0,
                                int{low(second)}, int{high(second)}, 2, 0, 0x20, 0})
        {
            trie.push_back(static_cast<unsigned char>(byte));
        }
        return with_export_trie(trie).bytes;
    };
    const std::string longest(4096, 'a');

    const auto within = chain(4095);
    const auto listed = list_exports(within);
    ASSERT_TRUE(listed) << listed.error().message;
    ASSERT_EQ(listed->size(), 2);
    EXPECT_EQ((*listed)[1].name, longest.substr(1) + 'b');
    EXPECT_EQ((*listed)[1].symbol.value, 0x20);

    const auto over = chain(4096);
    const auto found = lookup_export(over, longest);
    ASSERT_TRUE(found) << found.error().message;
    ASSERT_TRUE(*found);
    EXPECT_EQ((*found)->value, 0x10);
    const auto name_too_long = lookup_export(over, longest + 'b');
    ASSERT_FALSE(name_too_long);
    EXPECT_EQ(name_too_long.error().code, ErrorCode::unsupported_exports);
    const auto listing_too_long = list_exports(over);
    ASSERT_FALSE(listing_too_long);
    EXPECT_EQ(listing_too_long.error().code, ErrorCode::unsupported_exports);
    EXPECT_EQ(listing_too_long.error().message, "export name exceeds length limit");

    const auto label_too_long = chain(4097);
    const auto walked = lookup_export(label_too_long, longest);
    ASSERT_FALSE(walked);
    EXPECT_EQ(walked.error().code, ErrorCode::malformed);
    EXPECT_FALSE(list_exports(label_too_long));
}

TEST(MachOExports, ListingRejectsExportsThatLookupCannotReach)
{
    using logic_compat::macho::list_exports;
    using logic_compat::macho::lookup_export;
    const auto rejects = [](std::initializer_list<unsigned char> trie, std::string_view message)
    {
        const auto listed = list_exports(with_export_trie(trie).bytes);
        ASSERT_FALSE(listed) << message;
        EXPECT_EQ(listed.error().code, ErrorCode::malformed);
        EXPECT_EQ(listed.error().message, message);
    };
    // Two edges share one node, which would export it under both names.
    rejects({0, 2, 'x', 0, 8, 'y', 0, 8, 2, 0, 0x20, 0}, "cyclic or overlapping export nodes");
    // Sibling labels "x" and "xy": the name xy is spelled twice.
    rejects({0, 2,   'x', 0,  10, 'x', 'y',  0, 18, 2, 0,    0x10,
             1, 'y', 0,   22, 2,  0,   0x20, 0, 2,  0, 0x30, 0},
            "ambiguous export edges");
    rejects({2, 0, 0x20, 0}, "export with an empty name");
    rejects({0, 1, 0, 4, 2, 0, 0x20, 0}, "export with an empty name");

    // The terminal behind the empty edge repeats its parent's edge "c". Like
    // dyld, lookup takes the parent's; the second xc can never be found.
    const auto shadowed = with_export_trie({
                                               0, 1, 'x',  0, 5,          // Root.
                                               0, 2, 'c',  0, 12,  0, 16, // x, not terminal.
                                               2, 0, 0x30, 0,             // xc.
                                               2, 0, 0x20, 1, 'c', 0, 23, // x.
                                               2, 0, 0x40, 0,             // xc again.
                                           })
                              .bytes;
    const auto found = lookup_export(shadowed, "xc");
    ASSERT_TRUE(found) << found.error().message;
    ASSERT_TRUE(*found);
    EXPECT_EQ((*found)->value, 0x30);
    const auto listed = list_exports(shadowed);
    ASSERT_FALSE(listed);
    EXPECT_EQ(listed.error().message, "ambiguous export edges");
}

TEST(MachOExports, ChargesRetainedRecordsAndBothReexportNames)
{
    using namespace logic_compat::macho;
    const std::string name(32, 'a');
    for (const auto& target : {std::string{}, std::string(48, 'b')})
    {
        std::vector<unsigned char> trie{0, 1};
        trie.insert(trie.end(), name.begin(), name.end());
        trie.insert(trie.end(), {0, static_cast<unsigned char>(name.size() + 4),
                                 static_cast<unsigned char>(3 + target.size()), 8, 1});
        trie.insert(trie.end(), target.begin(), target.end());
        trie.insert(trie.end(), {0, 0});
        const auto bytes = std::as_bytes(std::span(trie));
        const auto listed = detail::list_exports_in_trie(bytes, 1, 0);
        ASSERT_TRUE(listed) << listed.error().message;
        ASSERT_EQ(listed->size(), 1u);
        const auto& entry = listed->front();
        EXPECT_EQ(entry.name, name);
        EXPECT_EQ(entry.symbol.imported_name, target.empty() ? name : target);
        const auto budget = sizeof(NamedExport) + entry.name.capacity() + 1 +
                            entry.symbol.imported_name.capacity() + 1;
        EXPECT_TRUE(detail::list_exports_in_trie(bytes, 1, 0, budget));
        const auto over = detail::list_exports_in_trie(bytes, 1, 0, budget - 1);
        ASSERT_FALSE(over);
        EXPECT_EQ(over.error().code, ErrorCode::unsupported_exports);
        EXPECT_EQ(over.error().offset, name.size() + 4);
    }
}

TEST(MachOExports, ChargesSimultaneouslyLiveRecordBuffersDuringGrowth)
{
    using namespace logic_compat::macho;
    const std::vector<unsigned char> trie{0, 2, 'a', 0, 8, 'b', 0, 12, 2, 0, 1, 0, 2, 0, 2, 0};
    const auto bytes = std::as_bytes(std::span(trie));
    const auto listed = detail::list_exports_in_trie(bytes, 0, 0);
    ASSERT_TRUE(listed) << listed.error().message;
    ASSERT_EQ(listed->size(), 2u);
    usize budget = 3 * sizeof(NamedExport); // One old slot plus two new slots.
    for (const auto& [name, symbol] : *listed)
    {
        budget += name.capacity() + 1 + symbol.imported_name.capacity() + 1;
    }
    EXPECT_TRUE(detail::list_exports_in_trie(bytes, 0, 0, budget));
    const auto over = detail::list_exports_in_trie(bytes, 0, 0, budget - 1);
    ASSERT_FALSE(over);
    EXPECT_EQ(over.error().code, ErrorCode::unsupported_exports);
    EXPECT_EQ(over.error().offset, 12u);
}

void append_uleb(std::vector<unsigned char>& bytes, usize value)
{
    while (value >= 0x80)
    {
        bytes.push_back(static_cast<unsigned char>((value & 0x7f) | 0x80));
        value >>= 7;
    }
    bytes.push_back(static_cast<unsigned char>(value));
}

TEST(MachOExports, ListingAgreesWithLookupsWithinTheirIndependentWalkBudget)
{
    using namespace logic_compat::macho;
    // Each 'a' follows another wide node. Its disjoint siblings cost lookup
    // nearly a MiB of label bytes per step, but add no exports to the list.
    constexpr unsigned fanout = 240;
    std::vector<unsigned char> trie(8);
    auto child = trie.size();
    trie.insert(trie.end(), {2, 0, 1, 0});
    for (unsigned level = 0; level < 5; ++level)
    {
        const auto leaves = trie.size();
        trie.resize(leaves + 2 * fanout);
        const auto parent = trie.size();
        trie.insert(trie.end(), {2, 0, 1, fanout + 1, 'a', 0});
        append_uleb(trie, child);
        for (unsigned i = 0; i < fanout; ++i)
        {
            trie.insert(trie.end(), {'z', static_cast<unsigned char>(i + 1)});
            trie.insert(trie.end(), 3998, 'x');
            trie.push_back(0);
            append_uleb(trie, leaves + 2 * i);
        }
        child = parent;
    }
    std::vector<unsigned char> root{0, 1, 'a', 0};
    append_uleb(root, child);
    ASSERT_LE(root.size(), 8u);
    std::ranges::copy(root, trie.begin());

    const auto image = with_export_trie(trie).bytes;
    const auto listed = list_exports(image);
    ASSERT_TRUE(listed) << listed.error().message;
    ASSERT_EQ(listed->size(), 6u);
    const auto within = lookup_export(image, "aaaa");
    ASSERT_TRUE(within) << within.error().message;
    ASSERT_TRUE(*within);
    const auto over = lookup_export(image, "aaaaa");
    ASSERT_FALSE(over);
    EXPECT_EQ(over.error().code, ErrorCode::unsupported_exports);
    EXPECT_EQ(over.error().message, "export lookup exceeds traversal limit");

    std::vector<std::uint8_t> input{5, 'a', 'a', 'a', 'a', 'a'};
    input.insert(input.end(), trie.begin(), trie.end());
    EXPECT_EQ(LLVMFuzzerTestOneInput(input.data(), input.size()), 0);
}

TEST(MachOInspector, ParsesThinX86_64HeaderCommandsSegmentsSectionsAndSymbols)
{
    const auto fixture = make_thin();
    const auto result = inspect_bytes(fixture.bytes, {.collect_symbols = true});
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(result->container_kind, "thin Mach-O");
    EXPECT_EQ(result->architecture.name, "x86_64");
    EXPECT_EQ(result->file_type, "executable");
    EXPECT_EQ(result->slice_offset, 0);
    EXPECT_EQ(result->load_command_count, 5);
    ASSERT_EQ(result->segments.size(), 1);
    EXPECT_EQ(result->segments[0].name, "__TEXT");
    ASSERT_EQ(result->segments[0].sections.size(), 1);
    EXPECT_EQ(result->segments[0].sections[0].name, "__text");
    ASSERT_EQ(result->dynamic_libraries.size(), 1);
    EXPECT_EQ(result->dynamic_libraries[0].path, "/usr/lib/libSystem.B.dylib");
    EXPECT_EQ(result->dynamic_libraries[0].kind, "load");
    EXPECT_EQ(result->dynamic_libraries[0].timestamp, 1);
    EXPECT_EQ(result->dynamic_libraries[0].current_version, 0x10000);
    EXPECT_EQ(result->dynamic_libraries[0].compatibility_version, 0x10000);
    EXPECT_FALSE(result->uuid);
    EXPECT_TRUE(result->run_paths.empty());
    ASSERT_EQ(result->build_versions.size(), 1);
    EXPECT_EQ(result->build_versions[0].minimum_os, 0x000d0000);
    EXPECT_EQ(result->symbol_count, 2);
    ASSERT_EQ(result->symbols.size(), 2);
    EXPECT_EQ(result->symbols[0].name, "_main");
    EXPECT_EQ(result->symbols[1].name, "_undefined");
    EXPECT_TRUE(result->has_code_signature);
    EXPECT_EQ(result->code_signature.file_offset, fixture.signature_offset);
    EXPECT_EQ(result->code_signature.size, 12);
}

TEST(MachOInspector, InspectsUniversal32And64BitFatContainers)
{
    const auto x86 = make_thin();
    const auto arm = make_thin(cpu_arm64, 0);
    const auto fat = make_fat32(x86, arm);
    const auto result = inspect_bytes(fat);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(result->container_kind, "universal Mach-O");
    EXPECT_EQ(result->architecture.name, "x86_64");
    EXPECT_EQ(result->slice_offset, 4096);
    ASSERT_EQ(result->slices.size(), 2);
    EXPECT_EQ(result->slices[1].architecture.name, "arm64");

    const auto fat64 = make_fat64(x86);
    const auto result64 = inspect_bytes(fat64);
    ASSERT_TRUE(result64) << result64.error().message;
    EXPECT_EQ(result64->container_kind, "64-bit universal Mach-O");
    EXPECT_EQ(result64->slice_offset, 4096);
}

TEST(MachOInspector, ReportsSymbolCollectionLimit)
{
    const auto fixture = make_thin();
    const auto result =
        inspect_bytes(fixture.bytes, {.collect_symbols = true, .maximum_symbols = 1});
    ASSERT_TRUE(result);
    EXPECT_EQ(result->symbol_count, 2);
    ASSERT_EQ(result->symbols.size(), 1);
    EXPECT_TRUE(result->symbols_truncated);
}

TEST(MachOInspector, AllowsZeroFillSectionsWithoutFileBacking)
{
    auto fixture = make_thin();
    const auto section_offset = segment_command_offset + 72;
    put_u32(fixture.bytes, section_offset + 48, 0xffffffff);
    put_u32(fixture.bytes, section_offset + 64, section_zero_fill);
    const auto result = inspect_bytes(fixture.bytes);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_FALSE(result->segments[0].sections[0].has_file_contents);
}

TEST(MachOInspector, RejectsTruncatedAndNonMachOInputs)
{
    auto fixture = make_thin();
    fixture.bytes.resize(31);
    expect_error(fixture.bytes, ErrorCode::malformed);
    expect_error({}, ErrorCode::not_mach_o);
    std::vector<std::byte> text(128, std::byte{'A'});
    expect_error(text, ErrorCode::not_mach_o);

    fixture = make_thin();
    fixture.bytes.resize(27);
    put_u32(fixture.bytes, 0, 0xfeedface);
    expect_error(fixture.bytes, ErrorCode::malformed);
}

TEST(MachOInspector, RejectsUnsupportedByteOrderAndArchitecture)
{
    std::vector<std::byte> swapped{std::byte{0xfe}, std::byte{0xed}, std::byte{0xfa},
                                   std::byte{0xcf}};
    expect_error(swapped, ErrorCode::unsupported_byte_order);
    auto arm = make_thin(cpu_arm64, 0);
    expect_error(arm.bytes, ErrorCode::unsupported_architecture);
}

TEST(MachOInspector, RejectsMalformedLoadCommandSizesAndCounts)
{
    auto fixture = make_thin();
    put_u32(fixture.bytes, dylib_command_offset + 4, 0);
    expect_error(fixture.bytes, ErrorCode::malformed);

    fixture = make_thin();
    put_u32(fixture.bytes, dylib_command_offset + 4, 25);
    expect_error(fixture.bytes, ErrorCode::malformed);

    fixture = make_thin();
    put_u32(fixture.bytes, 16, 1000);
    expect_error(fixture.bytes, ErrorCode::malformed);

    fixture = make_thin();
    put_u32(fixture.bytes, 20, 8);
    expect_error(fixture.bytes, ErrorCode::malformed);
}

TEST(MachOInspector, ReportsUnknownRequiredLoadCommandsWithoutExecutingThem)
{
    auto fixture = make_thin();
    put_u32(fixture.bytes, segment_command_offset, 0x80001234);
    const auto result = inspect_bytes(fixture.bytes);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_TRUE(result->segments.empty());
    ASSERT_EQ(result->unknown_required_commands.size(), 1);
    EXPECT_EQ(result->unknown_required_commands[0], 0x80001234);
}

TEST(MachOInspector, ParsesMainEntryPointCommand)
{
    auto fixture = make_thin();
    put_u32(fixture.bytes, segment_command_offset, 0x80000028);
    put_u64(fixture.bytes, segment_command_offset + 8, 0x120);
    put_u64(fixture.bytes, segment_command_offset + 16, 0x8000);
    const auto result = inspect_bytes(fixture.bytes);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_TRUE(result->has_main_entry_point);
    EXPECT_EQ(result->main_entry_point, 0x120);
    EXPECT_EQ(result->main_stack_size, 0x8000);

    put_u32(fixture.bytes, dylib_command_offset, 0x80000028);
    const auto duplicate = inspect_bytes(fixture.bytes);
    ASSERT_FALSE(duplicate);
    EXPECT_EQ(duplicate.error().code, ErrorCode::malformed);
    EXPECT_EQ(duplicate.error().offset, dylib_command_offset);
}

TEST(MachOInspector, RejectsInvalidSegmentAndSectionExtents)
{
    auto fixture = make_thin();
    put_u64(fixture.bytes, segment_command_offset + 48, fixture.bytes.size() + 1);
    expect_error(fixture.bytes, ErrorCode::malformed);

    fixture = make_thin();
    const auto section_offset = segment_command_offset + 72;
    put_u64(fixture.bytes, section_offset + 40, fixture.bytes.size() + 1);
    expect_error(fixture.bytes, ErrorCode::malformed);

    fixture = make_thin();
    put_u32(fixture.bytes, segment_command_offset + 64, 100);
    expect_error(fixture.bytes, ErrorCode::malformed);
}

TEST(MachOInspector, RejectsMalformedDynamicLibraryStrings)
{
    auto fixture = make_thin();
    put_u32(fixture.bytes, dylib_command_offset + 8, 0xffffffff);
    expect_error(fixture.bytes, ErrorCode::malformed);

    fixture = make_thin();
    put_u32(fixture.bytes, dylib_command_offset + 8, dylib_command_size - 1);
    fixture.bytes[dylib_command_offset + dylib_command_size - 1] = std::byte{'x'};
    expect_error(fixture.bytes, ErrorCode::malformed);
}

TEST(MachOInspector, ReportsUuidAndRunPaths)
{
    auto fixture = make_thin();
    put_u32(fixture.bytes, segment_command_offset, lc_uuid);
    for (unsigned index = 0; index < 16; ++index)
    {
        fixture.bytes[segment_command_offset + 8 + index] = static_cast<std::byte>(index);
    }
    put_u32(fixture.bytes, dylib_command_offset, lc_rpath);
    put_u32(fixture.bytes, dylib_command_offset + 8, 24);
    constexpr std::string_view run_path = "@loader_path/../lib";
    put_text(fixture.bytes, dylib_command_offset + 24, run_path);
    fixture.bytes[dylib_command_offset + 24 + run_path.size()] = std::byte{0};
    put_u32(fixture.bytes, build_version_command_offset, lc_rpath);
    put_u32(fixture.bytes, build_version_command_offset + 8, 12);
    put_text(fixture.bytes, build_version_command_offset + 12, "/opt/lib");

    const auto result = inspect_bytes(fixture.bytes);
    ASSERT_TRUE(result) << result.error().message;
    ASSERT_TRUE(result->uuid);
    for (unsigned index = 0; index < 16; ++index)
    {
        EXPECT_EQ((*result->uuid)[index], static_cast<std::byte>(index));
    }
    EXPECT_EQ(result->run_paths, (std::vector<std::string>{"@loader_path/../lib", "/opt/lib"}));
    EXPECT_TRUE(result->unknown_required_commands.empty());
}

TEST(MachOInspector, RejectsInvalidRunPathOffsetsAndTermination)
{
    auto fixture = make_thin();
    put_u32(fixture.bytes, dylib_command_offset, lc_rpath);
    for (const auto offset : {8U, static_cast<unsigned>(dylib_command_size)})
    {
        put_u32(fixture.bytes, dylib_command_offset + 8, offset);
        expect_error(fixture.bytes, ErrorCode::malformed);
    }

    put_u32(fixture.bytes, dylib_command_offset + 8, dylib_command_size - 1);
    fixture.bytes[dylib_command_offset + dylib_command_size - 1] = std::byte{'x'};
    expect_error(fixture.bytes, ErrorCode::malformed);
}

TEST(MachOInspector, ReportsAndValidatesDynamicLinkerPath)
{
    auto fixture = make_thin();
    put_u32(fixture.bytes, dylib_command_offset, lc_load_dylinker);
    put_u32(fixture.bytes, dylib_command_offset + 8, 24);
    constexpr std::string_view linker = "/usr/lib/dyld";
    put_text(fixture.bytes, dylib_command_offset + 24, linker);
    fixture.bytes[dylib_command_offset + 24 + linker.size()] = std::byte{0};

    const auto result = inspect_bytes(fixture.bytes);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(result->dynamic_linker, std::string(linker));
    EXPECT_TRUE(result->dynamic_libraries.empty());

    put_u32(fixture.bytes, dylib_command_offset + 8, 8);
    expect_error(fixture.bytes, ErrorCode::malformed);
}

TEST(MachOInspector, ValidatesAndReportsDyldLinkEditExtents)
{
    auto fixture = make_thin();
    put_u32(fixture.bytes, signature_command_offset, lc_dyld_chained_fixups);
    put_u32(fixture.bytes, build_version_command_offset, lc_dyld_exports_trie);
    put_u32(fixture.bytes, build_version_command_offset + 8, fixture.string_offset);
    put_u32(fixture.bytes, build_version_command_offset + 12, fixture_symbol_names.size());

    const auto result = inspect_bytes(fixture.bytes);
    ASSERT_TRUE(result) << result.error().message;
    ASSERT_TRUE(result->chained_fixups);
    EXPECT_EQ(result->chained_fixups->file_offset, fixture.signature_offset);
    EXPECT_EQ(result->chained_fixups->size, 12);
    ASSERT_TRUE(result->exports_trie);
    EXPECT_EQ(result->exports_trie->file_offset, fixture.string_offset);
    EXPECT_EQ(result->exports_trie->size, fixture_symbol_names.size());
    EXPECT_TRUE(result->unknown_required_commands.empty());

    put_u32(fixture.bytes, signature_command_offset + 12, 13);
    expect_error(fixture.bytes, ErrorCode::malformed);

    put_u32(fixture.bytes, signature_command_offset + 12, 12);
    put_u32(fixture.bytes, signature_command_offset, lc_dyld_exports_trie);
    expect_error(fixture.bytes, ErrorCode::malformed);
}

TEST(MachOInspector, RejectsInvalidSymbolAndCodeSignatureTables)
{
    auto fixture = make_thin();
    fixture.bytes[fixture.string_offset + fixture_symbol_names.size() - 1] = std::byte{'x'};
    expect_error(fixture.bytes, ErrorCode::malformed);
    const auto truncated_collection =
        inspect_bytes(fixture.bytes, {.collect_symbols = true, .maximum_symbols = 1});
    ASSERT_FALSE(truncated_collection);
    EXPECT_EQ(truncated_collection.error().code, ErrorCode::malformed);

    fixture = make_thin();
    put_u32(fixture.bytes, symtab_command_offset + 8, 0xffffffff);
    expect_error(fixture.bytes, ErrorCode::malformed);

    fixture = make_thin();
    put_u32(fixture.bytes, fixture.symbol_offset, 0xffffffff);
    expect_error(fixture.bytes, ErrorCode::malformed);

    fixture = make_thin();
    put_u32(fixture.bytes, signature_command_offset + 8, 0xffffffff);
    expect_error(fixture.bytes, ErrorCode::malformed);
}

TEST(MachOInspector, RejectsInvalidUniversalTablesSlicesAndArchitectures)
{
    const auto x86 = make_thin();
    const auto arm = make_thin(cpu_arm64, 0);
    auto fat = make_fat32(x86, arm);
    put_be32(fat, 4, 0xffffffff);
    expect_error(fat, ErrorCode::malformed);

    fat = make_fat32(x86, arm);
    put_be32(fat, 36, 4096);
    expect_error(fat, ErrorCode::malformed);

    fat = make_fat32(x86, arm);
    put_be32(fat, 24, 13);
    expect_error(fat, ErrorCode::malformed);

    fat = make_fat32(x86, arm);
    put_be32(fat, 16, 4097);
    expect_error(fat, ErrorCode::malformed);

    fat = make_fat32(x86, arm);
    constexpr std::uint32_t overlapping_arm_offset = 4100;
    put_be32(fat, 36, overlapping_arm_offset);
    put_be32(fat, 44, 2);
    std::copy(arm.bytes.begin(), arm.bytes.end(), fat.begin() + overlapping_arm_offset);
    expect_error(fat, ErrorCode::malformed);

    std::vector<std::byte> arm_only(8 + 20 + arm.bytes.size());
    put_be32(arm_only, 0, 0xcafebabe);
    put_be32(arm_only, 4, 1);
    put_be32(arm_only, 8, cpu_arm64);
    put_be32(arm_only, 12, 0);
    put_be32(arm_only, 16, 28);
    put_be32(arm_only, 20, static_cast<std::uint32_t>(arm.bytes.size()));
    put_be32(arm_only, 24, 2);
    std::copy(arm.bytes.begin(), arm.bytes.end(), arm_only.begin() + 28);
    expect_error(arm_only, ErrorCode::unsupported_architecture);
}

TEST(MachOInspector, RejectsDuplicateArchitecturesThatDifferOnlyInCapabilities)
{
    constexpr u32 subtype_with_capability = 0x80000003;
    auto fat = make_fat32(make_thin(), make_thin(cpu_x86_64, subtype_with_capability));
    put_be32(fat, 28, cpu_x86_64);
    put_be32(fat, 32, subtype_with_capability);
    const auto result = inspect_bytes(fat);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::malformed);
    EXPECT_EQ(result.error().message, "universal file contains duplicate architectures");
    EXPECT_EQ(result.error().offset, 4U);
}

TEST(MachOInspector, OpensFilesAndReportsIoErrors)
{
    const auto fixture = make_thin();
    const auto path = std::filesystem::temp_directory_path() /
                      ("logic-compat-" + std::to_string(getpid()) + ".macho");
    {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(fixture.bytes.data()),
                     static_cast<std::streamsize>(fixture.bytes.size()));
    }
    const auto result = logic_compat::macho::inspect_file(path);
    std::filesystem::remove(path);
    ASSERT_TRUE(result) << result.error().message;

    const auto missing = logic_compat::macho::inspect_file(path);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::io);
}

TEST(MachOInspector, SnapshotKeepsHeaderAndReportsAfterSourceReplacement)
{
    using namespace logic_compat::macho;
    struct TestDirectory
    {
        std::filesystem::path path;
        ~TestDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
            EXPECT_FALSE(error) << error.message();
        }
    };
    auto pattern = (std::filesystem::temp_directory_path() / "maccompat-snapshot-XXXXXX").string();
    const auto* directory = mkdtemp(pattern.data());
    ASSERT_NE(directory, nullptr);
    const TestDirectory scratch{directory};
    const auto path = scratch.path / "image";
    const auto image = make_fat64(with_export_trie({0, 1, 'x', 0, 5, 2, 0, 3, 0}));
    {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(image.data()), image.size());
        ASSERT_TRUE(output);
    }
    const auto limited = InspectionSnapshot::read(path, {.maximum_file_bytes = image.size() - 1});
    ASSERT_FALSE(limited);
    EXPECT_EQ(limited.error().code, ErrorCode::io);
    auto result = InspectionSnapshot::read(
        path, {.collect_symbols = true, .maximum_file_bytes = image.size()});
    ASSERT_TRUE(std::filesystem::remove(path));
    {
        std::ofstream replacement(path);
        replacement << "replacement";
        replacement.close();
        ASSERT_TRUE(replacement);
    }
    ASSERT_TRUE(result) << result.error().message;
    const auto snapshot = std::move(*result);
    EXPECT_FALSE(result->has_source());
    ASSERT_TRUE(snapshot.has_source());
    EXPECT_EQ(snapshot.header().slice_offset, 4096u);
    EXPECT_EQ(snapshot.header().symbols.size(), 2u);
    const auto listed = snapshot.exports();
    const auto fixups = snapshot.fixups();
    ASSERT_TRUE(listed) << listed.error().message;
    ASSERT_EQ(listed->size(), 1u);
    EXPECT_EQ(listed->front().name, "x");
    EXPECT_EQ(listed->front().symbol.value, 3u);
    ASSERT_FALSE(fixups);
    EXPECT_EQ(fixups.error().code, ErrorCode::unsupported_fixups);
    EXPECT_EQ(fixups.error().offset, 4096u);
}

TEST(PlatformDetection, ReportsCurrentBuildHost)
{
    EXPECT_EQ(logic_compat::host_os_name(), "Linux");
    EXPECT_EQ(logic_compat::host_architecture_name(), "x86_64");
}

} // namespace
