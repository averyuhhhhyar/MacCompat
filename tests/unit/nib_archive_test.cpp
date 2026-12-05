// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/nib_archive.hpp>

#include "../support/nib_builder.hpp"

#include <gtest/gtest.h>

namespace
{

using logic_compat::appkit::NibValue;
using logic_compat::appkit::parse_nib_archive;
using logic_compat::test::NibBuilder;
using Type = NibValue::Type;

NibBuilder sample()
{
    NibBuilder builder;
    builder.add("NSObject", {{"IB.objectdata", NibBuilder::Reference{1}}});
    builder.add("NSIBObjectData", {{"NSRoot", NibBuilder::Reference{2}},
                                   {"NSVisible", false},
                                   {"NSCount", std::int32_t{-7}},
                                   {"NSScale", 2.5},
                                   {"NSNothing", NibBuilder::Nil{}}});
    builder.add("NSCustomObject",
                {{"NSClassName", NibBuilder::Reference{3}}, {"NSInitializeWithInit", true}});
    builder.add("NSString", {{"NS.bytes", std::string("KYAAppDelegate")}});
    return builder;
}

void put(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value)
{
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

TEST(NibArchive, DecodesObjectsKeysAndEveryValueTypeWritten)
{
    const auto archive = parse_nib_archive(sample().build());
    ASSERT_TRUE(archive) << archive.error();
    const auto objects = archive->objects();
    ASSERT_EQ(objects.size(), 4);
    EXPECT_EQ(objects[0].class_name, "NSObject");
    EXPECT_EQ(objects[1].class_name, "NSIBObjectData");
    ASSERT_EQ(objects[1].values.size(), 5);
    const auto* root = objects[1].find("NSRoot");
    ASSERT_NE(root, nullptr);
    EXPECT_EQ(root->type, Type::object);
    EXPECT_EQ(root->integer, 2);
    EXPECT_EQ(objects[1].find("NSVisible")->type, Type::boolean_false);
    EXPECT_EQ(objects[1].find("NSCount")->integer, -7);
    EXPECT_EQ(objects[1].find("NSScale")->real, 2.5);
    EXPECT_EQ(objects[1].find("NSNothing")->type, Type::null);
    EXPECT_EQ(objects[1].find("NSMissing"), nullptr);
    EXPECT_EQ(objects[2].find("NSInitializeWithInit")->integer, 1);
    const auto* name = objects[3].find("NS.bytes");
    ASSERT_NE(name, nullptr);
    EXPECT_EQ(name->type, Type::data);
    EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(name->data.data()), name->data.size()),
              "KYAAppDelegate");
}

