// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/runtime.h>

#include <gtest/gtest.h>

#include <array>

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
    MaccompatObject weak = nullptr;
    EXPECT_DEATH(logic_compat_objc_store_weak(&weak, object), "custom ownership");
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
    MaccompatObject weak;
    EXPECT_DEATH(logic_compat_objc_init_weak(&weak, object), "custom ownership");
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

class ObjcWeak : public testing::Test
{
  protected:
    MaccompatClass cls = nullptr;

    void SetUp() override
    {
        cls = logic_compat_objc_allocate(nullptr, "WeakRoot", 0);
        ASSERT_NE(cls, nullptr);
        logic_compat_objc_register(cls);
    }

    void TearDown() override
    {
        logic_compat_objc_dispose_class_tree(cls);
        EXPECT_EQ(logic_compat_objc_get_class("WeakRoot"), nullptr);
    }
};

using ObjcWeakDeathTest = ObjcWeak;

TEST_F(ObjcWeak, OnlyTheRetainedLoadKeepsTheOldReferentAlive)
{
    const auto old = logic_compat_objc_create_instance(cls, 0);
    const auto other = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(old, nullptr);
    ASSERT_NE(other, nullptr);
    MaccompatObject first;
    MaccompatObject second = nullptr;
    MaccompatObject third;
    EXPECT_EQ(logic_compat_objc_init_weak(&first, old), old);
    EXPECT_EQ(logic_compat_objc_store_weak(&second, old), old);
    EXPECT_EQ(logic_compat_objc_init_weak(&third, nullptr), nullptr);
    EXPECT_EQ(logic_compat_objc_store_weak(&third, old), old);
    const auto retained = logic_compat_objc_load_weak_retained(&first);
    EXPECT_EQ(retained, old);
    EXPECT_EQ(logic_compat_objc_store_weak(&first, old), old);
    EXPECT_EQ(logic_compat_objc_store_weak(&second, other), other);
    EXPECT_EQ(logic_compat_objc_store_weak(&third, nullptr), nullptr);
    logic_compat_objc_release(old);
    EXPECT_EQ(first, old);
    logic_compat_objc_release(retained);
    EXPECT_EQ(first, nullptr);
    EXPECT_EQ(second, other);
    EXPECT_EQ(logic_compat_objc_load_weak_retained(&third), nullptr);
    logic_compat_objc_release(other);
    EXPECT_EQ(second, nullptr);
}

TEST_F(ObjcWeak, DestroyDetachesWithoutWritingAndDisposeClearsBeforeReuse)
{
    const auto object = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(object, nullptr);
    logic_compat_objc_retain(object);
    MaccompatObject detached;
    MaccompatObject attached;
    logic_compat_objc_init_weak(&detached, object);
    logic_compat_objc_init_weak(&attached, object);
    logic_compat_objc_destroy_weak(&detached);
    EXPECT_EQ(detached, object); // Inspect raw storage; it is no longer a weak slot.
    logic_compat_objc_dispose_object(object);
    EXPECT_EQ(detached, object);
    EXPECT_EQ(attached, nullptr);

    const auto reused = logic_compat_objc_create_instance(cls, 0);
    EXPECT_EQ(reused, object);
    EXPECT_EQ(logic_compat_objc_load_weak_retained(&attached), nullptr);
    EXPECT_EQ(logic_compat_objc_init_weak(&detached, reused), reused);
    logic_compat_objc_destroy_weak(&attached);
    logic_compat_objc_release(reused);
    EXPECT_EQ(detached, nullptr);
}

MaccompatObject reentrant_slot;
MaccompatObject reentrant_target;

void move_during_dealloc(MaccompatObject self, MaccompatSelector)
{
    logic_compat_objc_move_weak(&reentrant_target, &reentrant_slot);
    EXPECT_EQ(reentrant_target, self);
    EXPECT_EQ(logic_compat_objc_load_weak_retained(&reentrant_target), nullptr);
}

TEST_F(ObjcWeak, MovingAnExistingSlotDuringDeallocDoesNotResurrectItsObject)
{
    ASSERT_TRUE(logic_compat_objc_add_method(
        cls, logic_compat_objc_selector("dealloc"),
        reinterpret_cast<MaccompatObjcImp>(move_during_dealloc), "v16@0:8"));
    const auto object = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(object, nullptr);
    logic_compat_objc_init_weak(&reentrant_slot, object);
    logic_compat_objc_release(object);
    EXPECT_EQ(reentrant_slot, nullptr);
    EXPECT_EQ(reentrant_target, nullptr);
}

void reassign_during_dealloc(MaccompatObject self, MaccompatSelector)
{
    EXPECT_EQ(logic_compat_objc_load_weak_retained(&reentrant_slot), nullptr);
    EXPECT_EQ(reentrant_slot, self);
    EXPECT_DEATH(logic_compat_objc_store_weak(&reentrant_slot, self), "during dealloc");
    EXPECT_EQ(logic_compat_objc_store_weak(&reentrant_slot, reentrant_target), reentrant_target);
}

