// SPDX-License-Identifier: GPL-3.0-or-later
// Loader checks on freshly cross-linked images: a three-image dependency
// graph is bound, its initializer plan and entry point are validated, and the
// planned code is called in order.
#include <logic_compat/macho/binding.hpp>
#include <logic_compat/macho/compact_unwind.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string_view>

#include <gtest/gtest.h>

#if !defined(__linux__) || !defined(__x86_64__)
#error "The Mach-O fixtures run Intel code on an x86_64 Linux host."
#endif

struct MaccompatFixtureProgramVars;

namespace
{

using logic_compat::macho::BoundGraph;
using logic_compat::macho::ErrorCode;

struct FixtureImage
{
    std::size_t index;
    std::string_view filename;
    std::string_view initializer;
    std::string_view sentinel;
};

constexpr std::array fixtures{
    FixtureImage{1, "graph_tail.dylib", "_maccompat_tail_init", "_maccompat_graph_tail"},
    FixtureImage{2, "graph_middle.dylib", "_maccompat_middle_init", "_maccompat_graph_middle"},
    FixtureImage{0, "graph_root.dylib", "_maccompat_root_init", "_maccompat_root_state"},
};

using Sentinels = std::array<const std::byte*, fixtures.size()>;
using Offsets = std::array<std::uint64_t, fixtures.size()>;
using Values = std::array<unsigned, fixtures.size()>;

constexpr Values initial_values{42, 17, 19};
constexpr std::array<Values, fixtures.size()> expected_after{Values{43, 17, 19}, Values{43, 18, 19},
                                                             Values{43, 18, 20}};

std::optional<std::uint64_t> symbol_offset(const logic_compat::macho::Inspection& image,
                                           const logic_compat::macho::MappedImage& mapping,
                                           std::string_view name)
{
    const auto symbol = std::ranges::find(image.symbols, name, &logic_compat::macho::Symbol::name);
    if (symbol == image.symbols.end() || symbol->value < mapping.guest_base() ||
        symbol->value - mapping.guest_base() >= mapping.size())
    {
        return std::nullopt;
    }
    return symbol->value - mapping.guest_base();
}

bool locate_fixture_symbols(const BoundGraph& bound, Sentinels& sentinels, Offsets& offsets,
                            std::string_view root_name = fixtures.back().filename,
                            std::size_t image_count = fixtures.size())
{
    if (bound.mappings().size() != image_count)
    {
        return false;
    }
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        const auto& fixture = fixtures[index];
        const auto& path = bound.graph().images[fixture.index].path;
        const auto expected_name = fixture.index == 0 ? root_name : fixture.filename;
        if (path.filename() != expected_name)
        {
            return false;
        }
        const auto image = logic_compat::macho::inspect_file(path, {.collect_symbols = true});
        if (!image)
        {
            return false;
        }
        const auto& mapping = bound.mappings()[fixture.index];
        const auto sentinel = symbol_offset(*image, mapping, fixture.sentinel);
        const auto initializer = symbol_offset(*image, mapping, fixture.initializer);
        if (!sentinel || !initializer)
        {
            return false;
        }
        sentinels[index] = mapping.host_base() + *sentinel;
        offsets[index] = *initializer;
    }
    return true;
}

Values sentinel_values(const Sentinels& sentinels)
{
    return {std::to_integer<unsigned>(*sentinels[0]), std::to_integer<unsigned>(*sentinels[1]),
            std::to_integer<unsigned>(*sentinels[2])};
}

bool invoke_fixture_plan(const BoundGraph& bound, const Sentinels& sentinels,
                         const Offsets& offsets)
{
    const auto& plan = bound.initializers();
    if (!plan || plan->size() != fixtures.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        if ((*plan)[index].image_index != fixtures[index].index ||
            (*plan)[index].target_offset != offsets[index])
        {
            return false;
        }
    }

    // This uses the Intel Darwin argument shape with synthetic fixture values,
    // without providing or exposing any process globals.
    using Entry =
        void (*)(int, const char**, const char**, const char**, const MaccompatFixtureProgramVars*);
    const char* argv[]{"fixture", nullptr};
    const char* envp[]{"environment", nullptr};
    const char* apple[]{"apple", nullptr};
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        const auto& init = (*plan)[index];
        auto* const target = bound.mappings()[init.image_index].host_base() + init.target_offset;
        reinterpret_cast<Entry>(target)(1, argv, envp, apple, nullptr);
        if (sentinel_values(sentinels) != expected_after[index])
        {
            std::cerr << "unexpected sentinels after " << fixtures[index].filename << '\n';
            return false;
        }
    }
    return true;
}

