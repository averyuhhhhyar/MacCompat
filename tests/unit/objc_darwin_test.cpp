// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/darwin.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace
{

using namespace logic_compat::objc::darwin;
using Bool = signed char;

struct Quad
{
    long a, b, c, d;
    bool operator==(const Quad&) const = default;
};

struct Super
{
    Id receiver;
    Class current;
};

template <typename Result, typename... Arguments>
Result send_super(Id receiver, Class current, Sel selector, Arguments... arguments)
{
    Super super{receiver, current};
    using Function = Result (*)(Super*, Sel, Arguments...);
    return reinterpret_cast<Function>(&logic_compat_objc_msgSendSuper2)(&super, selector,
                                                                        arguments...);
}

template <typename Function> Function* libobjc(std::string_view name)
{
    const auto symbols = libobjc_symbols();
    const auto symbol = std::ranges::find(symbols, name, &logic_compat::macho::HostSymbol::name);
    EXPECT_NE(symbol, symbols.end()) << name;
    return reinterpret_cast<Function*>(symbol->address);
}

// A host class with one long ivar after NSObject's isa.
namespace counter
{

ClassPair pair;
ClassPair derived_pair;
std::atomic<int> deallocated;
std::atomic<int> destructed;
std::vector<std::string> initialized;

long& value(Id self)
{
    return *reinterpret_cast<long*>(reinterpret_cast<char*>(self) + ivar_offset(nsobject_class()));
}

long get(Id self, Sel)
{
    return value(self);
}

void add(Id self, Sel, long amount)
{
    value(self) += amount;
}

long answer(Class, Sel)
{
    return 42;
}

Quad quad(Id self, Sel, long step)
{
    const auto base = value(self);
    return {base, base + step, base + 2 * step, base + 3 * step};
}

double scale(Id self, Sel, double factor, long count, double term)
{
    return factor * static_cast<double>(count) + term + static_cast<double>(value(self));
}

long double extended(Id self, Sel)
{
    return static_cast<long double>(value(self)) + 0.5L;
}

long many(Id, Sel, long a, long b, long c, long d, long e, long f, long g)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g;
}

void dealloc(Id self, Sel selector)
{
    ++deallocated;
    send_super<void>(self, &pair.cls, selector);
}

void destruct(Id, Sel)
{
    ++destructed;
}

void initialize(Class self, Sel)
{
    initialized.emplace_back(class_name(self));
}

long derived_get(Id self, Sel selector)
{
    return send_super<long>(self, &derived_pair.cls, selector) + 1000;
}

Quad derived_quad(Id self, Sel selector, long step)
{
    Super super{self, &derived_pair.cls};
    using Function = Quad (*)(Super*, Sel, long);
    auto result =
        reinterpret_cast<Function>(&logic_compat_objc_msgSendSuper2_stret)(&super, selector, step);
    result.d = -1;
    return result;
}

Class base()
{
    static const Class cls = []
    {
        const std::array instance_methods{
            MethodSpec{"value", "q16@0:8", imp(&get)},
            MethodSpec{"add:", "v24@0:8q16", imp(&add)},
            MethodSpec{"quad:", "{Quad=qqqq}24@0:8q16", imp(&quad)},
            MethodSpec{"scale:by:plus:", "d40@0:8d16q24d32", imp(&scale)},
            MethodSpec{"extended", "D16@0:8", imp(&extended)},
            MethodSpec{"many:::::::", "q72@0:8q16q24q32q40q48q56q64", imp(&many)},
            MethodSpec{"dealloc", "v16@0:8", imp(&dealloc)},
            MethodSpec{".cxx_destruct", "v16@0:8", imp(&destruct)},
        };
        const std::array class_methods{
            MethodSpec{"answer", "q16@0:8", imp(&answer)},
            MethodSpec{"initialize", "v16@0:8", imp(&initialize)},
        };
        return define_class(pair, "MCCounter", nsobject_class(), sizeof(long), instance_methods,
                            class_methods);
    }();
    return cls;
}

Class derived()
{
    static const Class cls = []
    {
        const std::array instance_methods{
            MethodSpec{"value", "q16@0:8", imp(&derived_get)},
            MethodSpec{"quad:", "{Quad=qqqq}24@0:8q16", imp(&derived_quad)},
        };
        return define_class(derived_pair, "MCDerivedCounter", base(), 0, instance_methods, {});
    }();
    return cls;
}

Id make(Class cls)
{
    const auto object = send<Id>(reinterpret_cast<Id>(cls), sel_register("alloc"));
    return send<Id>(object, sel_register("init"));
}

} // namespace counter

