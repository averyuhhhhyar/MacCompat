// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/binding.hpp>

#include <cstdlib>
#include <fstream>
#include <string_view>
#include <system_error>
#include <vector>

#include <gtest/gtest.h>

namespace
{

namespace fs = std::filesystem;
using logic_compat::macho::discover_dependencies;
using logic_compat::macho::ErrorCode;

constexpr std::uint32_t load = 0x0c;
constexpr std::uint32_t install_id = 0x0d;
constexpr std::uint32_t weak_load = 0x80000018;
constexpr std::uint32_t run_path = 0x8000001c;
constexpr std::uint32_t reexport = 0x8000001f;
constexpr std::uint32_t upward_load = 0x80000023;

struct PathCommand
{
    std::uint32_t kind;
    std::string_view path;
};

void put_u32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value)
{
    for (unsigned index = 0; index < 4; ++index)
    {
        bytes[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xff);
    }
}

void write_image(const fs::path& path, const std::vector<PathCommand>& commands,
                 bool executable = false)
{
    constexpr std::size_t header_size = 32;
    std::vector<std::byte> bytes(header_size);
    put_u32(bytes, 0, 0xfeedfacf);
    put_u32(bytes, 4, 0x01000007);
    put_u32(bytes, 8, 3);
    put_u32(bytes, 12, executable ? 2 : 6);
    put_u32(bytes, 16, static_cast<std::uint32_t>(commands.size()));
    for (const auto& command : commands)
    {
        const auto offset = bytes.size();
        const std::size_t path_offset = command.kind == run_path ? 12 : 24;
        const auto size = (path_offset + command.path.size() + 8) & ~std::size_t{7};
        bytes.resize(offset + size);
        put_u32(bytes, offset, command.kind);
        put_u32(bytes, offset + 4, static_cast<std::uint32_t>(size));
        put_u32(bytes, offset + 8, static_cast<std::uint32_t>(path_offset));
        for (std::size_t index = 0; index < command.path.size(); ++index)
        {
            bytes[offset + path_offset + index] = static_cast<std::byte>(command.path[index]);
        }
    }
    put_u32(bytes, 20, static_cast<std::uint32_t>(bytes.size() - header_size));
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    ASSERT_TRUE(stream);
}

class MachODependencies : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        auto pattern = (fs::temp_directory_path() / "maccompat-deps-XXXXXX").string();
        const auto* result = mkdtemp(pattern.data());
        ASSERT_NE(result, nullptr);
        scratch_ = fs::canonical(result);
        root_ = scratch_ / "bundle";
        fs::create_directories(root_ / "sub");
        fs::create_directory(root_ / "lib");
    }

    void TearDown() override
    {
        if (!scratch_.empty())
        {
            std::error_code status;
            fs::remove_all(scratch_, status);
            EXPECT_FALSE(status);
        }
    }

    fs::path scratch_;
    fs::path root_;
};

TEST_F(MachODependencies, DiscoversTransitiveRunPathsAndReusesCanonicalImages)
{
    const auto entry = root_ / "entry";
    const auto middle = root_ / "sub/middle";
    const auto leaf = root_ / "lib/leaf";
    write_image(entry, {{run_path, "@loader_path/lib"},
                        {load, "@loader_path/sub/middle"},
                        {weak_load, "@loader_path/alias"}});
    write_image(middle, {{run_path, "@loader_path/missing"}, {load, "@rpath/leaf"}});
    write_image(leaf, {});
    fs::create_symlink(leaf, root_ / "alias");

    const auto graph = discover_dependencies(entry, root_);
    ASSERT_TRUE(graph) << graph.error().message;
    ASSERT_EQ(graph->images.size(), 3);
    EXPECT_EQ(graph->images[0].path, entry);
    EXPECT_EQ(graph->images[1].path, middle);
    EXPECT_EQ(graph->images[2].path, leaf);
    ASSERT_EQ(graph->images[0].dependencies.size(), 2);
    EXPECT_EQ(graph->images[0].dependencies[0].image_index, 1);
    EXPECT_EQ(graph->images[0].dependencies[0].load_path, "@loader_path/sub/middle");
    EXPECT_EQ(graph->images[0].dependencies[1].image_index, 2);
    EXPECT_TRUE(graph->images[0].dependencies[1].weak);
    ASSERT_EQ(graph->images[1].dependencies.size(), 1);
    EXPECT_EQ(graph->images[1].dependencies[0].image_index, 2);
    EXPECT_EQ(graph->images[1].dependencies[0].load_path, "@rpath/leaf");
    EXPECT_TRUE(graph->images[2].dependencies.empty());
}

