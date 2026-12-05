// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/corefoundation/cf_bundle.h>
#include <logic_compat/corefoundation/cf_preferences.h>

#include <gtest/gtest.h>

namespace
{

TEST(CoreFoundationBridge, RejectsNullBundleURL)
{
    EXPECT_EQ(logic_compat_cf_bundle_copy_info_dictionary_in_directory(nullptr), nullptr);
}

TEST(CoreFoundationBridge, RejectsNullPreferencesDomain)
{
    ASSERT_NE(logic_compat_preferences_current_user, nullptr);
    ASSERT_NE(logic_compat_preferences_any_host, nullptr);
    EXPECT_EQ(logic_compat_preferences_copy_app_value(nullptr, nullptr), nullptr);
    EXPECT_EQ(logic_compat_preferences_synchronize(nullptr, logic_compat_preferences_current_user,
                                                   logic_compat_preferences_any_host),
              0);
}

} // namespace
