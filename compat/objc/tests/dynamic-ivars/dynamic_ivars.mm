// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/NSObject.h>
#include <objc/runtime.h>

#include <ivar.h>

#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>
#include <string>

@interface MCDeclaredIvarOwner : NSObject
{
  @public
    __weak id weakField;
    __strong id strongField;
}
@end
@implementation MCDeclaredIvarOwner
@end

namespace
{
std::string test_class_name(const char* base_name)
{
    static unsigned sequence = 0;
    return base_name + std::to_string(++sequence);
}

TEST(DynamicIvars, RecordsBothInitialAndAppendedFields)
{
    @autoreleasepool
    {
        Class cls = objc_allocateClassPair([NSObject class],
                                           test_class_name("MCUnqualifiedIvarOwner").c_str(), 0);
        ASSERT_NE(cls, Nil);
        ASSERT_TRUE(class_addIvar(cls, "first", sizeof(id), 3, "@"));
        ASSERT_TRUE(class_addIvar(cls, "tag", 1, 0, "c"));
        ASSERT_TRUE(class_addIvar(cls, "last", sizeof(id), 3, "@"));
        objc_registerClassPair(cls);

        Ivar first = class_getInstanceVariable(cls, "first");
        Ivar last = class_getInstanceVariable(cls, "last");
        id owner = [cls new];
        ASSERT_NE(owner, nil);
        ASSERT_NE(first, nullptr);
        ASSERT_NE(last, nullptr);
        Ivar tag = class_getInstanceVariable(cls, "tag");
        ASSERT_NE(tag, nullptr);
        EXPECT_EQ(tag->size, 1U);
        EXPECT_EQ(ivarGetAlign(tag), 1U);
        EXPECT_EQ(ivar_getOffset(first),
                  static_cast<ptrdiff_t>(class_getInstanceSize([NSObject class])));
        EXPECT_EQ(ivar_getOffset(last),
                  ivar_getOffset(first) + 2 * static_cast<ptrdiff_t>(sizeof(id)));
        for (Ivar field : {first, last})
        {
            // Size and encoded alignment aren't exposed by the public reflection API.
            EXPECT_EQ(field->size, sizeof(id));
            EXPECT_EQ(ivarGetAlign(field), alignof(id));
            EXPECT_EQ(ivarGetOwnership(field), ownership_invalid);
            __weak id witness;
            @autoreleasepool
            {
                id value = [NSObject new];
                witness = value;
                object_setIvar(owner, field, value);
                EXPECT_EQ(object_getIvar(owner, field), value);
                void* direct = nullptr;
                std::memcpy(&direct,
                            static_cast<char*>((__bridge void*)owner) + ivar_getOffset(field),
                            sizeof(direct));
                EXPECT_EQ(direct, (__bridge void*)value);
            }
            EXPECT_EQ(witness, nil);
            object_setIvar(owner, field, nil);
        }
    }
}

TEST(DynamicIvars, RejectedAdditionsLeaveTheLayoutIntact)
{
    Class cls =
        objc_allocateClassPair([NSObject class], test_class_name("MCRejectedIvarOwner").c_str(), 0);
    ASSERT_NE(cls, Nil);
    ASSERT_TRUE(class_addIvar(cls, "original", 1, 0, "c"));
    const size_t size_before = class_getInstanceSize(cls);
    EXPECT_FALSE(class_addIvar(cls, "original", 1, 0, "c"));
    EXPECT_FALSE(class_addIvar(cls, "tooLarge", size_t{UINT32_MAX} + 1, 0, "?"));
    EXPECT_FALSE(class_addIvar(cls, "tooAligned", sizeof(id), 31, "@"));
    EXPECT_EQ(class_getInstanceSize(cls), size_before);
    EXPECT_EQ(class_getInstanceVariable(cls, "tooLarge"), nullptr);
    EXPECT_EQ(class_getInstanceVariable(cls, "tooAligned"), nullptr);
    ASSERT_TRUE(class_addIvar(cls, "next", 1, 0, "c"));
    objc_registerClassPair(cls);
    Ivar next = class_getInstanceVariable(cls, "next");
    ASSERT_NE(next, nullptr);
    EXPECT_EQ(ivar_getOffset(next), static_cast<ptrdiff_t>(size_before));
}

TEST(DynamicIvars, PreservesInheritedCompilerDeclaredOwnership)
{
    @autoreleasepool
    {
        Class cls = objc_allocateClassPair([MCDeclaredIvarOwner class],
                                           test_class_name("MCDeclaredIvarChild").c_str(), 0);
        ASSERT_NE(cls, Nil);
        ASSERT_TRUE(class_addIvar(cls, "extra", sizeof(id), 3, "@"));
        objc_registerClassPair(cls);
        MCDeclaredIvarOwner* owner = [cls new];
        Ivar weak = class_getInstanceVariable(cls, "weakField");
        Ivar strong = class_getInstanceVariable(cls, "strongField");
        ASSERT_NE(weak, nullptr);
        ASSERT_NE(strong, nullptr);
        __weak id witness;
        @autoreleasepool
        {
            id value = [NSObject new];
            witness = value;
            object_setIvar(owner, weak, value);
            object_setIvar(owner, strong, value);
            EXPECT_EQ(owner->weakField, value);
            EXPECT_EQ(owner->strongField, value);
        }
        @autoreleasepool
        {
            ASSERT_NE(witness, nil);
            EXPECT_EQ(owner->strongField, witness);
            object_setIvar(owner, strong, nil);
        }
        EXPECT_EQ(witness, nil);
        EXPECT_EQ(owner->weakField, nil);
    }
}
} // namespace