TEST_F(MachODependencies, PrioritizesRequestersOwnRunPaths)
{
    const auto entry = root_ / "entry";
    write_image(entry, {{run_path, "@loader_path/lib"}, {load, "@loader_path/sub/middle"}});
    write_image(root_ / "sub/middle", {{run_path, "@loader_path"}, {load, "@rpath/leaf"}});
    write_image(root_ / "sub/leaf", {});
    write_image(root_ / "lib/leaf", {});
    const auto graph = discover_dependencies(entry, root_);
    ASSERT_TRUE(graph) << graph.error().message;
    ASSERT_EQ(graph->images.size(), 3);
    EXPECT_EQ(graph->images[2].path, root_ / "sub/leaf");
}

TEST_F(MachODependencies, KeepsReexportFlagOnItsOwnOrdinalWhenImagesAreReused)
{
    const auto entry = root_ / "entry";
    write_image(entry, {{weak_load, "@loader_path/absent"},
                        {reexport, "@loader_path/leaf"},
                        {load, "@loader_path/leaf"}});
    write_image(root_ / "leaf", {});

    const auto graph = discover_dependencies(entry, root_);
    ASSERT_TRUE(graph) << graph.error().message;
    ASSERT_EQ(graph->images.size(), 2U);
    const auto& edges = graph->images[0].dependencies;
    ASSERT_EQ(edges.size(), 3U);
    EXPECT_FALSE(edges[0].image_index);
    EXPECT_FALSE(edges[0].reexport);
    EXPECT_EQ(edges[1].image_index, 1U);
    EXPECT_TRUE(edges[1].reexport);
    EXPECT_FALSE(edges[1].weak);
    EXPECT_EQ(edges[2].image_index, 1U);
    EXPECT_FALSE(edges[2].reexport);
}

TEST_F(MachODependencies, RequiresReexportProviderAndRejectsUpwardLoads)
{
    const auto entry = root_ / "entry";
    write_image(entry, {{reexport, "@loader_path/leaf"}});
    const auto missing = discover_dependencies(entry, root_);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::missing_dependency);

    write_image(root_ / "leaf", {});
    write_image(entry, {{upward_load, "@loader_path/leaf"}});
    const auto upward = discover_dependencies(entry, root_);
    ASSERT_FALSE(upward);
    EXPECT_EQ(upward.error().code, ErrorCode::unsupported_dependency);
}

TEST_F(MachODependencies, RootedAbsoluteNamesDoNotFallBackOrFollowEscapingSymlinks)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::bind_graph;
    const auto entry = root_ / "entry";
    const auto external = scratch_ / "external";
    const auto install_name = external.string();
    write_image(external, {});
    write_image(entry, {{load, install_name}});

    const auto missing = bind_graph(entry, root_, AbsoluteInstallNames::under_allowed_root);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::missing_dependency);

    const auto redirected = root_ / external.relative_path();
    fs::create_directories(redirected.parent_path());
    fs::create_symlink(external, redirected);
    const auto escape = bind_graph(entry, root_, AbsoluteInstallNames::under_allowed_root);
    ASSERT_FALSE(escape);
    EXPECT_EQ(escape.error().code, ErrorCode::unsupported_dependency);
}

