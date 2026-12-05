// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/coredata/descriptors.h>
#include <logic_compat/objc/gnu/runtime_api.hpp>

#include <gtest/gtest.h>

namespace
{

TEST(CoreDataDescriptors, RegistersDescriptorClassesWithTheNativeRuntime)
{
    const auto property = static_cast<Class>(logic_compat_coredata_property_description_class());
    const auto attribute = static_cast<Class>(logic_compat_coredata_attribute_description_class());
    ASSERT_NE(property, nullptr);
    ASSERT_NE(attribute, nullptr);
    EXPECT_STREQ(class_getName(property), "NSPropertyDescription");
    EXPECT_STREQ(class_getName(attribute), "NSAttributeDescription");
    EXPECT_EQ(class_getSuperclass(attribute), property);
    EXPECT_TRUE(class_isMetaClass(object_getClass(logic_compat::objc::gnu::as_object(attribute))));
}

} // namespace