TEST(NibArchive, RejectsMalformedHeadersTablesAndReferences)
{
    const auto valid = sample().build();
    // Header fields after the 10-byte magic: format, coder, then count and
    // offset for objects, keys, values and class names.
    constexpr std::size_t format = 10, object_offset = 22, key_count = 26, value_count = 34,
                          value_offset = 38, class_count = 42, class_offset = 46;
    struct Case
    {
        const char* name;
        const char* reason;
        void (*mutate)(std::vector<std::byte>&);
    };
    const Case cases[] = {
        {"wrong magic", "not a NIBArchive",
         [](std::vector<std::byte>& bytes)
         {
             bytes[0] = std::byte{'X'};
         }},
        {"shorter than the header", "not a NIBArchive",
         [](std::vector<std::byte>& bytes)
         {
             bytes.resize(49);
         }},
        {"unknown format", "format version",
         [](std::vector<std::byte>& bytes)
         {
             put(bytes, format, 2);
         }},
        {"table offset past the file", "count or offset",
         [](std::vector<std::byte>& bytes)
         {
             put(bytes, class_offset, 1U << 20);
         }},
        {"table offset inside the header", "count or offset",
         [](std::vector<std::byte>& bytes)
         {
             put(bytes, object_offset, 12);
         }},
        {"absurd count", "count or offset",
         [](std::vector<std::byte>& bytes)
         {
             put(bytes, key_count, 2'000'000);
         }},
        {"more classes than the file holds", "class table",
         [](std::vector<std::byte>& bytes)
         {
             put(bytes, class_count, 9);
         }},
        {"class name without a terminator", "class name",
         [](std::vector<std::byte>& bytes)
         {
             bytes.back() = std::byte{'x'};
         }},
        {"more keys than the table holds", "key table",
         [](std::vector<std::byte>& bytes)
         {
             put(bytes, key_count, 900);
         }},
        {"more values than the table holds", "value",
         [](std::vector<std::byte>& bytes)
         {
             put(bytes, value_count, 900);
         }},
        {"dangling object reference", "dangling object reference",
         [](std::vector<std::byte>& bytes)
         {
             std::uint32_t offset = 0;
             std::memcpy(&offset, bytes.data() + value_offset, sizeof(offset));
             // The first value is IB.objectdata: key index, type 10, reference.
             put(bytes, offset + 2, 4);
         }},
        {"unknown value type", "value key or type",
         [](std::vector<std::byte>& bytes)
         {
             std::uint32_t offset = 0;
             std::memcpy(&offset, bytes.data() + value_offset, sizeof(offset));
             bytes[offset + 1] = std::byte{11};
         }},
        {"value key outside the key table", "value key or type",
         [](std::vector<std::byte>& bytes)
         {
             std::uint32_t offset = 0;
             std::memcpy(&offset, bytes.data() + value_offset, sizeof(offset));
             bytes[offset] = std::byte{0xff};
         }},
        {"object with an unknown class", "object record",
         [](std::vector<std::byte>& bytes)
         {
             std::uint32_t offset = 0;
             std::memcpy(&offset, bytes.data() + object_offset, sizeof(offset));
             bytes[offset] = std::byte{0xff};
         }},
        {"object values past the value table", "object record",
         [](std::vector<std::byte>& bytes)
         {
             std::uint32_t offset = 0;
             std::memcpy(&offset, bytes.data() + object_offset, sizeof(offset));
             bytes[offset + 2] = std::byte{0xff};
         }},
    };
    for (const auto& test : cases)
    {
        auto bytes = valid;
        test.mutate(bytes);
        const auto archive = parse_nib_archive(std::move(bytes));
        ASSERT_FALSE(archive) << test.name;
        EXPECT_NE(archive.error().find(test.reason), std::string::npos)
            << test.name << ": " << archive.error();
    }
}

TEST(NibArchive, ReportsTheFallbackClassesOfAnObjectsClass)
{
    auto builder = sample();
    builder.add("NSNibAuxiliaryActionConnector", {});
    builder.add_fallback("NSNibAuxiliaryActionConnector", "NSNibConnector");
    builder.add_fallback("NSNibAuxiliaryActionConnector", "NSObject");
    auto bytes = builder.build();
    const auto archive = parse_nib_archive(bytes);
    ASSERT_TRUE(archive) << archive.error();
    const auto objects = archive->objects();
    ASSERT_EQ(objects.size(), 5);
    EXPECT_TRUE(objects[0].fallback_class_names.empty());
    ASSERT_EQ(objects[4].fallback_class_names.size(), 2);
    EXPECT_EQ(objects[4].fallback_class_names[0], "NSNibConnector");
    EXPECT_EQ(objects[4].fallback_class_names[1], "NSObject");

    // The class table ends with the fallback-only class NSNibConnector, and
    // the record before it holds two 4-byte class indexes after two varints.
    constexpr std::string_view name = "NSNibAuxiliaryActionConnector";
    const auto* const text = reinterpret_cast<const char*>(bytes.data());
    const auto record = std::string_view(text, bytes.size()).rfind(name);
    ASSERT_NE(record, std::string_view::npos);
    put(bytes, record - 8, 99);
    const auto invalid = parse_nib_archive(std::move(bytes));
    ASSERT_FALSE(invalid);
    EXPECT_NE(invalid.error().find("fallback class"), std::string::npos) << invalid.error();
}

TEST(NibArchive, RejectsAnArchiveWithoutARootObject)
{
    const auto archive = parse_nib_archive(NibBuilder().build());
    ASSERT_FALSE(archive);
    EXPECT_NE(archive.error().find("no root object"), std::string::npos) << archive.error();
}

TEST(NibArchive, RejectsAVarintLongerThanFiveBytes)
{
    auto bytes = sample().build();
    std::uint32_t offset = 0;
    std::memcpy(&offset, bytes.data() + 22, sizeof(offset));
    const std::vector<std::byte> overlong(6, std::byte{0});
    bytes.insert(bytes.begin() + offset, overlong.begin(), overlong.end());
    EXPECT_FALSE(parse_nib_archive(std::move(bytes)));
}

} // namespace
