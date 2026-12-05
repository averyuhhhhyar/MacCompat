// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/gui/window.h>

#include <string_view>

MaccompatWindow* open_fixture_window(const char* title, int width, int height);
int present_fixture_frame(MaccompatWindow* window, const unsigned char* pixels, size_t byte_count,
                          size_t row_bytes);
void destroy_fixture_window(MaccompatWindow* window);
bool fixture_window_completed();
bool verify_app_fixture_frame(bool after_space);
bool request_fixture_window_close(int width, int height, const char* title);
bool verify_fixture_window_destroyed();
#ifdef LOGIC_TEST_X11_CLOSE
// With a window class, the window is matched by its WM_CLASS instance name
// instead of _NET_WM_PID.
bool observe_standalone_gui(unsigned long guest_pid, bool check_drawn_pid,
                            std::string_view window_class = {});
#endif