Id object_of(Class cls)
{
    return reinterpret_cast<Id>(cls);
}

TEST(ObjcDarwin, InternsSelectorsAndFindsClassesByName)
{
    const std::string spelled = std::string("val") + "ue";
    EXPECT_EQ(sel_register("value"), sel_register(spelled));
    EXPECT_NE(sel_register("value"), sel_register("value:"));
    EXPECT_STREQ(sel_register(spelled), "value");
    EXPECT_EQ(lookup_class("NSObject"), nsobject_class());
    EXPECT_EQ(lookup_class("MCCounter"), counter::base());
    EXPECT_EQ(lookup_class("MCMissing"), nullptr);
    EXPECT_TRUE(is_class(nsobject_class()));
    EXPECT_TRUE(is_class(nsobject_class()->isa));
    EXPECT_FALSE(is_class(&counter::deallocated));
    EXPECT_STREQ(class_name(counter::base()), "MCCounter");
    EXPECT_EQ(instance_size(nsobject_class()), 8);
    EXPECT_EQ(instance_size(counter::base()), 16);
}

TEST(ObjcDarwin, RootClassObjectsUseTheDarwinLinks)
{
    const auto root = nsobject_class();
    const auto cls = counter::base();
    EXPECT_EQ(root->superclass, nullptr);
    EXPECT_EQ(root->isa->isa, root->isa);
    EXPECT_EQ(root->isa->superclass, root);
    EXPECT_EQ(cls->superclass, root);
    EXPECT_EQ(cls->isa->superclass, root->isa);
    EXPECT_EQ(cls->isa->isa, root->isa);
}

TEST(ObjcDarwin, DispatchesInstanceClassAndInheritedMethods)
{
    const auto cls = counter::base();
    const auto object = counter::make(cls);
    ASSERT_NE(object, nullptr);
    EXPECT_EQ(object->isa, cls);
    send<void>(object, sel_register("add:"), 5L);
    send<void>(object, sel_register("add:"), 7L);
    EXPECT_EQ(send<long>(object, sel_register("value")), 12);
    EXPECT_EQ(send<long>(object_of(cls), sel_register("answer")), 42);
    EXPECT_EQ(send<Class>(object, sel_register("class")), cls);
    EXPECT_EQ(send<Class>(object_of(cls), sel_register("class")), cls);
    EXPECT_EQ(send<Class>(object, sel_register("superclass")), nsobject_class());
    EXPECT_TRUE(send<Bool>(object, sel_register("isKindOfClass:"), nsobject_class()));
    EXPECT_FALSE(send<Bool>(object, sel_register("isMemberOfClass:"), nsobject_class()));
    EXPECT_TRUE(send<Bool>(object, sel_register("respondsToSelector:"), sel_register("add:")));
    EXPECT_FALSE(send<Bool>(object, sel_register("respondsToSelector:"), sel_register("answer")));
    // A class object answers both its class methods and the root's instance methods.
    EXPECT_TRUE(
        send<Bool>(object_of(cls), sel_register("respondsToSelector:"), sel_register("answer")));
    EXPECT_TRUE(send<Bool>(object_of(cls), sel_register("isKindOfClass:"), nsobject_class()->isa));
    EXPECT_EQ(send<Id>(object, sel_register("performSelector:"), sel_register("self")), object);
    release(object);
}

TEST(ObjcDarwin, PreservesStructFloatingAndStackArguments)
{
    const auto object = counter::make(counter::base());
    send<void>(object, sel_register("add:"), 3L);
    using QuadSend = Quad (*)(Id, Sel, long);
    EXPECT_EQ(reinterpret_cast<QuadSend>(&logic_compat_objc_msgSend_stret)(
                  object, sel_register("quad:"), 4),
              (Quad{3, 7, 11, 15}));
    EXPECT_EQ(send<double>(object, sel_register("scale:by:plus:"), 1.5, 4L, 0.25), 9.25);
    using ExtendedSend = long double (*)(Id, Sel);
    EXPECT_EQ(reinterpret_cast<ExtendedSend>(&logic_compat_objc_msgSend_fpret)(
                  object, sel_register("extended")),
              3.5L);
    EXPECT_EQ((send<long>(object, sel_register("many:::::::"), 1L, 2L, 3L, 4L, 5L, 6L, 7L)), 140);
    release(object);
}

