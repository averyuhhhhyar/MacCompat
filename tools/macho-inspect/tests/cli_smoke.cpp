// SPDX-License-Identifier: GPL-3.0-or-later
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
class MachOInspectorCli : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        auto pattern = (std::filesystem::temp_directory_path() / "maccompat-cli-XXXXXX").string();
        const auto* created = mkdtemp(pattern.data());
        ASSERT_NE(created, nullptr);
        directory = created;
    }

    void TearDown() override
    {
        if (!directory.empty())
        {
            std::error_code error;
            std::filesystem::remove_all(directory, error);
            EXPECT_FALSE(error) << error.message();
        }
    }

    void expect_cli(int expected_status, std::string_view expected_message, unsigned timeout,
                    auto... args)
    {
        const auto output = directory / "output";
        const auto child = fork();
        ASSERT_NE(child, -1);
        if (child == 0)
        {
            const int fd = open(output.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (fd < 0 || dup2(fd, STDERR_FILENO) < 0)
            {
                _exit(127);
            }
            if (fd != STDERR_FILENO)
            {
                close(fd);
            }
            if (expected_status == EXIT_SUCCESS && dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
            {
                _exit(127);
            }
            if (timeout)
            {
                alarm(timeout);
            }
            execl("./macho-inspect", "macho-inspect", args..., static_cast<char*>(nullptr));
            _exit(127);
        }
        int status;
        pid_t waited;
        do
        {
            waited = waitpid(child, &status, 0);
        } while (waited < 0 && errno == EINTR);
        ASSERT_EQ(waited, child);
        ASSERT_TRUE(WIFEXITED(status)) << status;
        EXPECT_EQ(WEXITSTATUS(status), expected_status);
        std::ifstream stream(output);
        ASSERT_TRUE(stream);
        const std::string message{std::istreambuf_iterator<char>(stream), {}};
        EXPECT_NE(message.find(expected_message), std::string::npos) << message;
    }

    std::filesystem::path directory;
};

TEST_F(MachOInspectorCli, PrintsUsage)
{
    expect_cli(EXIT_SUCCESS, "Usage: macho-inspect", 0, "--help");
}

TEST_F(MachOInspectorCli, InspectsAThinIntelImage)
{
    const auto fixture_path = directory / "thin.macho";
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

    expect_cli(EXIT_SUCCESS, "Architecture: x86_64", 0, fixture_path.c_str());
}

TEST_F(MachOInspectorCli, ListsEachExportOnOneLineIncludingOneBehindAnEmptyEdgeLabel)
{
    const auto fixture_path = directory / "exports.macho";
    // A header and LC_DYLD_EXPORTS_TRIE naming the 29 bytes at offset 48: the
    // root with edges "_ab" and "\n", a non-terminal _ab with edges "c" and "",
    // then _abc, weak _ab and the export named by a newline.
    const unsigned char image[] = {
        0xcf, 0xfa, 0xed, 0xfe, 0x07, 0x00, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00, 0x06,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x33, 0x00, 0x00, 0x80, 0x10, 0x00, 0x00,
        0x00, 0x30, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x02, '_',  'a',
        'b',  0x00, 0x0a, 0x0a, 0x00, 0x19, 0x00, 0x02, 'c',  0x00, 0x11, 0x00, 0x15,
        0x02, 0x00, 0x30, 0x00, 0x02, 0x04, 0x20, 0x00, 0x02, 0x00, 0x40, 0x00,
    };
    {
        std::ofstream output(fixture_path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(image), sizeof(image));
        ASSERT_TRUE(output);
    }

    expect_cli(EXIT_SUCCESS, "Exports: 3\n  \\x0a 0x40\n  _ab 0x20 weak\n  _abc 0x30\n", 0,
               "--exports", fixture_path.c_str());
}

TEST_F(MachOInspectorCli, ReportsInputErrorsOnStderr)
{
    const auto missing_path = directory / "missing.macho";
    expect_cli(EXIT_FAILURE, "at offset 0: cannot open file", 0, missing_path.c_str());
}

TEST_F(MachOInspectorCli, RejectsFifoWithoutOpeningItForReports)
{
    const auto path = directory / "fifo";
    ASSERT_EQ(mkfifo(path.c_str(), 0600), 0);
    expect_cli(EXIT_FAILURE, "Mach-O source is not a regular file", 5, "--fixups", "--exports",
               path.c_str());
}
} // namespace
