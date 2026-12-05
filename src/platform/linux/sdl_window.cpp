// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/gui/window.h>
#include <logic_compat/logging.hpp>

#include <chrono>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>

struct MaccompatWindow
{
    SDL_Window* native = nullptr;
    SDL_WindowID id = 0;
};

namespace
{

MaccompatWindow active_window;

bool owns_window(const MaccompatWindow* window)
{
    return window == &active_window && active_window.native && SDL_IsMainThread();
}

} // namespace

MaccompatWindow* logic_compat_window_open(const char* title, int width, int height)
{
    if (active_window.native || !title || width <= 0 || height <= 0)
    {
        return nullptr;
    }
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        logic_compat::log_error("SDL video initialization failed: {}", SDL_GetError());
        return nullptr;
    }
    auto* const native = SDL_CreateWindow(title, width, height, 0);
    const auto id = native ? SDL_GetWindowID(native) : 0;
    if (id == 0)
    {
        logic_compat::log_error("SDL window creation failed: {}", SDL_GetError());
        if (native)
        {
            SDL_DestroyWindow(native);
        }
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return nullptr;
    }
    active_window = {native, id};
    return &active_window;
}

int logic_compat_window_wait(MaccompatWindow* window, int timeout_ms)
{
    if (!owns_window(window) || timeout_ms < 1 || timeout_ms > 1000)
    {
        return MACCOMPAT_WINDOW_ERROR;
    }
    using Clock = std::chrono::steady_clock;
    using std::chrono::milliseconds;
    const auto deadline = Clock::now() + milliseconds(timeout_ms);
    for (auto now = Clock::now(); now < deadline; now = Clock::now())
    {
        const auto remaining = std::chrono::ceil<milliseconds>(deadline - now);
        SDL_Event event{};
        SDL_ClearError();
        if (!SDL_WaitEventTimeout(&event, static_cast<int>(remaining.count())))
        {
            if (*SDL_GetError() != '\0')
            {
                logic_compat::log_error("SDL event wait failed: {}", SDL_GetError());
                return MACCOMPAT_WINDOW_ERROR;
            }
            return MACCOMPAT_WINDOW_TIMEOUT;
        }
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == window->id)
        {
            return MACCOMPAT_WINDOW_CLOSE_REQUESTED;
        }
    }
    return MACCOMPAT_WINDOW_TIMEOUT;
}

void logic_compat_window_destroy(MaccompatWindow* window)
{
    if (owns_window(window))
    {
        SDL_DestroyWindow(window->native);
        active_window = {};
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
}