TEST(ObjcDarwin, NilReceiversReturnZeroAndLeaveStructStorageAlone)
{
    EXPECT_EQ(send<long>(nullptr, sel_register("value")), 0);
    EXPECT_EQ(send<Id>(nullptr, sel_register("self")), nullptr);
    EXPECT_EQ(send<double>(nullptr, sel_register("scale:by:plus:"), 2.0, 2L, 2.0), 0.0);
    using ExtendedSend = long double (*)(Id, Sel);
    EXPECT_EQ(reinterpret_cast<ExtendedSend>(&logic_compat_objc_msgSend_fpret)(
                  nullptr, sel_register("extended")),
              0.0L);
    Quad storage{1, 2, 3, 4};
    using QuadSend = void (*)(Quad*, Id, Sel, long);
    reinterpret_cast<QuadSend>(&logic_compat_objc_msgSend_stret)(&storage, nullptr,
                                                                 sel_register("quad:"), 9);
    EXPECT_EQ(storage, (Quad{1, 2, 3, 4}));
    EXPECT_EQ(retain(nullptr), nullptr);
    release(nullptr);
    EXPECT_EQ(autorelease(nullptr), nullptr);
}

TEST(ObjcDarwin, SuperSendsStartAboveTheCallingClass)
{
    const auto object = counter::make(counter::derived());
    send<void>(object, sel_register("add:"), 5L);
    EXPECT_EQ(send<long>(object, sel_register("value")), 1005);
    using QuadSend = Quad (*)(Id, Sel, long);
    EXPECT_EQ(reinterpret_cast<QuadSend>(&logic_compat_objc_msgSend_stret)(
                  object, sel_register("quad:"), 1),
              (Quad{5, 6, 7, -1}));
    EXPECT_TRUE(is_kind_of(object->isa, counter::base()));
    EXPECT_FALSE(is_kind_of(counter::base(), counter::derived()));
    release(object);
}

TEST(ObjcDarwin, InitializeRunsOncePerClassSuperclassFirst)
{
    release(counter::make(counter::derived()));
    release(counter::make(counter::base()));
    release(counter::make(counter::derived()));
    // The subclass has no +initialize of its own, so the inherited one runs for it.
    const auto& order = counter::initialized;
    const auto base = std::ranges::find(order, "MCCounter");
    const auto derived = std::ranges::find(order, "MCDerivedCounter");
    EXPECT_EQ(std::ranges::count(order, "MCCounter"), 1);
    EXPECT_EQ(std::ranges::count(order, "MCDerivedCounter"), 1);
    EXPECT_LT(base, derived);
}

TEST(ObjcDarwin, RetainReleaseAndPoolsDeallocateExactlyOnce)
{
    const auto before = counter::deallocated.load();
    const auto destructed = counter::destructed.load();
    const auto object = counter::make(counter::base());
    const auto retain_count = sel_register("retainCount");
    EXPECT_EQ(send<unsigned long>(object, retain_count), 1);
    EXPECT_EQ(retain(object), object);
    EXPECT_EQ(send<unsigned long>(object, retain_count), 2);
    release(object);
    EXPECT_EQ(counter::deallocated, before);

    const auto outer = pool_push();
    EXPECT_EQ(autorelease(retain(object)), object);
    const auto inner = pool_push();
    EXPECT_EQ(autorelease(retain(object)), object);
    const auto second = counter::make(counter::derived());
    autorelease(second);
    EXPECT_EQ(send<unsigned long>(object, retain_count), 3);
    pool_pop(inner);
    EXPECT_EQ(send<unsigned long>(object, retain_count), 2);
    EXPECT_EQ(counter::deallocated, before + 1);
    // Popping an outer pool drains a younger pool left open.
    static_cast<void>(pool_push());
    autorelease(retain(object));
    pool_pop(outer);
    EXPECT_EQ(send<unsigned long>(object, retain_count), 1);
    release(object);
    EXPECT_EQ(counter::deallocated, before + 2);
    EXPECT_EQ(counter::destructed, destructed + 2);

    // Class objects ignore ownership messages.
    const auto cls = object_of(counter::base());
    EXPECT_EQ(retain(cls), cls);
    release(cls);
    release(cls);
    EXPECT_EQ(autorelease(cls), cls);
    EXPECT_EQ(lookup_class("MCCounter"), counter::base());
}

