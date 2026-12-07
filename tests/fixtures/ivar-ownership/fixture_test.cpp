// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/darwin.hpp>
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/runtime/launch.hpp>

#include <cstdlib>
#include <cstring>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat;

int connect_outlet(id receiver, const char* name, id value)
{
    const auto ivar = class_getInstanceVariable(object_getClass(receiver), name);
    if (!ivar)
    {
        return 0;
    }
    object_setIvar(receiver, ivar, value);
    return 1;
}

TEST(IvarOwnership, CompiledDarwinOutlets)
{
    const auto* path = std::getenv("MACCOMPAT_OUTLET_GUEST");
    ASSERT_NE(path, nullptr);
    SCOPED_TRACE(path);
    const std::filesystem::path entry(path);
    const auto graph =
        macho::bind_graph(entry, entry.parent_path(),
                          macho::AbsoluteInstallNames::under_provider_root, runtime::host_images());
    ASSERT_TRUE(graph) << graph.error().message;
    if (const auto* damage = std::getenv("MACCOMPAT_OUTLET_INVALID_LAYOUT"))
    {
        const auto cls = graph->writable_export(0, "_OBJC_CLASS_$_OutletDelegate",
                                                sizeof(objc::darwin::ClassObject));
        ASSERT_TRUE(cls) << cls.error().message;
        auto* const ro = reinterpret_cast<std::uintptr_t*>(
            reinterpret_cast<objc::darwin::ClassObject*>(*cls)->data);
        auto code = macho::ErrorCode::malformed;
        std::string_view reason = "ivar layout";
        // The name is longer than this class's largest possible layout.
        if (std::string_view(damage) == "unterminated")
        {
            ro[2] = ro[3];
        }
        else if (std::string_view(damage) == "overlap")
        {
            ro[7] = ro[2];
            code = macho::ErrorCode::unsupported_objc_metadata;
            reason = "overlapping strong and weak";
        }
        else if (std::string_view(damage) == "shadow")
        {
            const auto child = graph->writable_export(0, "_OBJC_CLASS_$_ManualOutletDelegate",
                                                      sizeof(objc::darwin::ClassObject));
            ASSERT_TRUE(child) << child.error().message;
            const auto* child_ro = reinterpret_cast<const std::uintptr_t*>(
                reinterpret_cast<objc::darwin::ClassObject*>(*child)->data);
            // After the list header and offset pointer comes the first ivar's name.
            reinterpret_cast<std::uintptr_t*>(child_ro[6])[2] =
                reinterpret_cast<const std::uintptr_t*>(ro[6])[2];
            code = macho::ErrorCode::unsupported_objc_metadata;
            reason = "shadowed qualified ivar";
        }
        else
        {
            ro[7] = 1;
        }
        const auto result = objc::darwin::register_image(*graph, 0);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, code);
        EXPECT_NE(result.error().message.find(reason), std::string::npos) << result.error().message;
        EXPECT_FALSE(objc::darwin::lookup_class("OutletDelegate"));
        EXPECT_FALSE(objc::darwin::lookup_class("ManualOutletDelegate"));
        return;
    }
    if (const auto* reason = std::getenv("MACCOMPAT_OUTLET_REJECTION"))
    {
        const auto result = objc::darwin::register_image(*graph, 0);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, macho::ErrorCode::unsupported_objc_metadata);
        EXPECT_NE(result.error().message.find(reason), std::string::npos) << result.error().message;
        EXPECT_FALSE(objc::darwin::lookup_class("OutletDelegate"));
        EXPECT_FALSE(objc::darwin::lookup_class("UnsupportedOutlet"));
        return;
    }

    const auto connect = &connect_outlet;
    const auto slot = graph->writable_export(0, "_connect_outlet", sizeof(connect));
    ASSERT_TRUE(slot) << slot.error().message;
    std::memcpy(*slot, &connect, sizeof(connect));
    std::string argument = entry.string();
    char* arguments[] = {argument.data(), nullptr};
    const auto status = runtime::run_main(*graph, 1, arguments);
    ASSERT_TRUE(status) << status.error().message;
    EXPECT_EQ(*status, 0);
}
} // namespace
