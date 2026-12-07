// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/gnu/foreign_class.hpp>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <latch>
#include <memory>
#include <span>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat::objc::gnu;
constexpr char name[] = "MCForeignNativeFixture";
struct Record
{
    Class isa;
};
Record guest_meta{}, guest{};
auto* const n = reinterpret_cast<Class>(&guest);
auto* const nm = reinterpret_cast<Class>(&guest_meta);
std::atomic<unsigned> destructions;

Class raw_isa(id obj)
{
    Class cls;
    std::memcpy(&cls, obj, sizeof(cls));
    return cls;
}

void set_number(id obj, SEL, int value)
{
    std::memcpy(reinterpret_cast<std::byte*>(obj) + sizeof(Class), &value, sizeof(value));
}

int adjusted(id obj, SEL, int amount)
{
    int value;
    std::memcpy(&value, reinterpret_cast<std::byte*>(obj) + sizeof(Class), sizeof(value));
    return value + amount;
}

void destruct(id obj, SEL)
{
    if (raw_isa(obj) != n)
    {
        std::_Exit(2);
    }
    ++destructions;
}

Class return_type(id obj, SEL)
{
    return raw_isa(obj);
}

Class prepare()
{
    const auto root = lookup_class("NSObject");
    if (!root)
    {
        return nullptr;
    }
    guest.isa = nm;
    guest_meta.isa = object_getClass(as_object(root));
    const auto cls = objc_allocateClassPair(root, name, 0);
    if (!cls || !class_addIvar(cls, "number", sizeof(int), 2, "i") ||
        !class_addMethod(cls, sel_registerName("setNumber:"), implementation(set_number),
                         "v20@0:8i16") ||
        !class_addMethod(cls, sel_registerName("adjustedBy:"), implementation(adjusted),
                         "i20@0:8i16") ||
        !class_addMethod(cls, sel_registerName(".cxx_destruct"), implementation(destruct),
                         "v16@0:8"))
    {
        return nullptr;
    }
    return cls;
}

Class registered()
{
    const auto cls = prepare();
    if (!cls || !maccompat_register_foreign(cls, n, nm))
    {
        std::_Exit(3);
    }
    return cls;
}

