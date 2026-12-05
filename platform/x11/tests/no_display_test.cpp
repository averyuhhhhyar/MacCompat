// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/platform/x11_input_idle.hpp>
#include <logic_compat/platform/x11_keyboard.h>

#include <gtest/gtest.h>

namespace
{

TEST(X11Backend, ReportsUnavailableKeyboardWithoutDisplay)
{
    unsigned long symbols[LOGIC_X11_KEYCODE_COUNT][LOGIC_X11_KEYBOARD_LEVEL_COUNT];
    EXPECT_FALSE(logic_x11_read_keyboard(symbols));
    EXPECT_EQ(logic_x11_open_keyboard_watch(), nullptr);
}

TEST(X11Backend, ReportsZeroIdleTimeWithoutDisplay)
{
    EXPECT_DOUBLE_EQ(logic_compat::platform::x11_input_idle_seconds(), 0.0);
}

} // namespace
