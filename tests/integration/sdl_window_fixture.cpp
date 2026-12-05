// SPDX-License-Identifier: GPL-3.0-or-later
#include "sdl_window_fixture.hpp"

#include "../fixtures/macho_window_fixture.h"

#include <iostream>
#include <string_view>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_video.h>

namespace
{

SDL_WindowID fixture_id = 0;
bool destroyed = false;

} // namespace

MaccompatWindow* open_and_queue_fixture_close(const char* title, int width, int height)
{
    auto* const window = logic_compat_window_open(title, width, height);
    if (!window)
    {
        return nullptr;
    }
    int count = 0;
    auto** const windows = SDL_GetWindows(&count);
    auto* const native = windows && count == 1 ? windows[0] : nullptr;
    SDL_free(windows);
    int actual_width = 0;
    int actual_height = 0;
    if (!native || !SDL_GetWindowSize(native, &actual_width, &actual_height) ||
        actual_width != MACCOMPAT_FIXTURE_WINDOW_WIDTH ||
        actual_height != MACCOMPAT_FIXTURE_WINDOW_HEIGHT ||
        std::string_view(SDL_GetWindowTitle(native)) != MACCOMPAT_FIXTURE_WINDOW_TITLE ||
        (SDL_GetWindowFlags(native) & SDL_WINDOW_HIDDEN) != 0)
    {
        logic_compat_window_destroy(window);
        return nullptr;
    }
    fixture_id = SDL_GetWindowID(native);
    SDL_Event unrelated{};
    unrelated.window.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    SDL_Event close{};
    close.window.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    close.window.windowID = fixture_id;
    if (fixture_id == 0 || !SDL_PushEvent(&unrelated) || !SDL_PushEvent(&close))
    {
        logic_compat_window_destroy(window);
        return nullptr;
    }
    std::cout << "SDL " << SDL_GetCurrentVideoDriver() << " created the Mach-O fixture's shown "
              << actual_width << 'x' << actual_height << " window\n"
              << std::flush;
    return window;
}

void destroy_fixture_window(MaccompatWindow* window)
{
    const bool still_open = fixture_id != 0 && SDL_GetWindowFromID(fixture_id) != nullptr;
    logic_compat_window_destroy(window);
    destroyed = still_open && (SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0;
}

bool fixture_window_destroyed()
{
    return destroyed;
}
