// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/gui/window.h>
#include <logic_compat/logging.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_surface.h>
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
    if (!SDL_SetHintWithPriority(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0", SDL_HINT_OVERRIDE))
    {
        logic_compat::log_error("SDL software framebuffer configuration failed: {}",
                                SDL_GetError());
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

int logic_compat_window_present_rgba(MaccompatWindow* window, const unsigned char* pixels,
                                     std::size_t byte_count, std::size_t row_bytes)
{
    constexpr std::size_t pixel_size = 4;
    constexpr auto max_sdl_bytes = static_cast<std::size_t>(std::numeric_limits<int>::max());
    if (!owns_window(window) || !pixels ||
        reinterpret_cast<std::uintptr_t>(pixels) % pixel_size != 0 || row_bytes % pixel_size != 0)
    {
        return 0;
    }
    auto* const surface = SDL_GetWindowSurface(window->native);
    if (!surface || surface->w <= 0 || surface->h <= 0)
    {
        logic_compat::log_error("SDL window surface unavailable: {}", SDL_GetError());
        return 0;
    }
    const auto pixel_bytes = static_cast<std::size_t>(surface->w) * pixel_size;
    // SDL's same-format fast path can copy height * pitch with int arithmetic.
    if (row_bytes < pixel_bytes ||
        static_cast<std::size_t>(surface->h) > std::min(byte_count, max_sdl_bytes) / row_bytes)
    {
        return 0;
    }
    if (!SDL_LockSurface(surface))
    {
        logic_compat::log_error("SDL surface lock failed: {}", SDL_GetError());
        return 0;
    }
    const bool converted = SDL_ConvertPixels(surface->w, surface->h, SDL_PIXELFORMAT_RGBA32, pixels,
                                             static_cast<int>(row_bytes), surface->format,
                                             surface->pixels, surface->pitch);
    SDL_UnlockSurface(surface);
    if (!converted || !SDL_UpdateWindowSurface(window->native))
    {
        logic_compat::log_error("SDL software frame presentation failed: {}", SDL_GetError());
        return 0;
    }
    return 1;
}

namespace
{

int wait_for_event(MaccompatWindow* window, int timeout_ms, MaccompatWindowKey* key)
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
        if (key && event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == window->id &&
            !event.key.repeat && event.key.key == SDLK_SPACE)
        {
            *key = MACCOMPAT_WINDOW_KEY_SPACE;
            return MACCOMPAT_WINDOW_KEY_DOWN;
        }
    }
    return MACCOMPAT_WINDOW_TIMEOUT;
}

} // namespace

int logic_compat_window_wait(MaccompatWindow* window, int timeout_ms)
{
    return wait_for_event(window, timeout_ms, nullptr);
}

int logic_compat_window_wait_event(MaccompatWindow* window, int timeout_ms, MaccompatWindowKey* key)
{
    return key ? wait_for_event(window, timeout_ms, key) : MACCOMPAT_WINDOW_ERROR;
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
