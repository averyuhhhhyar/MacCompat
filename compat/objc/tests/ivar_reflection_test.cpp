// SPDX-License-Identifier: GPL-3.0-or-later
#include "../darwin/runtime_internal.hpp"

#include <logic_compat/objc/gnu/runtime_api.hpp>

#include <algorithm>
#include <cstdlib>
#include <memory>

#include <gtest/gtest.h>

namespace
{

namespace darwin = logic_compat::objc::darwin;
using IvarList = std::unique_ptr<Ivar[], decltype(&std::free)>;
using CopyList = Ivar*(darwin::Class, unsigned*);

template <typename Function> Function* guest_function(std::string_view name)
{
    const auto symbols = darwin::libobjc_symbols();
    const auto symbol = std::ranges::find(symbols, name, &logic_compat::macho::HostSymbol::name);
    return symbol == symbols.end() ? nullptr : reinterpret_cast<Function*>(symbol->address);
}

TEST(IvarReflection, CopiesDeclaredHandlesFromTheNativeRuntime)
{
    const auto copy = guest_function<CopyList>("_class_copyIvarList");
    ASSERT_NE(copy, nullptr);
    const auto cls = darwin::lookup_class("NSAutoreleasePool");
    unsigned expected_count = 0, count = 0;
    const IvarList expected{class_copyIvarList(reinterpret_cast<Class>(cls), &expected_count),
                            std::free};
    ASSERT_GT(expected_count, 0U);
    const IvarList list{copy(cls, &count), std::free};
    ASSERT_NE(list, nullptr);
    ASSERT_EQ(count, expected_count);
    EXPECT_TRUE(std::equal(list.get(), list.get() + count, expected.get()));
    EXPECT_EQ(list[count], nullptr);
}

TEST(IvarReflection, UsesRegisteredOffsetsAndKeepsRealFieldsNamedLikePadding)
{
    const auto copy = guest_function<CopyList>("_class_copyIvarList");
    const auto offset = guest_function<decltype(ivar_getOffset)>("_ivar_getOffset");
    ASSERT_NE(copy, nullptr);
    ASSERT_NE(offset, nullptr);

    // The native superclass has its own layout, so the staged offset cannot be kept.
    static darwin::ClassObject record{}, meta{};
    record.superclass = darwin::lookup_class("NSAutoreleasePool");
    const auto start = class_getInstanceSize(reinterpret_cast<Class>(record.superclass));
    static std::int32_t slot = 0;
    darwin::detail::StagedImage image;
    auto& cls = image.classes.emplace_back();
    cls.cls = &record;
    cls.meta = &meta;
    cls.name = "MCIvarReflectionProbe";
    cls.ivars.push_back({&slot, 1, 1, "$padding", "c"});
    ASSERT_TRUE(darwin::detail::commit_image(image));
    ASSERT_GT(start, 0U);
    ASSERT_EQ(static_cast<std::size_t>(slot), start);

    const auto canonical = darwin::lookup_class(cls.name);
    ASSERT_NE(canonical, nullptr);
    ASSERT_NE(canonical, &record);
    const auto native = class_getInstanceVariable(reinterpret_cast<Class>(canonical), "$padding");
    ASSERT_NE(native, nullptr);
    for (const auto handle : {&record, canonical})
    {
        unsigned count = 0;
        const IvarList list{copy(handle, &count), std::free};
        ASSERT_NE(list, nullptr);
        ASSERT_EQ(count, 1U);
        EXPECT_EQ(list[0], native);
        EXPECT_EQ(list[1], nullptr);
        EXPECT_EQ(offset(list[0]), slot);
    }
}

TEST(IvarReflection, HidesOnlySyntheticPaddingWhenTheClassAlreadyDeclaresPadding)
{
    static darwin::ClassObject record{}, meta{};
    record.superclass = darwin::nsobject_class();
    static std::int32_t slot = static_cast<std::int32_t>(
        class_getInstanceSize(reinterpret_cast<Class>(record.superclass)));
    darwin::detail::StagedImage image;
    auto& cls = image.classes.emplace_back();
    cls.cls = &record;
    cls.meta = &meta;
    cls.name = "MCPaddedIvarReflectionProbe";
    cls.ivars.push_back({&slot, 1, 1, "$padding", "c"});
    cls.instance_size = slot + 8;
    ASSERT_TRUE(darwin::detail::commit_image(image));

    const auto canonical = darwin::lookup_class(cls.name);
    const auto native = reinterpret_cast<Class>(canonical);
    unsigned count = 0;
    const IvarList all{class_copyIvarList(native, &count), std::free};
    ASSERT_NE(all, nullptr);
    ASSERT_EQ(count, 2U);
    ASSERT_EQ(all[0], class_getInstanceVariable(native, "$padding"));
    ASSERT_NE(all[1], nullptr);
    EXPECT_STRNE(ivar_getName(all[1]), "$padding");
    EXPECT_EQ(ivar_getOffset(all[1]), slot + 1);
    const auto copy = guest_function<CopyList>("_class_copyIvarList");
    ASSERT_NE(copy, nullptr);
    const IvarList visible{copy(canonical, &count), std::free};
    ASSERT_NE(visible, nullptr);
    ASSERT_EQ(count, 1U);
    EXPECT_EQ(visible[0], all[0]);
    EXPECT_EQ(ivar_getOffset(visible[0]), slot);
    EXPECT_EQ(visible[1], nullptr);
}

} // namespace