void exercise()
{
    const auto cls = prepare();
    ASSERT_NE(cls, nullptr);
    ASSERT_EQ(lookup_class(name), nullptr);
    ASSERT_EQ(maccompat_native_class(n), nullptr);
    const auto meta = object_getClass(as_object(cls));
    const auto root = lookup_class("NSObject");
    for (const auto other : {cls, meta, root, object_getClass(as_object(root))})
    {
        EXPECT_FALSE(maccompat_register_foreign(cls, other, nm));
        EXPECT_FALSE(maccompat_register_foreign(cls, n, other));
    }
    EXPECT_FALSE(maccompat_register_foreign(cls, nm, nm));
    guest.isa = root;
    EXPECT_FALSE(maccompat_register_foreign(cls, n, nm));
    guest.isa = nm;
    ASSERT_EQ(lookup_class(name), nullptr);

    std::atomic<unsigned> wins{}, attempts{};
    std::latch start(3);
    const auto publish = [&]
    {
        start.arrive_and_wait();
        if (maccompat_register_foreign(cls, n, nm))
        {
            ++wins;
        }
        ++attempts;
    };
    std::jthread one(publish), two(publish);
    start.arrive_and_wait();
    Class observed = nullptr;
    while (!(observed = lookup_class(name)) && attempts.load() < 2)
    {
        std::this_thread::yield();
    }
    if (!observed)
    {
        observed = lookup_class(name);
    }
    ASSERT_EQ(observed, cls);
    const auto obj = objc_alloc_init(observed);
    ASSERT_NE(obj, nullptr);
    ASSERT_EQ(raw_isa(obj), n);
    one.join();
    two.join();
    EXPECT_EQ(wins.load(), 1U);
    EXPECT_EQ(maccompat_native_class(n), cls);
    EXPECT_EQ(maccompat_native_class(nm), meta);
    EXPECT_EQ(maccompat_guest_class(cls), n);
    EXPECT_EQ(maccompat_guest_class(meta), nm);
    EXPECT_EQ(class_createInstance(n, 0), nullptr);
    EXPECT_EQ(class_createInstance(nm, 0), nullptr);
    EXPECT_EQ(class_createInstance(meta, 0), nullptr);
    EXPECT_EQ(class_createInstance(cls, 8), nullptr);
    EXPECT_EQ(maccompat_guest_class(root), nullptr);
    EXPECT_EQ(maccompat_native_class(cls), nullptr);
    EXPECT_EQ(class_getInstanceSize(cls), sizeof(Class) + sizeof(int));
    EXPECT_EQ(ivar_getOffset(class_getInstanceVariable(cls, "number")),
              static_cast<ptrdiff_t>(sizeof(Class)));
    EXPECT_EQ(object_getClass(obj), cls);
    EXPECT_EQ(message<Class>(obj, "class"), cls);
    EXPECT_EQ(maccompat_guest_class(message<Class>(as_object(cls), "class")), n);
    EXPECT_EQ(maccompat_guest_class(object_getClass(as_object(cls))), guest.isa);
    message<void>(obj, "setNumber:", 61);
    const auto send =
        reinterpret_cast<int (*)(id, SEL, int)>(reinterpret_cast<void (*)()>(objc_msgSend));
    EXPECT_EQ(send(obj, sel_registerName("adjustedBy:"), 12), 73);

    const auto array = message<id>(as_object(lookup_class("NSMutableArray")), "new");
    ASSERT_NE(array, nullptr);
    id weak = nullptr;
    ASSERT_EQ(objc_initWeak(&weak, obj), obj);
    message<void>(array, "addObject:", obj);
    objc_release(obj);
    ASSERT_EQ(message<id>(array, "lastObject"), obj);
    ASSERT_EQ(raw_isa(obj), n);

    constexpr unsigned workers = 4;
    std::latch retained(workers), go(1);
    std::vector<std::jthread> threads;
    for (unsigned i = 0; i < workers; ++i)
    {
        threads.emplace_back(
            [&]
            {
                const auto own = objc_retain(obj);
                retained.count_down();
                go.wait();
                for (unsigned j = 0; j < 1000; ++j)
                {
                    const auto loaded = objc_loadWeakRetained(&weak);
                    if (loaded != own || raw_isa(loaded) != n || object_getClass(loaded) != cls)
                    {
                        std::_Exit(4);
                    }
                    objc_release(loaded);
                }
                objc_release(own);
            });
    }
    retained.wait();
    objc_release(array);
    go.count_down();
    threads.clear();
    EXPECT_EQ(destructions.load(), 1U);
    EXPECT_EQ(objc_loadWeakRetained(&weak), nullptr);
    objc_destroyWeak(&weak);
    EXPECT_EQ(guest.isa, nm);
    EXPECT_EQ(objc_allocateClassPair(cls, "MCForeignUnsupportedChild", 0), nullptr);
    EXPECT_FALSE(class_addIvar(cls, "later", sizeof(int), 2, "i"));
    EXPECT_FALSE(
        class_addMethod(cls, sel_registerName("late:"), implementation(set_number), "v@:i"));
    auto method = class_getInstanceMethod(cls, sel_registerName("adjustedBy:"));
    EXPECT_EQ(method_setImplementation(method, implementation(adjusted)), nullptr);
    EXPECT_EQ(method_getImplementation(method), implementation(adjusted));
}