int run_case(bool invalid)
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / (invalid ? "invalid" : "valid");
    const auto bound = logic_compat::macho::bind_graph(root / fixtures.back().filename, root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_fixture_symbols(*bound, sentinels, offsets) ||
        sentinel_values(sentinels) != initial_values)
    {
        std::cerr << "fixture symbols or initial sentinels did not match\n";
        return EXIT_FAILURE;
    }
    const bool called = invoke_fixture_plan(*bound, sentinels, offsets);
    if (invalid)
    {
        if (called || bound->initializers() ||
            bound->initializers().error().code != ErrorCode::malformed ||
            bound->initializers().error().message.find("initializer target is outside") ==
                std::string::npos ||
            sentinel_values(sentinels) != initial_values)
        {
            return EXIT_FAILURE;
        }
        std::cerr << "invalid plan rejected; sentinels stayed 42,17,19\n";
        return EXIT_SUCCESS;
    }
    if (!called)
    {
        if (!bound->initializers())
        {
            std::cerr << bound->initializers().error().message << '\n';
        }
        return EXIT_FAILURE;
    }
    std::cerr << "tail then middle then root; sentinels reached 43,18,20\n";
    return EXIT_SUCCESS;
}

TEST(MachOInitializerFixtureDeathTest, ExecutesInDependencyOrder)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_case(false)), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "tail then middle then root; sentinels reached 43,18,20");
    std::cout << "Child verified tail then middle then root: 43,18,20\n";
}

TEST(MachOInitializerFixtureDeathTest, RejectsInvalidPlanBeforeCallingAnyInitializer)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_case(true)), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "invalid plan rejected; sentinels stayed 42,17,19");
    std::cout << "Child rejected invalid plan: 42,17,19 unchanged\n";
}

std::optional<int> invoke_fixture_main(const BoundGraph& bound, const Sentinels& sentinels,
                                       const Offsets& offsets)
{
    const auto& entry = bound.main_entry();
    if (!entry || !*entry || (*entry)->stack_size != 0)
    {
        return std::nullopt;
    }
    const auto& mapping = bound.mappings().front();
    const auto image = logic_compat::macho::inspect_file(bound.graph().images.front().path,
                                                         {.collect_symbols = true});
    if (!image ||
        symbol_offset(*image, mapping, "_maccompat_fixture_main") != (*entry)->target_offset ||
        !invoke_fixture_plan(bound, sentinels, offsets))
    {
        return std::nullopt;
    }
    using Entry = int (*)(int, const char**, const char**, const char**);
    const char* argv[]{"fixture", "entry", nullptr};
    const char* envp[]{"environment", nullptr};
    const char* apple[]{"apple", nullptr};
    auto* const target = mapping.host_base() + (*entry)->target_offset;
    return reinterpret_cast<Entry>(target)(2, argv, envp, apple);
}

int run_main_case(bool invalid)
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / (invalid ? "invalid-entry" : "startup");
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_fixture_symbols(*bound, sentinels, offsets, "graph_main") ||
        sentinel_values(sentinels) != initial_values)
    {
        return EXIT_FAILURE;
    }
    const auto result = invoke_fixture_main(*bound, sentinels, offsets);
    if (invalid)
    {
        if (result || bound->main_entry() ||
            bound->main_entry().error().code != ErrorCode::malformed ||
            bound->main_entry().error().message.find("LC_MAIN target is outside") ==
                std::string::npos ||
            !bound->initializers() || bound->initializers()->size() != fixtures.size() ||
            sentinel_values(sentinels) != initial_values)
        {
            return EXIT_FAILURE;
        }
        std::cerr << "invalid LC_MAIN rejected; sentinels stayed 42,17,19\n";
        return EXIT_SUCCESS;
    }
    if (!result || sentinel_values(sentinels) != Values{43, 18, 21})
    {
        if (!bound->main_entry())
        {
            std::cerr << bound->main_entry().error().message << '\n';
        }
        return EXIT_FAILURE;
    }
    std::cerr << "after tail, middle, and root initializers, LC_MAIN returned " << *result << '\n';
    return *result;
}

