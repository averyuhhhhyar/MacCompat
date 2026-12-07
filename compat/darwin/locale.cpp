// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/locale.hpp>

#include "io_internal.hpp"

#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/rune_locale.hpp>

#include <cerrno>
#include <cstring>
#include <exception>
#include <limits>
#include <mutex>
#include <new>
#include <set>

namespace logic_compat::darwin
{
namespace
{

static_assert(sizeof(LocaleHandle) == 8);
constexpr LocaleHandle global_locale = std::numeric_limits<LocaleHandle>::max();
constexpr i32 all_categories = 0x3f;
constexpr i32 darwin_enomem = 12;

struct Locales
{
    std::mutex mutex;
    std::set<LocaleHandle> live;
    LocaleHandle next = 1;
    bool active = false;
};

auto locales() -> Locales&
{
    static Locales state;
    return state;
}

bool builtin_locale(LocaleHandle locale) noexcept
{
    return locale == 0 || locale == global_locale;
}

bool supports_locale(LocaleHandle locale) noexcept
{
    if (builtin_locale(locale))
    {
        return true;
    }
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    if (state.live.contains(locale))
    {
        return true;
    }
    *logic_compat_darwin_error() = darwin_einval;
    return false;
}

auto map_rune(i32 rune, LocaleHandle locale, const i32 (&table)[256]) noexcept -> i32
{
    // Darwin returns negative runes (including EOF) before inspecting the locale.
    if (rune < 0)
    {
        return rune;
    }
    if (!supports_locale(locale))
    {
        return -1;
    }
    return rune < 256 ? table[rune] : rune;
}

} // namespace

LocaleScope::LocaleScope()
{
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    if (state.active)
    {
        std::terminate();
    }
    state.active = true;
}

LocaleScope::~LocaleScope()
{
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    state.active = false;
    state.live.clear();
}

auto create_locale(i32 mask, const char* name, LocaleHandle base) noexcept -> LocaleHandle
{
    if ((mask & ~all_categories) != 0 ||
        (name && std::strcmp(name, "C") != 0 && std::strcmp(name, "POSIX") != 0))
    {
        *logic_compat_darwin_error() = darwin_einval;
        return 0;
    }
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    // Darwin ignores base for LC_ALL_MASK and copies (never consumes) it for subsets.
    if (!state.active ||
        (mask != all_categories && !builtin_locale(base) && !state.live.contains(base)))
    {
        *logic_compat_darwin_error() = darwin_einval;
        return 0;
    }
    if (state.next == global_locale)
    {
        *logic_compat_darwin_error() = darwin_enomem;
        return 0;
    }
    const int saved_errno = errno;
    try
    {
        state.live.insert(state.next);
    }
    catch (const std::bad_alloc&)
    {
        errno = saved_errno;
        *logic_compat_darwin_error() = darwin_enomem;
        return 0;
    }
    errno = saved_errno;
    return state.next++;
}

auto free_locale(LocaleHandle locale) noexcept -> i32
{
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    if (state.live.erase(locale) == 0)
    {
        *logic_compat_darwin_error() = darwin_einval;
        return -1;
    }
    return 0;
}

auto multibyte_max_length(LocaleHandle locale) noexcept -> i32
{
    return supports_locale(locale) ? 1 : 0;
}

auto lowercase_rune(i32 rune, LocaleHandle locale) noexcept -> i32
{
    return map_rune(rune, locale, default_rune_locale.map_lower);
}

auto uppercase_rune(i32 rune, LocaleHandle locale) noexcept -> i32
{
    return map_rune(rune, locale, default_rune_locale.map_upper);
}

} // namespace logic_compat::darwin