TEST(ForeignIsa, PublishesOnePreparedPairAndKeepsOneInstanceAcrossNativeOwners)
{
    EXPECT_EXIT(
        {
            exercise();
            std::_Exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "");
}

void check_returned_implementations()
{
    const auto cls = registered();
    const auto obj = objc_alloc_init(cls);
    ASSERT_NE(obj, nullptr);
    const auto class_selector = sel_registerName("class");
    const auto instance_class =
        message<Class (*)(id, SEL)>(as_object(cls), "instanceMethodForSelector:", class_selector);
    const auto class_class =
        message<Class (*)(id, SEL)>(as_object(cls), "methodForSelector:", class_selector);
    const auto member = sel_registerName("isMemberOfClass:");
    const auto is_member = message<BOOL (*)(id, SEL, Class)>(obj, "methodForSelector:", member);
    ASSERT_NE(instance_class, nullptr);
    ASSERT_NE(class_class, nullptr);
    ASSERT_NE(is_member, nullptr);

    EXPECT_EQ(instance_class(obj, class_selector), cls);
    EXPECT_EQ(class_class(as_object(cls), class_selector), cls);
    EXPECT_TRUE(is_member(obj, member, cls));
    EXPECT_FALSE(is_member(obj, member, lookup_class("NSObject")));
    EXPECT_EQ(raw_isa(obj), n);
    objc_release(obj);
}

TEST(ForeignIsa, SavedNativeImplementationsUseNativeClassArgumentsAndResults)
{
    EXPECT_EXIT(
        {
            check_returned_implementations();
            std::_Exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "");
}

bool contains_class(Class cls, bool use_copy)
{
    if (use_copy)
    {
        unsigned count = 0;
        const std::unique_ptr<Class[], decltype(&std::free)> classes{objc_copyClassList(&count),
                                                                     &std::free};
        return classes && std::ranges::contains(std::span(classes.get(), count), cls);
    }
    const int capacity = objc_getClassList(nullptr, 0);
    std::vector<Class> classes(static_cast<std::size_t>(capacity));
    const int count = objc_getClassList(classes.data(), capacity);
    return std::ranges::contains(std::span(classes).first(static_cast<std::size_t>(count)), cls);
}

void check_lists()
{
    const auto cls = prepare();
    ASSERT_NE(cls, nullptr);
    std::latch ready(2);
    std::atomic<bool> finished{};
    auto read = [&](bool use_copy)
    {
        EXPECT_FALSE(contains_class(cls, use_copy));
        ready.count_down();
        while (!finished.load() && !contains_class(cls, use_copy))
        {
            std::this_thread::yield();
        }
        EXPECT_TRUE(contains_class(cls, use_copy));
        const auto ivar = class_getInstanceVariable(cls, "number");
        ASSERT_NE(ivar, nullptr);
        EXPECT_EQ(ivar_getOffset(ivar), static_cast<ptrdiff_t>(sizeof(Class)));
        EXPECT_EQ(maccompat_guest_class(cls), n);
        EXPECT_EQ(maccompat_native_class(nm), object_getClass(as_object(cls)));
    };
    std::jthread copy(read, true), fill(read, false);
    ready.wait();
    EXPECT_TRUE(maccompat_register_foreign(cls, n, nm));
    finished.store(true);
}

TEST(ForeignIsa, BothNativeClassListsObserveTheCompletedPair)
{
    EXPECT_EXIT(
        {
            check_lists();
            std::_Exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "");
}

Class lookup_from_another_thread(const char* requested)
{
    if (std::strcmp(requested, "MCForeignMiss") != 0)
    {
        return nullptr;
    }
    Class result = nullptr;
    std::jthread worker(
        [&]
        {
            result = lookup_class(name);
        });
    worker.join();
    return result;
}

TEST(ForeignIsa, NameMissHookRunsOutsideTheClassTableReaderLock)
{
    EXPECT_EXIT(
        {
            const auto cls = registered();
            _objc_lookup_class = &lookup_from_another_thread;
            const auto result = objc_getClass("MCForeignMiss");
            std::_Exit(result == as_object(cls) ? 0 : 1);
        },
        ::testing::ExitedWithCode(0), "");
}

TEST(ForeignIsa, RejectsRawGuestClassInBothNativeMessengerForms)
{
    EXPECT_EXIT(
        {
            registered();
            message<Class>(as_object(n), "class");
        },
        ::testing::KilledBySignal(SIGABRT), "guest class receiver");
    EXPECT_EXIT(
        {
            registered();
            reinterpret_cast<Class (*)(id, SEL)>(reinterpret_cast<void (*)()>(objc_msgSend))(
                as_object(n), sel_registerName("class"));
        },
        ::testing::KilledBySignal(SIGABRT), "guest class receiver");
}

id instance_after_unmatched_sync_exit()
{
    const auto obj = objc_alloc_init(registered());
    if (objc_sync_exit(obj) == 0 || raw_isa(obj) != n)
    {
        std::_Exit(1);
    }
    return obj;
}

TEST(ForeignIsa, RejectsReplacingAnInstanceIsaOrInstallingAHiddenClass)
{
    EXPECT_EXIT(
        {
            const auto obj = objc_alloc_init(registered());
            object_setClass(obj, lookup_class("NSObject"));
        },
        ::testing::KilledBySignal(SIGABRT), "");
    EXPECT_EXIT(
        {
            const auto obj = objc_alloc_init(registered());
            objc_setAssociatedObject(obj, &guest, obj, OBJC_ASSOCIATION_ASSIGN);
        },
        ::testing::KilledBySignal(SIGABRT), "");
    EXPECT_EXIT(
        {
            objc_release(instance_after_unmatched_sync_exit());
            std::_Exit(0);
        },
        ::testing::ExitedWithCode(0), "");
    EXPECT_EXIT(
        { objc_sync_enter(instance_after_unmatched_sync_exit()); },
        ::testing::KilledBySignal(SIGABRT), "");
}

TEST(ForeignIsa, RejectsUnpreparedPairsAndUnsupportedMethodBoundariesBeforePublication)
{
    EXPECT_EXIT(
        {
            auto root = lookup_class("NSObject");
            auto empty = objc_allocateClassPair(root, "MCUnprepared", 0);
            guest.isa = nm;
            guest_meta.isa = object_getClass(as_object(root));
            EXPECT_FALSE(maccompat_register_foreign(empty, n, nm));
            EXPECT_EQ(lookup_class("MCUnprepared"), nullptr);

            const auto cls = prepare();
            EXPECT_TRUE(class_addMethod(cls, sel_registerName("guestType"),
                                        implementation(return_type), "#@:"));
            EXPECT_FALSE(maccompat_register_foreign(cls, n, nm));
            EXPECT_EQ(lookup_class(name), nullptr);
            EXPECT_EQ(maccompat_native_class(n), nullptr);
            std::_Exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "");
    EXPECT_EXIT(
        {
            const auto cls = prepare();
            EXPECT_TRUE(class_addMethod(cls, sel_registerName(".cxx_construct"),
                                        implementation(set_number), "v@:i"));
            EXPECT_FALSE(maccompat_register_foreign(cls, n, nm));
            EXPECT_EQ(lookup_class(name), nullptr);
            EXPECT_EQ(maccompat_native_class(n), nullptr);
            std::_Exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "");
    EXPECT_EXIT(
        {
            const auto cls = prepare();
            EXPECT_TRUE(class_addMethod(object_getClass(as_object(cls)),
                                        sel_registerName("adjustedBy:"), implementation(adjusted),
                                        "i@:i"));
            EXPECT_FALSE(maccompat_register_foreign(cls, n, nm));
            EXPECT_EQ(lookup_class(name), nullptr);
            std::_Exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "");
}

TEST(ForeignIsa, NativeMethodMissDoesNotForwardToAnotherReceiver)
{
    EXPECT_EXIT(
        {
            const auto cls = registered();
            const auto obj = objc_alloc_init(cls);
            try
            {
                message<void>(obj, "mcMissingForeignMethod");
            }
            catch (...)
            {
                const bool intact = raw_isa(obj) == n && object_getClass(obj) == cls;
                objc_release(obj);
                std::_Exit(intact ? 0 : 1);
            }
            std::_Exit(2);
        },
        ::testing::ExitedWithCode(0), "");
}
} // namespace