TEST_F(ObjcWeakDeathTest, FinalReleaseClearsOnlySlotsStillAttachedAfterDealloc)
{
    ASSERT_TRUE(logic_compat_objc_add_method(
        cls, logic_compat_objc_selector("dealloc"),
        reinterpret_cast<MaccompatObjcImp>(reassign_during_dealloc), "v16@0:8"));
    const auto object = logic_compat_objc_create_instance(cls, 0);
    reentrant_target = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(object, nullptr);
    ASSERT_NE(reentrant_target, nullptr);
    MaccompatObject sibling;
    logic_compat_objc_init_weak(&sibling, object);
    logic_compat_objc_init_weak(&reentrant_slot, object);
    logic_compat_objc_release(object);
    EXPECT_EQ(sibling, nullptr);
    EXPECT_EQ(reentrant_slot, reentrant_target);
    logic_compat_objc_dispose_object(reentrant_target);
    EXPECT_EQ(reentrant_slot, nullptr);
}

TEST_F(ObjcWeakDeathTest, RejectsInvalidSlotsAndReferents)
{
    alignas(MaccompatObject) unsigned char bytes[sizeof(MaccompatObject) + 1]{};
    auto* misaligned = reinterpret_cast<MaccompatObject*>(bytes + 1);
    for (auto* bad_slot : std::array<MaccompatObject*, 2>{nullptr, misaligned})
    {
        EXPECT_DEATH(logic_compat_objc_init_weak(bad_slot, nullptr), "null or misaligned");
        EXPECT_DEATH(logic_compat_objc_store_weak(bad_slot, nullptr), "null or misaligned");
        EXPECT_DEATH(logic_compat_objc_load_weak_retained(bad_slot), "null or misaligned");
        EXPECT_DEATH(logic_compat_objc_destroy_weak(bad_slot), "null or misaligned");
    }
    MaccompatObject slot = nullptr;
    auto* token = logic_compat_objc_pool_push();
    EXPECT_DEATH(logic_compat_objc_init_weak(&slot, static_cast<MaccompatObject>(token)),
                 "invalid or disposed");
    logic_compat_objc_pool_pop(token);
    EXPECT_DEATH(logic_compat_objc_store_weak(&slot, reinterpret_cast<MaccompatObject>(cls)),
                 "requires an instance");
    const auto object = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(object, nullptr);
    slot = object;
    EXPECT_DEATH(logic_compat_objc_load_weak_retained(&slot), "does not match registration");
    logic_compat_objc_init_weak(&slot, object);
    EXPECT_DEATH(logic_compat_objc_init_weak(&slot, nullptr), "already registered");
    EXPECT_DEATH(logic_compat_objc_move_weak(&slot, &slot), "distinct slots");
    MaccompatObject empty = nullptr;
    EXPECT_DEATH(logic_compat_objc_move_weak(&slot, &empty), "already registered");
    logic_compat_objc_dispose_object(object);
    EXPECT_DEATH(logic_compat_objc_store_weak(&slot, object), "invalid or disposed");
}

signed char allows_weak(MaccompatObject, MaccompatSelector)
{
    return 1;
}

TEST_F(ObjcWeakDeathTest, RejectsInheritedWeakHookEvenWhenAddedAfterRegistration)
{
    const auto child = logic_compat_objc_allocate(cls, "WeakChild", 0);
    ASSERT_NE(child, nullptr);
    logic_compat_objc_register(child);
    const auto object = logic_compat_objc_create_instance(child, 0);
    ASSERT_NE(object, nullptr);
    MaccompatObject existing;
    logic_compat_objc_init_weak(&existing, object);
    ASSERT_TRUE(logic_compat_objc_add_method(cls, logic_compat_objc_selector("allowsWeakReference"),
                                             reinterpret_cast<MaccompatObjcImp>(allows_weak),
                                             "c16@0:8"));
    MaccompatObject fresh = nullptr;
    EXPECT_DEATH(logic_compat_objc_store_weak(&fresh, object), "custom ownership");
    EXPECT_DEATH(logic_compat_objc_init_weak(&fresh, object), "custom ownership");
    EXPECT_DEATH(logic_compat_objc_load_weak_retained(&existing), "custom ownership");
    logic_compat_objc_dispose_object(object);
    EXPECT_EQ(existing, nullptr);
}

TEST_F(ObjcWeakDeathTest, FullTableAllowsReplacementAndReusesDetachedEntries)
{
    const auto old = logic_compat_objc_create_instance(cls, 0);
    const auto other = logic_compat_objc_create_instance(cls, 0);
    ASSERT_NE(old, nullptr);
    ASSERT_NE(other, nullptr);
    std::array<MaccompatObject, 256> slots{};
    for (auto& slot : slots)
    {
        logic_compat_objc_init_weak(&slot, old);
    }
    MaccompatObject extra;
    logic_compat_objc_move_weak(&extra, &slots.back());
    EXPECT_EQ(extra, old);
    EXPECT_EQ(slots.back(), nullptr);
    logic_compat_objc_move_weak(&slots.back(), &extra);
    logic_compat_objc_init_weak(&extra, nullptr);
    EXPECT_DEATH(logic_compat_objc_store_weak(&extra, other), "capacity exhausted");
    EXPECT_EQ(logic_compat_objc_store_weak(&slots.front(), other), other);
    logic_compat_objc_destroy_weak(&slots.back());
    EXPECT_EQ(logic_compat_objc_store_weak(&extra, old), old);
    logic_compat_objc_release(old);
    EXPECT_EQ(extra, nullptr);
    EXPECT_EQ(slots.front(), other);
    for (std::size_t i = 1; i + 1 < slots.size(); ++i)
    {
        EXPECT_EQ(slots[i], nullptr);
    }
    logic_compat_objc_release(other);
    EXPECT_EQ(slots.front(), nullptr);
}

} // namespace
