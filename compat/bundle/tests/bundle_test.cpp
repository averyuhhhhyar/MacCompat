// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/bundle.hpp>

#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <string_view>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <gtest/gtest.h>

namespace
{

namespace fs = std::filesystem;

class BundleMetadata : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        auto path = (fs::temp_directory_path() / "maccompat-bundle-XXXXXX").string();
        const char* const directory = ::mkdtemp(path.data());
        ASSERT_NE(directory, nullptr);
        root_ = fs::canonical(directory);
        contents_ = root_ / "Metadata.app" / "Contents";
        fs::create_directories(contents_ / "MacOS");
    }

    void TearDown() override
    {
        if (!root_.empty())
        {
            std::error_code error;
            fs::remove_all(root_, error);
            EXPECT_FALSE(error);
        }
    }

    void write_plist(std::string_view keys)
    {
        std::ofstream file(contents_ / "Info.plist");
        file << "<plist version=\"1.0\"><dict>" << keys << "</dict></plist>";
        file.close();
        ASSERT_TRUE(file);
    }

    fs::path executable() const
    {
        return contents_ / "MacOS" / "Metadata";
    }

    fs::path root_;
    fs::path contents_;
};

TEST_F(BundleMetadata, ReadsGuestBundleWithoutTheRuntime)
{
    write_plist("<key>CFBundleExecutable</key><string>Metadata</string>"
                "<key>NSPrincipalClass</key><string>FixtureApplication</string>"
                "<key>NSMainNibFile</key><string>Menu</string>"
                "<key>CFBundleDisplayName</key><string>Fixture Name</string>");
    const auto info = logic_compat::bundle_info(executable());
    ASSERT_TRUE(info) << info.error();
    ASSERT_TRUE(*info);
    EXPECT_EQ((*info)->bundle_path, contents_.parent_path());
    EXPECT_EQ((*info)->principal_class, "FixtureApplication");
    EXPECT_EQ((*info)->main_nib, "Menu");
    EXPECT_EQ((*info)->display_name, "Fixture Name");
}

TEST_F(BundleMetadata, RejectsDuplicateKeysAndIgnoresStandaloneExecutables)
{
    write_plist("<key>CFBundleExecutable</key><string>Metadata</string>"
                "<key>CFBundleExecutable</key><string>Metadata</string>");
    const auto invalid = logic_compat::bundle_info(executable());
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error(), "duplicate Info.plist key: CFBundleExecutable");

    const auto standalone = logic_compat::bundle_info(root_ / "Metadata");
    ASSERT_TRUE(standalone);
    EXPECT_FALSE(*standalone);
}

TEST_F(BundleMetadata, SelectsOneUnqualifiedStoryboardName)
{
    write_plist("<key>NSMainStoryboardFile</key><string>Main</string>");
    const auto info = logic_compat::bundle_info(executable());
    ASSERT_TRUE(info && *info);
    EXPECT_EQ((*info)->main_storyboard, "Main");
    for (const auto keys : {"<key>NSMainStoryboardFile</key><string>../Main</string>",
                            "<key>NSMainStoryboardFile</key><string/>",
                            "<key>NSMainStoryboardFile~mac</key><string>Main</string>",
                            "<key>NSMainStoryboardFile</key><string>Main</string>"
                            "<key>NSMainNibFile</key><string>Menu</string>"})
    {
        write_plist(keys);
        EXPECT_FALSE(logic_compat::bundle_info(executable())) << keys;
    }
}

TEST_F(BundleMetadata, RejectsPlistSymlinkOutsideBundle)
{
    write_plist("<key>NSMainStoryboardFile</key><string>Main</string>");
    fs::rename(contents_ / "Info.plist", root_ / "other.plist");
    fs::create_symlink(root_ / "other.plist", contents_ / "Info.plist");
    EXPECT_FALSE(logic_compat::bundle_info(executable()));
}

TEST_F(BundleMetadata, ReadsMetadataFromSearchableDirectory)
{
    write_plist("<key>NSMainNibFile</key><string>Menu</string>");
    fs::permissions(contents_, fs::perms::owner_exec);
    const auto info = logic_compat::bundle_info(executable());
    fs::permissions(contents_, fs::perms::owner_all);
    ASSERT_TRUE(info && *info);
    EXPECT_EQ((*info)->main_nib, "Menu");
}

TEST_F(BundleMetadata, ReportsUnavailableScopedLookup)
{
    write_plist("<key>NSMainNibFile</key><string>Menu</string>");
    sock_filter rules[]{
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_openat2, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    const sock_fprog filter{static_cast<unsigned short>(std::size(rules)), rules};
    ASSERT_EXIT(
        {
            if (prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) != 0 ||
                prctl(PR_SET_SECCOMP, static_cast<unsigned long>(SECCOMP_MODE_FILTER), &filter, 0L,
                      0L) != 0)
            {
                _exit(2);
            }
            const auto info = logic_compat::bundle_info(executable());
            _exit(!info && info.error() == "opening Info.plist beneath the application bundle "
                                           "requires Linux openat2"
                      ? 0
                      : 1);
        },
        ::testing::ExitedWithCode(0), "");
}

} // namespace
