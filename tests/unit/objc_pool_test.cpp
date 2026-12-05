// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/runtime.h>

#include <gtest/gtest.h>

namespace
{

unsigned releases;

void record_release(MaccompatObject, MaccompatSelector)
{
    ++releases;
    auto* token = logic_compat_objc_pool_push();
    logic_compat_objc_pool_pop(token);
}

TEST(ObjcPool, PoppingAnAncestorDrainsEachPendingRelease)
{
    const auto cls = logic_compat_objc_allocate(nullptr, "CountingRelease", 0);
    ASSERT_NE(cls, nullptr);
    ASSERT_TRUE(logic_compat_objc_add_method(cls, logic_compat_objc_selector("release"),
                                             reinterpret_cast<MaccompatObjcImp>(record_release),
                                             "v16@0:8"));
    logic_compat_objc_register(cls);
    const auto object = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(object, nullptr);
    releases = 0;
    auto* outer = logic_compat_objc_pool_push();
    EXPECT_EQ(logic_compat_objc_autorelease(object), object);
    logic_compat_objc_pool_push();
    EXPECT_EQ(logic_compat_objc_autorelease(object), object);
    logic_compat_objc_pool_pop(outer);
    EXPECT_EQ(releases, 2U);
    logic_compat_objc_dispose_object(object);
    logic_compat_objc_dispose_class(cls);
}

TEST(ObjcPoolDeathTest, PoppedTokenCannotDrainANewerPool)
{
    auto* stale = logic_compat_objc_pool_push();
    logic_compat_objc_pool_pop(stale);
    auto* live = logic_compat_objc_pool_push();
    EXPECT_DEATH(logic_compat_objc_pool_pop(stale), "invalid token");
    logic_compat_objc_pool_pop(live);
}

TEST(ObjcPoolDeathTest, RefusesAnObjectWithoutTypedRelease)
{
    const auto cls = logic_compat_objc_allocate(nullptr, "NoRelease", 0);
    ASSERT_NE(cls, nullptr);
    logic_compat_objc_register(cls);
    const auto object = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(object, nullptr);
    EXPECT_EQ(logic_compat_objc_autorelease(nullptr), nullptr);
    EXPECT_DEATH(logic_compat_objc_autorelease(object), "without a pool");
    EXPECT_DEATH(
        {
            auto* token = logic_compat_objc_pool_push();
            logic_compat_objc_autorelease(object);
            logic_compat_objc_pool_pop(token);
        },
        "missing -release");
    logic_compat_objc_dispose_object(object);
    logic_compat_objc_dispose_class(cls);
}

} // namespace
