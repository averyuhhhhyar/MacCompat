// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/gui/window.h>

MaccompatWindow* open_fixture_window(const char* title, int width, int height);
int present_and_close_fixture_window(MaccompatWindow* window, const unsigned char* pixels,
                                     size_t byte_count, size_t row_bytes);
void destroy_fixture_window(MaccompatWindow* window);
bool fixture_window_completed();
