// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include <gtest/gtest.h>
#include <unistd.h>

TEST(MachOInspectorCli, PrintsUsage)
{
    EXPECT_EXIT(
        {
            dup2(STDERR_FILENO, STDOUT_FILENO);
            execl("./macho-inspect", "macho-inspect", "--help", static_cast<char*>(nullptr));
            std::_Exit(127);
        },
        ::testing::ExitedWithCode(EXIT_SUCCESS), "Usage: macho-inspect");
}

TEST(MachOInspectorCli, InspectsAThinIntelImage)
{
    const auto fixture_path = std::filesystem::temp_directory_path() /
                              ("logic-compat-cli-" + std::to_string(getpid()) + ".macho");
    const unsigned char header[] = {
        0xcf, 0xfa, 0xed, 0xfe, 0x07, 0x00, 0x00, 0x01, 0x03, 0x00, 0x00,
        0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    {
        std::ofstream output(fixture_path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(header), sizeof(header));
        ASSERT_TRUE(output);
    }

    const auto path = fixture_path.string();
    EXPECT_EXIT(
        {
            dup2(STDERR_FILENO, STDOUT_FILENO);
            execl("./macho-inspect", "macho-inspect", path.c_str(), static_cast<char*>(nullptr));
            std::_Exit(127);
        },
        ::testing::ExitedWithCode(EXIT_SUCCESS), "Architecture: x86_64");
    std::filesystem::remove(fixture_path);
}

TEST(MachOInspectorCli, ReportsInputErrorsOnStderr)
{
    const auto missing_path = std::filesystem::temp_directory_path() /
                              ("logic-compat-missing-" + std::to_string(getpid()) + ".macho");
    const auto path = missing_path.string();
    EXPECT_EXIT(
        {
            dup2(STDERR_FILENO, STDOUT_FILENO);
            execl("./macho-inspect", "macho-inspect", path.c_str(), static_cast<char*>(nullptr));
            std::_Exit(127);
        },
        ::testing::ExitedWithCode(EXIT_FAILURE), "at offset 0: cannot open file");
}
