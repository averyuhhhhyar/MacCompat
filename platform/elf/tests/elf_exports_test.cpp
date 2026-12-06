// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/platform/elf_exports.hpp>

#include <algorithm>

#include <gtest/gtest.h>

extern "C"
{
    extern int maccompat_elf_test_data;
}

namespace
{

TEST(ElfExports, ResolvesAndListsOnlyLibraryOwnedSymbols)
{
    EXPECT_EQ(maccompat_elf_test_data, 6);
    const logic_compat::platform::NativeLibrary library(ELF_TEST_LIBRARY);
    EXPECT_NE(library.own_export("maccompat_elf_test_print"), 0U);
    EXPECT_NE(library.own_export("maccompat_elf_test_data"), 0U);
    EXPECT_EQ(library.own_export("puts"), 0U);
    EXPECT_EQ(library.own_export("maccompat_unexported_symbol"), 0U);

    const auto names = library.exported_symbols();
    EXPECT_TRUE(std::ranges::find(names, "maccompat_elf_test_print") != names.end());
    EXPECT_TRUE(std::ranges::find(names, "maccompat_elf_test_data") != names.end());
    EXPECT_TRUE(std::ranges::find(names, "puts") == names.end());
}

TEST(ElfExports, IgnoresEmptyAndUnavailableFiles)
{
    EXPECT_TRUE(logic_compat::platform::elf_exported_symbols("/dev/null").empty());
    EXPECT_TRUE(logic_compat::platform::elf_exported_symbols("/dev/null/not-a-file").empty());
}

} // namespace
