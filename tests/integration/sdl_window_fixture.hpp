// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/gui/window.h>

MaccompatWindow* open_and_queue_fixture_close(const char* title, int width, int height);
void destroy_fixture_window(MaccompatWindow* window);
bool fixture_window_destroyed();