TEST_F(MachODependencies, DiagnosesMissingTransitiveDependencyAndCycle)
{
    const auto entry = root_ / "entry";
    const auto middle = root_ / "sub/middle";
    write_image(entry, {{run_path, "@loader_path/lib"}, {load, "@loader_path/sub/middle"}});
    write_image(middle, {{load, "@rpath/missing"}});
    const auto missing = discover_dependencies(entry, root_);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::missing_dependency);
    EXPECT_NE(missing.error().message.find(middle.string()), std::string::npos);
    EXPECT_NE(missing.error().message.find("@rpath/missing"), std::string::npos);

    fs::create_symlink(entry, root_ / "lib/alias");
    write_image(middle, {{load, "@rpath/alias"}});
    const auto cycle = discover_dependencies(entry, root_);
    ASSERT_FALSE(cycle);
    EXPECT_EQ(cycle.error().code, ErrorCode::dependency_cycle);
}

TEST_F(MachODependencies, RejectsAnExecutableUsedAsTheUmbrellaInALoadCycle)
{
    write_image(root_ / "entry", {{reexport, "@loader_path/overlay"}}, true);
    write_image(root_ / "overlay", {{load, "@loader_path/entry"}});
    const auto graph = discover_dependencies(root_ / "entry", root_);
    ASSERT_FALSE(graph);
    EXPECT_EQ(graph.error().code, ErrorCode::dependency_cycle);
}

TEST_F(MachODependencies, MissingWeakProviderKeepsItsOrdinalWithoutAddingAnImage)
{
    const auto entry = root_ / "entry";
    const auto optional = root_ / "lib/optional";
    write_image(entry, {{run_path, "@loader_path/lib"},
                        {weak_load, "@rpath/optional"},
                        {load, "@rpath/required"}});
    write_image(root_ / "lib/required", {});
    const auto graph = discover_dependencies(entry, root_);
    ASSERT_TRUE(graph) << graph.error().message;
    ASSERT_EQ(graph->images.size(), 2);
    const auto& edges = graph->images[0].dependencies;
    ASSERT_EQ(edges.size(), 2);
    EXPECT_EQ(edges[0].load_path, "@rpath/optional");
    EXPECT_TRUE(edges[0].weak);
    EXPECT_FALSE(edges[0].image_index);
    EXPECT_EQ(edges[1].image_index, 1);

    std::ofstream(optional) << "not a Mach-O file";
    const auto malformed = discover_dependencies(entry, root_);
    ASSERT_FALSE(malformed);
    EXPECT_NE(malformed.error().code, ErrorCode::missing_dependency);
    EXPECT_NE(malformed.error().message.find(optional.string()), std::string::npos);
}

TEST_F(MachODependencies, ResolvesExecutableRelativeLoadsAndInheritedRunPathsAtTheMainImage)
{
    const auto entry = root_ / "sub/app";
    write_image(entry, {{run_path, "@executable_path"}, {load, "@loader_path/../middle"}}, true);
    write_image(root_ / "middle",
                {{load, "@rpath/first"}, {load, "@executable_path/../lib/second"}});
    write_image(root_ / "sub/first", {});
    write_image(root_ / "lib/second", {});
    const auto graph = discover_dependencies(entry, root_);
    ASSERT_TRUE(graph) << graph.error().message;
    ASSERT_EQ(graph->images.size(), 4U);
    EXPECT_EQ(graph->images[2].path, root_ / "sub/first");
    EXPECT_EQ(graph->images[3].path, root_ / "lib/second");

    write_image(scratch_ / "outside", {});
    write_image(root_ / "middle", {{run_path, "@executable_path/../.."}, {load, "@rpath/outside"}});
    const auto escaped = discover_dependencies(entry, root_);
    ASSERT_FALSE(escaped);
    EXPECT_EQ(escaped.error().code, ErrorCode::unsupported_dependency);
}

