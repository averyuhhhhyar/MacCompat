// SPDX-License-Identifier: GPL-3.0-or-later
// GCC-compiled C++ drives the vendored GNUstep Foundation purely through the
// runtime's C API, which is how the Apple-ABI guest adapter reaches it.
#include <logic_compat/objc/gnu/runtime_api.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

namespace
{

struct NSRange
{
    unsigned long location;
    unsigned long length;
};

template <typename Function> Function* typed(IMP implementation)
{
    return reinterpret_cast<Function*>(reinterpret_cast<void (*)()>(implementation));
}

template <typename Function> IMP untyped(Function* function)
{
    return reinterpret_cast<IMP>(reinterpret_cast<void (*)()>(function));
}

template <typename Result, typename... Arguments>
Result send(id receiver, const char* selector, Arguments... arguments)
{
    const SEL name = sel_registerName(selector);
    return typed<Result(id, SEL, Arguments...)>(objc_msg_lookup(receiver, name))(receiver, name,
                                                                                 arguments...);
}

id class_object(const char* name)
{
    return logic_compat::objc::gnu::as_object(logic_compat::objc::gnu::lookup_class(name));
}

std::string text(id string)
{
    return send<const char*>(string, "UTF8String");
}

class GnustepFoundation : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        pool_ = send<id>(send<id>(class_object("NSAutoreleasePool"), "alloc"), "init");
    }

    void TearDown() override
    {
        send<void>(pool_, "drain");
    }

    id pool_ = nullptr;
};

// The message sequence of the independent launcher's delegate method.
TEST_F(GnustepFoundation, ServesTheLaunchersPathComputation)
{
    const id path = send<id>(class_object("NSString"), "stringWithUTF8String:",
                             "/Applications/Example.app/Contents/Library/LoginItems/Helper.app");
    const id components = send<id>(path, "pathComponents");
    const auto count = send<unsigned long>(components, "count");
    ASSERT_EQ(count, 7);
    EXPECT_EQ(text(send<id>(components, "objectAtIndex:", 0UL)), "/");
    const id leading = send<id>(components, "subarrayWithRange:", NSRange{0, count - 4});
    const id joined = send<id>(class_object("NSString"), "pathWithComponents:", leading);
    EXPECT_EQ(text(joined), "/Applications/Example.app");

    const id bundle = send<id>(class_object("NSBundle"), "mainBundle");
    ASSERT_NE(bundle, nullptr);
    EXPECT_TRUE(
        send<BOOL>(send<id>(bundle, "bundlePath"), "isKindOfClass:", class_object("NSString")));
}

int deallocated;

void set_token(id self, SEL, long token)
{
    *reinterpret_cast<long*>(reinterpret_cast<char*>(self) + 8) = token;
}

long token(id self, SEL)
{
    return *reinterpret_cast<long*>(reinterpret_cast<char*>(self) + 8);
}

void dealloc(id self, SEL name)
{
    ++deallocated;
    const auto inherited =
        class_getMethodImplementation(logic_compat::objc::gnu::lookup_class("NSObject"), name);
    typed<void(id, SEL)>(inherited)(self, name);
}

// A guest class would be registered this way from its compiled metadata.
TEST_F(GnustepFoundation, ARuntimeCreatedSubclassIsAnOrdinaryFoundationObject)
{
    const Class created = objc_allocateClassPair(logic_compat::objc::gnu::lookup_class("NSObject"),
                                                 "MCProbeDelegate", 0);
    ASSERT_NE(created, nullptr);
    ASSERT_TRUE(class_addIvar(created, "_token", sizeof(long), 3, "q"));
    ASSERT_TRUE(
        class_addMethod(created, sel_registerName("setToken:"), untyped(&set_token), "v24@0:8q16"));
    ASSERT_TRUE(class_addMethod(created, sel_registerName("token"), untyped(&token), "q16@0:8"));
    ASSERT_TRUE(
        class_addMethod(created, sel_registerName("dealloc"), untyped(&dealloc), "v16@0:8"));
    objc_registerClassPair(created);

    EXPECT_EQ(logic_compat::objc::gnu::lookup_class("MCProbeDelegate"), created);
    EXPECT_EQ(class_getInstanceSize(created), 16);
    EXPECT_EQ(ivar_getOffset(class_getInstanceVariable(created, "_token")), 8);
    const id object = send<id>(send<id>(reinterpret_cast<id>(created), "alloc"), "init");
    ASSERT_NE(object, nullptr);
    EXPECT_EQ(object_getClass(object), created);
    send<void>(object, "setToken:", 77L);
    EXPECT_EQ(send<long>(object, "token"), 77);
    EXPECT_TRUE(send<BOOL>(object, "isKindOfClass:", class_object("NSObject")));
    EXPECT_TRUE(send<BOOL>(object, "respondsToSelector:", sel_registerName("token")));
    EXPECT_FALSE(send<BOOL>(object, "respondsToSelector:", sel_registerName("missing")));

    // Foundation collections retain it and its lifetime follows their rules.
    const id array = send<id>(class_object("NSArray"), "arrayWithObject:", object);
    EXPECT_EQ(send<unsigned long>(object, "retainCount"), 2);
    send<void>(object, "release");
    EXPECT_EQ(deallocated, 0);
    EXPECT_EQ(send<id>(array, "lastObject"), object);
    const id inner = send<id>(send<id>(class_object("NSAutoreleasePool"), "alloc"), "init");
    send<id>(send<id>(object, "retain"), "autorelease");
    send<void>(inner, "drain");
    EXPECT_EQ(deallocated, 0);
    send<void>(pool_, "drain");
    pool_ = send<id>(send<id>(class_object("NSAutoreleasePool"), "alloc"), "init");
    EXPECT_EQ(deallocated, 1);
}

TEST_F(GnustepFoundation, ExposesItsClassesByNameForASymbolTable)
{
    const int count = objc_getClassList(nullptr, 0);
    std::vector<Class> classes(static_cast<std::size_t>(count));
    objc_getClassList(classes.data(), count);
    std::vector<std::string_view> names;
    for (const auto cls : classes)
    {
        names.emplace_back(class_getName(cls));
    }
    RecordProperty("class_count", count);
    EXPECT_GT(count, 300);
    for (const std::string_view expected :
         {"NSObject", "NSString", "NSArray", "NSDictionary", "NSBundle", "NSNotificationCenter",
          "NSUserDefaults", "NSRunLoop", "NSKeyedUnarchiver", "NSFileManager", "NSThread"})
    {
        EXPECT_NE(std::ranges::find(names, expected), names.end()) << expected;
    }
}

} // namespace