TEST(MachOInitializerFixtureDeathTest, ReachesExecutableMainAfterInitializers)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_main_case(false)), ::testing::ExitedWithCode(73),
                "after tail, middle, and root initializers, LC_MAIN returned 73");
    std::cout << "Child observed fixture LC_MAIN return status 73 after all initializers\n";
}

TEST(MachOInitializerFixtureDeathTest, RejectsInvalidMainBeforeRunningInitializers)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_main_case(true)), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "invalid LC_MAIN rejected; sentinels stayed 42,17,19");
    std::cout << "Child rejected invalid LC_MAIN: 42,17,19 unchanged\n";
}

TEST(MachOInitializerFixture, FindsCompilerUnwindSectionsForEachMappedDependency)
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    ASSERT_NE(directory, nullptr);
    const auto root = std::filesystem::path(directory) / "valid";
    const auto bound = logic_compat::macho::bind_graph(root / "graph_root.dylib", root);
    ASSERT_TRUE(bound) << bound.error().message;
    Sentinels sentinels{};
    Offsets offsets{};
    ASSERT_TRUE(locate_fixture_symbols(*bound, sentinels, offsets));

    for (std::size_t i = 0; i < fixtures.size(); ++i)
    {
        const auto index = fixtures[i].index;
        SCOPED_TRACE(fixtures[i].filename);
        const auto& mapping = bound->mappings()[index];
        const auto pc = reinterpret_cast<std::uintptr_t>(mapping.host_base() + offsets[i]);
        const auto sections = bound->find_unwind_sections(pc);
        ASSERT_TRUE(sections) << sections.error().message;
        ASSERT_TRUE(*sections);
        EXPECT_EQ((*sections)->image_index, index);
        EXPECT_EQ((*sections)->mach_header, mapping.host_base());
        const auto& image = bound->inspections()[index];
        const auto text =
            std::ranges::find(image.segments, "__TEXT", &logic_compat::macho::Segment::name);
        ASSERT_NE(text, image.segments.end());
        std::ifstream file(bound->graph().images[index].path, std::ios::binary);
        ASSERT_TRUE(file);
        const auto check_bytes = [&](std::string_view name, std::span<const std::byte> bytes)
        {
            const auto section =
                std::ranges::find(text->sections, name, &logic_compat::macho::Section::name);
            ASSERT_NE(section, text->sections.end());
            ASSERT_FALSE(bytes.empty());
            ASSERT_EQ(bytes.size(), section->size);
            EXPECT_EQ(bytes.data(), mapping.host_base() + section->file_offset);
            std::vector<std::byte> disk(bytes.size());
            file.seekg(image.slice_offset + section->file_offset);
            ASSERT_TRUE(file.read(reinterpret_cast<char*>(disk.data()), disk.size()));
            EXPECT_TRUE(std::ranges::equal(bytes, disk));
        };
        check_bytes("__unwind_info", (*sections)->compact_unwind);
        check_bytes("__eh_frame", (*sections)->eh_frame);

        const auto record = logic_compat::macho::find_compact_unwind_record(
            (*sections)->compact_unwind, offsets[i] + 1);
        ASSERT_TRUE(record) << record.error().message;
        ASSERT_TRUE(*record);
        EXPECT_LE((*record)->start_offset, offsets[i]);
        EXPECT_GT((*record)->end_offset, offsets[i] + 1);
        EXPECT_EQ((*record)->encoding, 0x01000000U);

        const auto data =
            bound->find_unwind_sections(reinterpret_cast<std::uintptr_t>(sentinels[i]));
        ASSERT_TRUE(data);
        EXPECT_FALSE(*data);
    }
}

} // namespace
