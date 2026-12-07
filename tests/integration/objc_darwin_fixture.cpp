// SPDX-License-Identifier: GPL-3.0-or-later
// Runs clang-compiled Objective-C on the host runtime. With --stubs DIRECTORY
// it instead writes the text stubs the fixtures link against, and with
// --write-nib FILE VARIANT a NIBArchive for the nib application fixture.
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

[[noreturn]] void run_program(const char* variant, bool pad_derived = false)
{
    const auto bound = bind(variant);
    if (!bound)
    {
        std::fprintf(stderr, "%s\n", bound.error().message.c_str());
        _exit(250);
    }
    if (pad_derived)
    {
        // Grow the trailing instance size, leaving all compiler-emitted field offsets intact.
        auto* const ro = reinterpret_cast<std::uint32_t*>(class_named(*bound, "Derived")->data);
        ro[2] += 16;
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

// The adapter converts the compiled record into a class of the host runtime.
bool registered_as(const char* name, const ClassObject* record)
{
    const auto cls = logic_compat::objc::darwin::lookup_class(name);
    return cls && cls != record;
}

[[noreturn]] void register_twice(const char* variant)
{
    using namespace logic_compat::objc::darwin;
    const auto bound = bind(variant);
    const auto first = register_image(*bound, 0);
    const auto second = register_image(*bound, 0);
    const bool expected = first && first->classes == 4 && first->categories == 1 &&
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

TEST_P(ObjcDarwinFixture, ReflectsOnlyDeclaredFieldsWhenTheBridgeAddsPadding)
{
    EXPECT_EXIT(run_program(GetParam(), true), ::testing::ExitedWithCode(0), "");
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
        {"untagged class with a Swift layout initializer", ErrorCode::unsupported_objc_metadata,
         "Swift layout initializer",
         [](const BoundGraph& bound)
         {
             class_ro(bound, "Base")[0] |= 1U << 6;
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
        {"compiled ivar offset incompatible with class layout",
         ErrorCode::unsupported_objc_metadata, "compiled ivar layout",
         [](const BoundGraph& bound)
         {
             const auto* list =
                 reinterpret_cast<const std::uintptr_t*>(class_ro(bound, "Derived")[6]);
             ++*reinterpret_cast<std::int32_t*>(list[1]);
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
    using Field = NibBuilder::Field;
    NibBuilder nib;
    const auto text = [&](std::string value)
    {
        return Reference{nib.add("NSString", {{"NS.bytes", std::move(value)}})};
    };
    const auto list = [&](const char* kind, const std::vector<std::uint32_t>& members)
    {
        std::vector<Field> fields{{"NSInlinedValue", true}};
        for (const auto member : members)
        {
            fields.push_back({"UINibEncoderEmptyKey", Reference{member}});
        }
        return Reference{nib.add(kind, std::move(fields))};
    };
    const bool wrong = variant == "wrong-substitution";
    const auto root = nib.declare("NSObject");
    const auto data = nib.declare("NSIBObjectData");
    const auto owner = nib.add("NSCustomObject", {{"NSClassName", text("NSApplication")}});
    const auto delegate = nib.add(
        "NSClassSwapper", {{"NSClassName", text(wrong ? "FixtureHelper" : "FixtureDelegate")},
                           {"NSOriginalClassName", text(wrong ? "NSString" : "NSObject")},
                           {"NSInitializeWithInit", true}});
    const auto helper = nib.add("NSCustomObject", {{"NSClassName", text("FixtureHelper")}});
    // Interface Builder's first responder names a class that never exists.
    const bool unknown_coded_class = variant == "missing-collection-member";
    const auto missing =
        nib.declare(unknown_coded_class ? "MCUnknownCodedClass" : "NSCustomObject");
    if (!unknown_coded_class)
    {
        nib.define(missing, {{"NSClassName", text("MCMissingProxy")}});
    }
    const auto item = nib.add("NSMenuItem", {{"NSTitle", text("Quit")}, {"NSKeyEquiv", text("q")}});
    const auto to_delegate =
        nib.add("NSNibOutletConnector", {{"NSSource", Reference{owner}},
                                         {"NSDestination", Reference{delegate}},
                                         {"NSLabel", text("delegate")}});
    const auto to_helper =
        nib.add("NSNibOutletConnector",
                {{"NSSource", Reference{delegate}},
                 {"NSDestination", Reference{helper}},
                 {"NSLabel", text(variant == "unknown-outlet" ? "missing" : "helper")}});
    const auto action = nib.add("NSNibControlConnector",
                                {{"NSSource", Reference{item}}, {"NSLabel", text("terminate:")}});
    std::vector<std::uint32_t> connections;
    if (variant != "unconnected")
    {
        connections.push_back(to_delegate);
    }
    connections.push_back(to_helper);
    connections.push_back(action);
    std::vector<std::uint32_t> identifiers;
    for (std::int32_t identifier = 1; identifier <= 5; ++identifier)
    {
        identifiers.push_back(nib.add("NSNumber", {{"NS.intval", identifier}}));
    }
    nib.define(root, {{"IB.objectdata", Reference{data}}});
    nib.define(data, {{"NSRoot", Reference{owner}},
                      {"NSConnections", list("NSMutableArray", connections)},
                      {"NSObjectsKeys", list("NSArray", {delegate, helper, missing, item})},
                      {"NSObjectsValues", list("NSArray", {owner, owner, owner, owner})},
                      {"NSOidsKeys", list("NSArray", {owner, delegate, helper, missing, item})},
                      {"NSOidsValues", list("NSArray", identifiers)}});
    return nib.build();
}

// A main nib as ibtool lays one out: a main menu with an application submenu,
// a window with a custom view, and outlets and actions between them and the
// application delegate.
std::vector<std::byte> window_nib()
{
    using logic_compat::test::NibBuilder;
    using Reference = NibBuilder::Reference;
    using Field = NibBuilder::Field;
    NibBuilder nib;
    const auto text = [&](std::string value)
    {
        return Reference{nib.add("NSString", {{"NS.bytes", std::move(value)}})};
    };
    const auto list = [&](const char* kind, std::initializer_list<std::uint32_t> members)
    {
        std::vector<Field> fields{{"NSInlinedValue", true}};
        for (const auto member : members)
        {
            fields.push_back({"UINibEncoderEmptyKey", Reference{member}});
        }
        return Reference{nib.add(kind, std::move(fields))};
    };
    const auto number = [&](std::int32_t value)
    {
        return nib.add("NSNumber", {{"NS.intval", value}});
    };
    const auto root = nib.declare("NSObject");
    const auto data = nib.declare("NSIBObjectData");
    const auto owner = nib.add("NSCustomObject", {{"NSClassName", text("NSApplication")}});
    const auto delegate = nib.add("NSClassSwapper", {{"NSClassName", text("AppDelegate")},
                                                     {"NSOriginalClassName", text("NSObject")},
                                                     {"NSInitializeWithInit", true}});
    const auto window = nib.declare("NSWindowTemplate");
    const auto content = nib.declare("NSView");
    const auto color_view = nib.declare("NSCustomView");
    const auto inner = nib.declare("QCView");
    const auto main_menu = nib.declare("NSMenu");
    const auto application_item = nib.declare("NSMenuItem");
    const auto application_menu = nib.declare("NSMenu");
    const auto recolor = nib.declare("NSMenuItem");
    const auto quit = nib.declare("NSMenuItem");

    nib.define(root, {{"IB.objectdata", Reference{data}}, {"IB.systemFontUpdateVersion", 1}});
    // Titled and closable, buffered, at a fixed place on a 1024 x 768 screen;
    // the flags are those of real archives: deferred, kept when closed.
    nib.define(window, {{"NSWindowStyleMask", 3},
                        {"NSWindowBacking", 2},
                        {"NSWindowRect", text("{{40, 60}, {320, 200}}")},
                        {"NSWTFlags", 0x60780000},
                        {"NSWindowTitle", text("Window from a nib")},
                        {"NSWindowClass", text("NSWindow")},
                        {"NSViewClass", NibBuilder::Nil{}},
                        {"NSWindowView", Reference{content}},
                        {"NSScreenRect", text("{{0, 0}, {1024, 768}}")},
                        {"NSMaxSize", text("{10000000000000, 10000000000000}")},
                        {"NSWindowIsRestorable", true}});
    nib.define(content, {{"NSNextResponder", NibBuilder::Nil{}},
                         {"NSvFlags", 256},
                         {"NSSubviews", list("NSMutableArray", {color_view})},
                         {"NSFrameSize", text("{320, 200}")}});
    nib.define(color_view, {{"NSNextResponder", Reference{content}},
                            {"NSvFlags", 256},
                            {"NSFrameSize", text("{320, 200}")},
                            {"NSSubviews", list("NSMutableArray", {inner})},
                            {"NSSuperview", Reference{content}},
                            {"NSClassName", text("ColorView")}});
    // Refers back to the custom view while that view is still being decoded.
    nib.define(inner, {{"NSNextResponder", Reference{color_view}},
                       {"NSvFlags", 256},
                       {"NSFrame", text("{{8, 8}, {16, 16}}")},
                       {"NSSuperview", Reference{color_view}},
                       {"NSNextKeyView", Reference{color_view}},
                       {"composition", NibBuilder::Nil{}},
                       {"autorun", true}});
    const auto no_key = text("");
    const auto item = [&](std::uint32_t menu, const char* title, Reference key)
    {
        return std::vector<Field>{{"NSMenu", Reference{menu}},
                                  {"NSTitle", text(title)},
                                  {"NSKeyEquiv", key},
                                  {"NSKeyEquivModMask", 1048576},
                                  {"NSMnemonicLoc", 2147483647}};
    };
    nib.define(main_menu, {{"NSTitle", text("Main Menu")},
                           {"NSMenuItems", list("NSMutableArray", {application_item})},
                           {"NSName", text("_NSMainMenu")}});
    auto application_fields = item(main_menu, "Fixture", no_key);
    application_fields.push_back({"NSAction", text("submenuAction:")});
    application_fields.push_back({"NSTarget", Reference{application_menu}});
    application_fields.push_back({"NSSubmenu", Reference{application_menu}});
    nib.define(application_item, std::move(application_fields));
    nib.define(application_menu, {{"NSTitle", text("Fixture")},
                                  {"NSMenuItems", list("NSMutableArray", {recolor, quit})},
                                  {"NSNoAutoenable", true},
                                  {"NSName", text("_NSAppleMenu")}});
    nib.define(recolor, item(application_menu, "Recolor", text("r")));
    nib.define(quit, item(application_menu, "Quit Fixture", text("q")));

    const auto outlet = [&](std::uint32_t source, std::uint32_t destination, const char* label)
    {
        return nib.add("NSNibOutletConnector", {{"NSSource", Reference{source}},
                                                {"NSDestination", Reference{destination}},
                                                {"NSLabel", text(label)}});
    };
    const auto to_delegate = outlet(owner, delegate, "delegate");
    const auto to_window = outlet(delegate, window, "window");
    const auto to_view = outlet(delegate, color_view, "colorView");
    const auto to_composition = outlet(delegate, inner, "compositionView");
    const auto recolor_action =
        nib.add("NSNibControlConnector", {{"NSSource", Reference{recolor}},
                                          {"NSDestination", Reference{delegate}},
                                          {"NSLabel", text("recolor:")}});
    // No destination: the action goes to the first responder.
    const auto quit_action = nib.add(
        "NSNibControlConnector", {{"NSSource", Reference{quit}}, {"NSLabel", text("terminate:")}});
    nib.define(
        data,
        {{"NSRoot", Reference{owner}},
         {"NSVisibleWindows", list("NSMutableSet", {window})},
         {"NSConnections", list("NSMutableArray", {to_delegate, to_window, to_view, to_composition,
                                                   recolor_action, quit_action})},
         // Each object with its parent, then each object with its identifier.
         {"NSObjectsKeys",
          list("NSArray", {delegate, window, content, color_view, main_menu, application_item,
                           application_menu, recolor, quit, inner})},
         {"NSObjectsValues",
          list("NSArray", {owner, owner, window, content, owner, main_menu, application_item,
                           application_menu, application_menu, color_view})},
         {"NSOidsKeys",
          list("NSArray", {owner, delegate, window, content, color_view, main_menu,
                           application_item, application_menu, recolor, quit, inner})},
         {"NSOidsValues",
          list("NSArray", {number(1), number(2), number(3), number(4), number(5), number(6),
                           number(7), number(8), number(9), number(10), number(11)})}});
    return nib.build();
}

int main(int argc, char** argv)
{
    if (argc == 4 && std::strcmp(argv[1], "--write-nib") == 0)
    {
        const auto bytes =
            std::string_view(argv[3]) == "window" ? window_nib() : fixture_nib(argv[3]);
        std::ofstream nib(argv[2], std::ios::binary);
        nib.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        return nib ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 3 && std::strcmp(argv[1], "--stubs") == 0)
    {
        for (const auto& [name, text] : logic_compat::runtime::host_image_stubs())
        {
            std::ofstream stub(std::filesystem::path(argv[2]) / name);
            stub << text;
            if (!stub)
            {
                return EXIT_FAILURE;
            }
        }
        return EXIT_SUCCESS;
    }
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