TEST_F(MachODependencies, RejectsEscapingSymlinksAndUnsupportedTokens)
{
    const auto entry = root_ / "entry";
    const auto external = scratch_ / "external";
    write_image(external, {});
    fs::create_symlink(external, root_ / "alias");
    write_image(entry, {{weak_load, "@loader_path/alias"}});
    const auto escape = discover_dependencies(entry, root_);
    ASSERT_FALSE(escape);
    EXPECT_EQ(escape.error().code, ErrorCode::unsupported_dependency);

    write_image(entry, {{load, "@executable_path/library"}});
    const auto unsupported = discover_dependencies(entry, root_);
    ASSERT_FALSE(unsupported);
    EXPECT_EQ(unsupported.error().code, ErrorCode::unsupported_dependency);
}

TEST_F(MachODependencies, BoundsDepthAndFileReads)
{
    for (unsigned index = 0; index < 33; ++index)
    {
        const auto name = std::to_string(index);
        const auto next = "@loader_path/" + std::to_string(index + 1);
        write_image(root_ / name, {{load, next}});
    }
    const auto limit = discover_dependencies(root_ / "0", root_);
    ASSERT_FALSE(limit);
    EXPECT_EQ(limit.error().code, ErrorCode::dependency_limit);
    const auto file = logic_compat::macho::inspect_file(root_ / "0", {.maximum_file_bytes = 31});
    ASSERT_FALSE(file);
    EXPECT_EQ(file.error().code, ErrorCode::io);
    EXPECT_NE(file.error().message.find("size limit"), std::string::npos);
}

TEST_F(MachODependencies, BoundsGraphEdgesAcrossImagesAt2048)
{
    const auto entry = root_ / "entry";
    const auto right = root_ / "right";
    write_image(entry, {{load, "@loader_path/left"}, {load, "@loader_path/right"}}, true);
    write_image(root_ / "leaf", {});

    std::vector<PathCommand> left_commands(1024, {load, "@loader_path/leaf"});
    left_commands.push_back({install_id, "/left"});
    write_image(root_ / "left", left_commands);
    std::vector<PathCommand> right_commands(1022, {weak_load, "@loader_path/absent"});
    write_image(right, right_commands);

    const auto graph = discover_dependencies(entry, root_);
    ASSERT_TRUE(graph) << graph.error().message;
    ASSERT_EQ(graph->images.size(), 4U);
    EXPECT_EQ(graph->images[0].dependencies.size(), 2U);
    EXPECT_EQ(graph->images[1].dependencies.size(), 1024U);
    EXPECT_TRUE(graph->images[2].dependencies.empty());
    ASSERT_EQ(graph->images[3].dependencies.size(), 1022U);
    EXPECT_FALSE(graph->images[3].dependencies.back().image_index);

    right_commands.push_back({load, "@loader_path/leaf"});
    write_image(right, right_commands);
    const auto overflow = discover_dependencies(entry, root_);
    ASSERT_FALSE(overflow);
    EXPECT_EQ(overflow.error().code, ErrorCode::dependency_limit);
    EXPECT_EQ(overflow.error().message, right.string() + ": too many dependency edges");
}

TEST_F(MachODependencies, KeepsDependencyLimitPerImageAt1024)
{
    const auto entry = root_ / "entry";
    write_image(root_ / "leaf", {});
    std::vector<PathCommand> commands(1025, {load, "@loader_path/leaf"});
    for (const bool include_id : {false, true})
    {
        if (include_id)
        {
            commands.push_back({install_id, "/entry"});
        }
        write_image(entry, commands);
        const auto overflow = discover_dependencies(entry, root_);
        ASSERT_FALSE(overflow) << include_id;
        EXPECT_EQ(overflow.error().code, ErrorCode::dependency_limit);
    }
}

} // namespace
