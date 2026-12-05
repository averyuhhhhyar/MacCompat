// SPDX-License-Identifier: GPL-3.0-or-later
// Runs clang-compiled Objective-C against the Darwin-layout runtime. With
// --stubs DIRECTORY it instead writes the text stubs the fixtures link against.
#include <logic_compat/objc/darwin.hpp>
#include <logic_compat/runtime/launch.hpp>

#include "../support/nib_builder.hpp"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include <gtest/gtest.h>
#include <unistd.h>

namespace
{

using logic_compat::macho::BoundGraph;
using logic_compat::macho::ErrorCode;
using logic_compat::objc::darwin::ClassObject;

std::filesystem::path fixture(const char* variant)
{
    const auto* const directory = std::getenv("LOGIC_OBJC_DARWIN_FIXTURES");
    return std::filesystem::path(directory ? directory : "") / variant / "app";
}

std::expected<BoundGraph, logic_compat::macho::ParseError> bind(const char* variant)
{
    const auto path = fixture(variant);
    return logic_compat::macho::bind_graph(
        path, path.parent_path(), logic_compat::macho::AbsoluteInstallNames::under_provider_root,
        logic_compat::runtime::host_images());
}

// Host view of the pointer-sized words of a section of the main image.
std::span<std::uintptr_t> words(const BoundGraph& bound, std::string_view section_name)
{
    const auto& mapping = bound.mappings().front();
    for (const auto& segment : bound.inspections().front().segments)
    {
        for (const auto& section : segment.sections)
        {
            if (section.name == section_name)
            {
                auto* const first = reinterpret_cast<std::uintptr_t*>(
                    mapping.host_base() + (section.address - mapping.guest_base()));
                return {first, section.size / sizeof(std::uintptr_t)};
            }
        }
    }
    return {};
}

ClassObject* class_named(const BoundGraph& bound, std::string_view name)
{
    for (const auto address : words(bound, "__objc_classlist"))
    {
        auto* const cls = reinterpret_cast<ClassObject*>(address);
        const auto* const ro = reinterpret_cast<const std::uintptr_t*>(cls->data);
        if (name == reinterpret_cast<const char*>(ro[3]))
        {
            return cls;
        }
    }
    return nullptr;
}

class ObjcDarwinFixture : public ::testing::TestWithParam<const char*>
{
};

[[noreturn]] void run_program(const char* variant)
{
    const auto bound = bind(variant);
    if (!bound)
    {
        std::fprintf(stderr, "%s\n", bound.error().message.c_str());
        _exit(250);
    }
    char name[] = "app";
    char* arguments[] = {name, nullptr};
    const auto status = logic_compat::runtime::run_main(*bound, 1, arguments);
    if (!status)
    {
        std::fprintf(stderr, "%s\n", status.error().message.c_str());
        _exit(251);
    }
    if (*status != 0)
    {
        std::fprintf(stderr, "fixture check failed at line %d\n", *status);
    }
    _exit(*status == 0 ? 0 : 252);
}

// The standalone runtime uses the compiled record as the class object; the
// GNU-runtime adapter converts it into a class of its own.
bool registered_as(const char* name, const ClassObject* record)
{
    const auto cls = logic_compat::objc::darwin::lookup_class(name);
#ifdef LOGIC_TEST_GNUSTEP
    return cls && cls != record;
#else
    return cls == record;
#endif
}

[[noreturn]] void register_twice(const char* variant)
{
    using namespace logic_compat::objc::darwin;
    const auto bound = bind(variant);
    const auto first = register_image(*bound, 0);
    const auto second = register_image(*bound, 0);
    const bool expected = first && first->classes == 3 && first->categories == 1 &&
                          first->protocols == 3 && !second &&
                          second.error().message.find("already registered") != std::string::npos &&
                          registered_as("Derived", class_named(*bound, "Derived"));
    if (!expected)
    {
        std::fprintf(stderr, "first %d, second: %s\n", first.has_value(),
                     second ? "accepted" : second.error().message.c_str());
    }
    _exit(expected ? 0 : 1);
}

// Registration is permanent, so each program runs in a child process.
TEST_P(ObjcDarwinFixture, RunsTheCompiledProgramToCompletion)
{
    EXPECT_EXIT(run_program(GetParam()), ::testing::ExitedWithCode(0), "");
}

TEST_P(ObjcDarwinFixture, RegistersTheImageOnceAndReportsItsContents)
{
    EXPECT_EXIT(register_twice(GetParam()), ::testing::ExitedWithCode(0), "");
}

struct Corruption
{
    const char* name;
    ErrorCode code;
    const char* reason;
    void (*apply)(const BoundGraph&);
    // Relative method lists are in read-only __TEXT and cannot be altered.
    bool writes_method_list = false;
};

std::uintptr_t* class_ro(const BoundGraph& bound, std::string_view name)
{
    return reinterpret_cast<std::uintptr_t*>(class_named(bound, name)->data);
}

TEST_P(ObjcDarwinFixture, RejectsCorruptedMetadataWithoutRegisteringAnything)
{
    constexpr auto malformed = ErrorCode::malformed;
    const Corruption corruptions[] = {
        {"selector reference outside the image", malformed, "selector reference",
         [](const BoundGraph& bound)
         {
             words(bound, "__objc_selrefs")[1] = 0x10;
         }},
        {"class list entry in read-only text", malformed, "invalid or repeated",
         [](const BoundGraph& bound)
         {
             words(bound, "__objc_classlist")[0] =
                 reinterpret_cast<std::uintptr_t>(bound.mappings().front().host_base());
         }},
        {"repeated class list entry", malformed, "invalid or repeated",
         [](const BoundGraph& bound)
         {
             const auto list = words(bound, "__objc_classlist");
             list[1] = list[0];
         }},
        {"class name outside the image", malformed, "invalid Objective-C class data",
         [](const BoundGraph& bound)
         {
             class_ro(bound, "Base")[3] = 8;
         }},
        {"instance start past the instance size", malformed, "invalid Objective-C class data",
         [](const BoundGraph& bound)
         {
             // flags, instanceStart, instanceSize and reserved are 32-bit fields.
             class_ro(bound, "Base")[1] = 4;
         }},
        {"Swift class bits", ErrorCode::unsupported_objc_metadata, "Swift",
         [](const BoundGraph& bound)
         {
             class_named(bound, "Base")->data |= 2;
         }},
        {"unregistered superclass", malformed, "not a registered class",
         [](const BoundGraph& bound)
         {
             class_named(bound, "Base")->superclass =
                 reinterpret_cast<ClassObject*>(class_ro(bound, "Base"));
         }},
        {"superclass cycle", malformed, "cyclic",
         [](const BoundGraph& bound)
         {
             class_named(bound, "Base")->superclass = class_named(bound, "Derived");
         }},
        {"metaclass with the wrong superclass", malformed, "metaclass links",
         [](const BoundGraph& bound)
         {
             class_named(bound, "Derived")->isa->superclass = class_named(bound, "Base");
         }},
        {"method list outside the image", malformed, "method list is outside",
         [](const BoundGraph& bound)
         {
             class_ro(bound, "Derived")[4] = 16;
         }},
        {"unknown method list flags", ErrorCode::unsupported_objc_metadata, "method list flags",
         [](const BoundGraph& bound)
         {
             *reinterpret_cast<std::uint32_t*>(class_ro(bound, "Derived")[4]) |= 0x40000000;
         },
         true},
        {"method count past the image", malformed, "extend outside",
         [](const BoundGraph& bound)
         {
             reinterpret_cast<std::uint32_t*>(class_ro(bound, "Derived")[4])[1] = 60000;
         },
         true},
        {"implementation outside executable code", malformed, "implementation",
         [](const BoundGraph& bound)
         {
             auto* const list = reinterpret_cast<std::uint32_t*>(class_ro(bound, "Derived")[4]);
             reinterpret_cast<std::uintptr_t*>(list + 2)[2] =
                 reinterpret_cast<std::uintptr_t>(list);
         },
         true},
        {"ivar list with a foreign entry size", malformed, "ivar list",
         [](const BoundGraph& bound)
         {
             *reinterpret_cast<std::uint32_t*>(class_ro(bound, "Derived")[6]) = 24;
         }},
        {"ivar offset outside writable data", malformed, "ivar offset",
         [](const BoundGraph& bound)
         {
             auto* const list = reinterpret_cast<std::uintptr_t*>(class_ro(bound, "Derived")[6]);
             list[1] = reinterpret_cast<std::uintptr_t>(bound.mappings().front().host_base());
         }},
        {"protocol list past the image", malformed, "protocol list",
         [](const BoundGraph& bound)
         {
             *reinterpret_cast<std::uintptr_t*>(class_ro(bound, "Base")[5]) = 1U << 30;
         }},
        {"protocol without a name", malformed, "protocol record or name",
         [](const BoundGraph& bound)
         {
             reinterpret_cast<std::uintptr_t*>(words(bound, "__objc_protolist")[0])[1] = 0;
         }},
        {"category on an unregistered class", malformed, "category extends",
         [](const BoundGraph& bound)
         {
             reinterpret_cast<std::uintptr_t*>(words(bound, "__objc_catlist")[0])[1] =
                 reinterpret_cast<std::uintptr_t>(class_ro(bound, "Base"));
         }},
    };
    for (const auto& corruption : corruptions)
    {
        if (corruption.writes_method_list && GetParam() == std::string_view("chained"))
        {
            continue;
        }
        const auto bound = bind(GetParam());
        ASSERT_TRUE(bound) << bound.error().message;
        ASSERT_NE(class_named(*bound, "Derived"), nullptr);
        corruption.apply(*bound);
        const auto registered = logic_compat::objc::darwin::register_image(*bound, 0);
        ASSERT_FALSE(registered) << corruption.name;
        EXPECT_EQ(registered.error().code, corruption.code) << corruption.name;
        EXPECT_NE(registered.error().message.find(corruption.reason), std::string::npos)
            << corruption.name << ": " << registered.error().message;
        EXPECT_EQ(logic_compat::objc::darwin::lookup_class("Base"), nullptr) << corruption.name;
        EXPECT_EQ(logic_compat::objc::darwin::lookup_class("LocalRoot"), nullptr)
            << corruption.name;
    }
}

TEST(ObjcDarwinFixtureGraph, RejectsHostImagesAndIndexesOutsideTheGraph)
{
    const auto bound = bind("chained");
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_GE(bound->graph().images.size(), 2);
    EXPECT_TRUE(bound->graph().images[1].host_provided);
    EXPECT_FALSE(logic_compat::objc::darwin::register_image(*bound, 1));
    EXPECT_FALSE(logic_compat::objc::darwin::register_image(*bound, 99));
}

INSTANTIATE_TEST_SUITE_P(Linkage, ObjcDarwinFixture, ::testing::Values("chained", "legacy"));

} // namespace