TEST(ObjcDarwin, AnAutoreleaseOutsideAnyPoolIsDrainedAtThreadExit)
{
    const auto before = counter::deallocated.load();
    std::thread(
        []
        {
            autorelease(counter::make(counter::base()));
        })
        .join();
    EXPECT_EQ(counter::deallocated, before + 1);
}

TEST(ObjcDarwin, PropertyAccessorsRetainCopyAndRelease)
{
    static ClassPair pair;
    static std::atomic<int> copies;
    constexpr auto copy = [](Id self, Sel, void*) -> Id
    {
        ++copies;
        return retain(self);
    };
    const std::array methods{MethodSpec{"copyWithZone:", "@24@0:8^v16", imp(+copy)}};
    const auto holder_class =
        define_class(pair, "MCHolder", counter::base(), sizeof(Id), methods, {});
    const auto offset = static_cast<std::ptrdiff_t>(ivar_offset(counter::base()));
    const auto holder = counter::make(holder_class);
    const auto value = counter::make(counter::base());
    const auto retain_count = sel_register("retainCount");
    const auto before = counter::deallocated.load();

    const auto set_atomic = libobjc<void(Id, Sel, Id, std::ptrdiff_t)>("_objc_setProperty_atomic");
    const auto set_copy =
        libobjc<void(Id, Sel, Id, std::ptrdiff_t)>("_objc_setProperty_nonatomic_copy");
    const auto get = libobjc<Id(Id, Sel, std::ptrdiff_t, Bool)>("_objc_getProperty");
    set_atomic(holder, nullptr, value, offset);
    EXPECT_EQ(send<unsigned long>(value, retain_count), 2);
    EXPECT_EQ(get(holder, nullptr, offset, false), value);
    const auto pool = pool_push();
    EXPECT_EQ(get(holder, nullptr, offset, true), value);
    EXPECT_EQ(send<unsigned long>(value, retain_count), 3);
    pool_pop(pool);
    EXPECT_EQ(send<unsigned long>(value, retain_count), 2);

    set_copy(holder, nullptr, holder, offset);
    EXPECT_EQ(copies, 1);
    EXPECT_EQ(send<unsigned long>(value, retain_count), 1);
    EXPECT_EQ(send<unsigned long>(holder, retain_count), 2);
    set_atomic(holder, nullptr, nullptr, offset);
    EXPECT_EQ(send<unsigned long>(holder, retain_count), 1);

    Id slot = nullptr;
    const auto store_strong = libobjc<void(Id*, Id)>("_objc_storeStrong");
    store_strong(&slot, value);
    store_strong(&slot, value);
    EXPECT_EQ(send<unsigned long>(value, retain_count), 2);
    store_strong(&slot, nullptr);
    release(value);
    release(holder);
    EXPECT_EQ(counter::deallocated, before + 2);
}

