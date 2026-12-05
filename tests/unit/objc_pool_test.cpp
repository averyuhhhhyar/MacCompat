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
    EXPECT_DEATH(logic_compat_objc_retain(object), "custom release");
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

TEST(ObjcPool, NilAndRegisteredClassesHaveNoOwnershipTransitions)
{
    EXPECT_EQ(logic_compat_objc_retain(nullptr), nullptr);
    logic_compat_objc_release(nullptr);
    EXPECT_EQ(logic_compat_objc_autorelease(nullptr), nullptr);
    const auto cls = logic_compat_objc_allocate(nullptr, "ClassOwnership", 0);
    ASSERT_NE(cls, nullptr);
    logic_compat_objc_register(cls);
    const auto object = reinterpret_cast<MaccompatObject>(cls);
    EXPECT_EQ(logic_compat_objc_retain(object), object);
    logic_compat_objc_release(object);
    EXPECT_EQ(logic_compat_objc_get_class("ClassOwnership"), cls);
    logic_compat_objc_dispose_class(cls);
}

TEST(ObjcPoolDeathTest, DefaultAllocationSurvivesUntilItsLastOwnerReleases)
{
    const auto cls = logic_compat_objc_allocate(nullptr, "DefaultOwnership", 0);
    ASSERT_NE(cls, nullptr);
    logic_compat_objc_register(cls);
    const auto object = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(object, nullptr);
    EXPECT_DEATH(logic_compat_objc_autorelease(object), "without a pool");
    EXPECT_EQ(logic_compat_objc_retain(object), object);
    auto* token = logic_compat_objc_pool_push();
    logic_compat_objc_autorelease(object);
    logic_compat_objc_pool_pop(token);
    logic_compat_objc_dispose_class(cls);
    EXPECT_EQ(logic_compat_objc_get_class("DefaultOwnership"), cls);
    logic_compat_objc_release(object);
    EXPECT_DEATH(logic_compat_objc_release(object), "disposed instance");
    EXPECT_DEATH(logic_compat_objc_retain(object), "disposed instance");
    logic_compat_objc_dispose_class(cls);
    EXPECT_EQ(logic_compat_objc_get_class("DefaultOwnership"), nullptr);
}

unsigned deallocations;
MaccompatObject replacement;

void dispose_and_allocate(MaccompatObject self, MaccompatSelector selector)
{
    ++deallocations;
    EXPECT_EQ(selector, logic_compat_objc_selector("dealloc"));
    logic_compat_objc_dispose_object(self);
    EXPECT_DEATH(logic_compat_objc_retain(self), "during dealloc");
    EXPECT_DEATH(logic_compat_objc_release(self), "during dealloc");
    replacement = logic_compat_objc_create_instance(logic_compat_objc_get_class("DeallocChild"), 0);
    EXPECT_NE(replacement, self);
}

TEST(ObjcPoolDeathTest, FinalReleaseReservesSlotWhileInheritedDeallocRuns)
{
    const auto root = logic_compat_objc_allocate(nullptr, "DeallocRoot", 0);
    ASSERT_NE(root, nullptr);
    ASSERT_TRUE(logic_compat_objc_add_method(
        root, logic_compat_objc_selector("dealloc"),
        reinterpret_cast<MaccompatObjcImp>(dispose_and_allocate), "v16@0:8"));
    logic_compat_objc_register(root);
    const auto child = logic_compat_objc_allocate(root, "DeallocChild", 0);
    ASSERT_NE(child, nullptr);
    logic_compat_objc_register(child);
    const auto object = logic_compat_objc_create_instance(child, 0);
    ASSERT_NE(object, nullptr);
    deallocations = 0;
    replacement = nullptr;
    auto* token = logic_compat_objc_pool_push();
    logic_compat_objc_autorelease(object);
    logic_compat_objc_pool_pop(token);
    ASSERT_NE(replacement, nullptr);
    EXPECT_EQ(logic_compat_objc_retain(replacement), replacement);
    logic_compat_objc_dispose_object(replacement);
    EXPECT_EQ(deallocations, 1U);
    logic_compat_objc_dispose_class_tree(root);
    EXPECT_EQ(logic_compat_objc_get_class("DeallocRoot"), nullptr);
}

TEST(ObjcPoolDeathTest, RefusesInvalidOwnershipMethodSignatures)
{
    const auto cls = logic_compat_objc_allocate(nullptr, "InvalidOwnership", 0);
    ASSERT_NE(cls, nullptr);
    logic_compat_objc_register(cls);
    const auto object = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(object, nullptr);
    ASSERT_TRUE(logic_compat_objc_add_method(cls, logic_compat_objc_selector("dealloc"),
                                             reinterpret_cast<MaccompatObjcImp>(record_release),
                                             "Q16@0:8"));
    EXPECT_DEATH(logic_compat_objc_release(object), "require encoding v16@0:8");
    ASSERT_TRUE(logic_compat_objc_add_method(cls, logic_compat_objc_selector("retain"),
                                             reinterpret_cast<MaccompatObjcImp>(record_release),
                                             "v16@0:8"));
    EXPECT_DEATH(logic_compat_objc_retain(object), "custom release or retain");
    ASSERT_TRUE(logic_compat_objc_add_method(cls, logic_compat_objc_selector("release"),
                                             reinterpret_cast<MaccompatObjcImp>(record_release),
                                             "Q16@0:8"));
    auto* token = logic_compat_objc_pool_push();
    EXPECT_DEATH(
        {
            logic_compat_objc_autorelease(object);
            logic_compat_objc_pool_pop(token);
        },
        "require encoding v16@0:8");
    logic_compat_objc_pool_pop(token);
    logic_compat_objc_dispose_object(object);
    logic_compat_objc_dispose_class(cls);
}

} // namespace