// A main nib for tests/fixtures/macho_nib_app.m: the owner, a delegate
// substituted through NSClassSwapper, a helper, two outlets, a proxy for a
// class that does not exist and an action from a menu item.
std::vector<std::byte> fixture_nib(std::string_view variant)
{
    using logic_compat::test::NibBuilder;
    using Reference = NibBuilder::Reference;
    constexpr std::uint32_t data = 1, owner = 2, connections = 3, delegate = 4, helper = 5,
                            item = 7, to_delegate = 8, to_helper = 9, action = 10,
                            first_string = 11;
    // Strings follow the eleven fixed objects.
    std::vector<std::string> strings;
    const auto text = [&](std::string value)
    {
        strings.push_back(std::move(value));
        return Reference{first_string + static_cast<std::uint32_t>(strings.size() - 1)};
    };
    const bool wrong = variant == "wrong-substitution";
    std::vector<NibBuilder::Field> listed{{"NSInlinedValue", true}};
    if (variant != "unconnected")
    {
        listed.push_back({"UINibEncoderEmptyKey", Reference{to_delegate}});
    }
    listed.push_back({"UINibEncoderEmptyKey", Reference{to_helper}});
    listed.push_back({"UINibEncoderEmptyKey", Reference{action}});

    NibBuilder nib;
    nib.add("NSObject", {{"IB.objectdata", Reference{data}}});
    nib.add("NSIBObjectData",
            {{"NSRoot", Reference{owner}}, {"NSConnections", Reference{connections}}});
    nib.add("NSCustomObject", {{"NSClassName", text("NSApplication")}});
    nib.add("NSMutableArray", listed);
    nib.add("NSClassSwapper", {{"NSClassName", text(wrong ? "FixtureHelper" : "FixtureDelegate")},
                               {"NSOriginalClassName", text(wrong ? "NSString" : "NSObject")},
                               {"NSInitializeWithInit", true}});
    nib.add("NSCustomObject", {{"NSClassName", text("FixtureHelper")}});
    nib.add("NSCustomObject", {{"NSClassName", text("MCMissingProxy")}});
    nib.add("NSMenuItem", {});
    nib.add("NSNibOutletConnector", {{"NSSource", Reference{owner}},
                                     {"NSDestination", Reference{delegate}},
                                     {"NSLabel", text("delegate")}});
    nib.add("NSNibOutletConnector",
            {{"NSSource", Reference{delegate}},
             {"NSDestination", Reference{helper}},
             {"NSLabel", text(variant == "unknown-outlet" ? "missing" : "helper")}});
    nib.add("NSNibControlConnector",
            {{"NSSource", Reference{item}}, {"NSLabel", text("terminate:")}});
    for (const auto& value : strings)
    {
        nib.add("NSString", {{"NS.bytes", value}});
    }
    return nib.build();
}

int main(int argc, char** argv)
{
    if (argc == 4 && std::strcmp(argv[1], "--write-nib") == 0)
    {
        const auto bytes = fixture_nib(argv[3]);
        std::ofstream nib(argv[2], std::ios::binary);
        nib.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        return nib ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 3 && std::strcmp(argv[1], "--stubs") == 0)
    {
#ifdef LOGIC_TEST_GNUSTEP
        for (const auto& [name, text] : logic_compat::runtime::host_image_stubs())
        {
            std::ofstream stub(std::filesystem::path(argv[2]) / name);
            stub << text;
            if (!stub)
            {
                return EXIT_FAILURE;
            }
        }
#else
        for (const auto& image : logic_compat::runtime::host_images())
        {
            const auto name = std::filesystem::path(image.install_name).filename().string();
            std::ofstream stub(std::filesystem::path(argv[2]) / (name + ".tbd"));
            stub << logic_compat::macho::text_stub(image);
            if (!stub)
            {
                return EXIT_FAILURE;
            }
        }
#endif
        return EXIT_SUCCESS;
    }
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