TEST(ObjcDarwin, OptimizedEntryPointsDispatchTheOrdinaryMessages)
{
    const auto cls = counter::base();
    const auto object = libobjc<Id(Class)>("_objc_alloc_init")(cls);
    ASSERT_NE(object, nullptr);
    EXPECT_EQ(libobjc<Class(Id)>("_objc_opt_class")(object), cls);
    EXPECT_EQ(libobjc<Class(Id)>("_objc_opt_class")(nullptr), nullptr);
    EXPECT_TRUE(libobjc<Bool(Id, Class)>("_objc_opt_isKindOfClass")(object, nsobject_class()));
    EXPECT_FALSE(libobjc<Bool(Id, Class)>("_objc_opt_isKindOfClass")(nullptr, nsobject_class()));
    EXPECT_TRUE(
        libobjc<Bool(Id, Sel)>("_objc_opt_respondsToSelector")(object, sel_register("value")));
    EXPECT_EQ(libobjc<Class(const char*)>("_objc_getClass")("MCCounter"), cls);
    EXPECT_EQ(libobjc<Class(Id)>("_object_getClass")(object), cls);
    EXPECT_EQ(libobjc<Sel(const char*)>("_sel_registerName")("value"), sel_register("value"));
    EXPECT_STREQ(libobjc<const char*(Class)>("_class_getName")(cls), "MCCounter");
    const auto retained = libobjc<Id(Id)>("_objc_retainAutoreleasedReturnValue")(object);
    EXPECT_EQ(retained, object);
    release(retained);
    release(object);
    const auto fresh = libobjc<Id(Class)>("_objc_opt_new")(cls);
    EXPECT_EQ(fresh->isa, cls);
    release(fresh);
    EXPECT_EQ(libobjc<Id(Class)>("_objc_alloc")(nullptr), nullptr);
}

TEST(ObjcDarwin, CategoryStyleMethodsReplaceCachedImplementations)
{
    static ClassPair pair;
    constexpr auto one = [](Id, Sel) -> long
    {
        return 1;
    };
    constexpr auto two = [](Id, Sel) -> long
    {
        return 2;
    };
    const std::array original{MethodSpec{"number", "q16@0:8", imp(+one)}};
    const auto cls = define_class(pair, "MCReplaced", nsobject_class(), 0, original, {});
    const auto object = counter::make(cls);
    EXPECT_EQ(send<long>(object, sel_register("number")), 1);
    const std::array replacement{MethodSpec{"number", "q16@0:8", imp(+two)}};
    add_methods(cls, replacement, replacement);
    EXPECT_EQ(send<long>(object, sel_register("number")), 2);
    EXPECT_EQ(send<long>(object_of(cls), sel_register("number")), 2);
    EXPECT_EQ(method_implementation(cls, sel_register("number")), imp(+two));
    EXPECT_EQ(method_implementation(cls, sel_register("absent")), nullptr);
    release(object);
}

TEST(ObjcDarwin, ConcurrentSendsAndOwnershipAreSerializedByTheRuntime)
{
    static ClassPair pair;
    static std::atomic<int> initializations;
    constexpr auto initialize = [](Class, Sel)
    {
        ++initializations;
        std::this_thread::yield();
    };
    const std::array class_methods{MethodSpec{"initialize", "v16@0:8", imp(+initialize)}};
    const auto cls = define_class(pair, "MCShared", counter::base(), 0, {}, class_methods);
    const auto before = counter::deallocated.load();
    const auto shared = create_instance(cls);
    std::vector<std::thread> threads;
    for (int thread = 0; thread < 4; ++thread)
    {
        threads.emplace_back(
            [&]
            {
                const auto pool = pool_push();
                for (int round = 0; round < 500; ++round)
                {
                    autorelease(retain(shared));
                    EXPECT_EQ(send<long>(object_of(cls), sel_register("answer")), 42);
                    release(counter::make(cls));
                }
                pool_pop(pool);
            });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(initializations, 1);
    EXPECT_EQ(send<unsigned long>(shared, sel_register("retainCount")), 1);
    release(shared);
    EXPECT_EQ(counter::deallocated, before + 2001);
}

TEST(ObjcDarwinDeathTest, ReportsTheClassAndSelectorOfAnUnimplementedMessage)
{
    const auto object = counter::make(counter::base());
    EXPECT_DEATH(send<void>(object, sel_register("bogus:")),
                 "-\\[MCCounter bogus:\\]: unrecognized selector sent to instance");
    EXPECT_DEATH(send<void>(object_of(counter::base()), sel_register("bogus")),
                 "\\+\\[MCCounter bogus\\]: unrecognized selector sent to class");
    EXPECT_DEATH(pool_pop(nullptr), "autorelease pool token is invalid");
    EXPECT_DEATH(static_cast<void>(define_class(counter::pair, "MCCounter", nullptr, 0, {}, {})),
                 "cannot define class MCCounter");
    EXPECT_DEATH(static_cast<void>(create_instance(counter::base()->isa)),
                 "cannot instantiate metaclass MCCounter");
    release(object);
}

} // namespace
