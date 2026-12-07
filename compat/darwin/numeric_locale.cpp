// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/numeric_locale.hpp>

#include "io_internal.hpp"

#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/rune_locale.hpp>

#include <cerrno>
#include <cfenv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <type_traits>

#include <fpu_control.h>
#include <locale.h>
#include <pmmintrin.h>
#include <strings.h>

namespace logic_compat::darwin
{
namespace
{

static_assert(sizeof(LocaleHandle) == 8);
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::digits == 24);
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::digits == 53);
static_assert(sizeof(long double) == 16 && alignof(long double) == 16 &&
              std::numeric_limits<long double>::digits == 64 &&
              std::numeric_limits<long double>::max_exponent == 16384);

constexpr LocaleHandle global_locale = std::numeric_limits<LocaleHandle>::max();
constexpr int darwin_all_mask = 0x3f;
constexpr int darwin_enomem = 12;
constexpr int darwin_erange = 34;

struct PreserveHostErrno
{
    int saved = errno;
    ~PreserveHostErrno()
    {
        errno = saved;
    }
};

struct FreeHostLocale
{
    void operator()(locale_t locale) const noexcept
    {
        ::freelocale(locale);
    }
};
using HostLocale = std::unique_ptr<std::remove_pointer_t<locale_t>, FreeHostLocale>;

struct Locales
{
    std::mutex mutex;
    std::map<LocaleHandle, HostLocale> live;
    LocaleHandle next = 1;
    bool active = false;
};

Locales& locales()
{
    static Locales state;
    return state;
}

HostLocale host_c_locale()
{
    return HostLocale{::newlocale(LC_ALL_MASK, "C", nullptr)};
}

HostLocale acquire_locale(LocaleHandle handle)
{
    if (handle == 0 || handle == global_locale)
    {
        // Null means C for Darwin's *_l APIs. The only supported guest global locale is C.
        return host_c_locale();
    }
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    const auto it = state.live.find(handle);
    if (it == state.live.end())
    {
        errno = EINVAL;
        return {};
    }
    // The guest can release its own reference while another thread is parsing.
    return HostLocale{::duplocale(it->second.get())};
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

template <typename Float>
Float parse(const char* input, char** end, LocaleHandle handle,
            Float (*convert)(const char*, char**, locale_t)) noexcept
{
    const PreserveHostErrno preserve;
    if (end)
    {
        *end = const_cast<char*>(input);
    }
    constexpr auto unsupported_mxcsr =
        _MM_ROUND_MASK | _MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK;
    if (!input || std::fegetround() != FE_TONEAREST || (_mm_getcsr() & unsupported_mxcsr) != 0)
    {
        *logic_compat_darwin_error() = darwin_einval;
        return 0;
    }
    const auto locale = acquire_locale(handle);
    if (!locale)
    {
        finish_io_call(preserve.saved, true);
        return 0;
    }
    const char* subject = input + std::strspn(input, " \t\n\v\f\r");
    if (*subject == '+' || *subject == '-')
    {
        ++subject;
    }
    if (::strncasecmp_l(subject, "nan(", 4, locale.get()) == 0)
    {
        *logic_compat_darwin_error() = darwin_einval;
        return 0;
    }

    // A conversion rejected after classification must not change flags or deliver a trap.
    fpu_control_t control;
    _FPU_GETCW(control);
    constexpr auto x87_masks =
        _FPU_MASK_IM | _FPU_MASK_DM | _FPU_MASK_ZM | _FPU_MASK_OM | _FPU_MASK_UM | _FPU_MASK_PM;
    const bool traps_enabled =
        (control & x87_masks) != x87_masks || (_mm_getcsr() & _MM_MASK_MASK) != _MM_MASK_MASK;
    std::fenv_t environment;
    if ((traps_enabled ? std::feholdexcept(&environment) : std::fegetenv(&environment)) != 0)
    {
        *logic_compat_darwin_error() = darwin_einval;
        return 0;
    }
    char* next = nullptr;
    errno = 0;
    const Float value = convert(input, &next, locale.get());
    const int parse_error = errno;
    // Stay below gdtoa's shortest decimal digit-truncation threshold (binary32: 115).
    // Darwin strtofp, Darling gdtoa and glibc differ on errno for tiny nonzero results.
    if (next - subject > 114 || std::fpclassify(value) == FP_SUBNORMAL ||
        (parse_error == ERANGE && value != 0 && std::isfinite(value)))
    {
        std::fesetenv(&environment);
        *logic_compat_darwin_error() = darwin_einval;
        return 0;
    }
    if (parse_error != 0 && parse_error != ERANGE)
    {
        std::fesetenv(&environment);
        errno = parse_error;
        finish_io_call(preserve.saved, true);
        return 0;
    }
    if (traps_enabled)
    {
        // feupdateenv can re-raise an SSE exception through x87. Execute the accepted
        // conversion with its original per-unit masks before publishing its result.
        std::fesetenv(&environment);
        errno = 0;
        const Float accepted = convert(input, end, locale.get());
        finish_io_call(preserve.saved, errno != 0);
        return accepted;
    }
    if (end)
    {
        *end = next;
    }
    if (parse_error == ERANGE)
    {
        *logic_compat_darwin_error() = darwin_erange;
    }
    return value;
}

} // namespace

NumericLocaleScope::NumericLocaleScope()
{
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    if (state.active)
    {
        std::terminate();
    }
    state.active = true;
}

NumericLocaleScope::~NumericLocaleScope()
{
    const PreserveHostErrno preserve;
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    state.active = false;
    state.live.clear();
}

LocaleHandle create_numeric_locale(int mask, const char* name, LocaleHandle base) noexcept
{
    const PreserveHostErrno preserve;
    if ((mask & ~darwin_all_mask) != 0 ||
        (name && std::strcmp(name, "C") != 0 && std::strcmp(name, "POSIX") != 0))
    {
        *logic_compat_darwin_error() = darwin_einval;
        return 0;
    }
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    // Darwin ignores base for LC_ALL_MASK and copies (never consumes) it for subsets.
    if (!state.active || (mask != darwin_all_mask && base != 0 && base != global_locale &&
                          !state.live.contains(base)))
    {
        *logic_compat_darwin_error() = darwin_einval;
        return 0;
    }
    auto locale = host_c_locale();
    if (!locale)
    {
        finish_io_call(preserve.saved, true);
        return 0;
    }
    if (state.next == global_locale)
    {
        *logic_compat_darwin_error() = darwin_enomem;
        return 0;
    }
    try
    {
        state.live.emplace(state.next, std::move(locale));
        return state.next++;
    }
    catch (const std::bad_alloc&)
    {
        *logic_compat_darwin_error() = darwin_enomem;
        return 0;
    }
}

int free_numeric_locale(LocaleHandle locale) noexcept
{
    const PreserveHostErrno preserve;
    auto& state = locales();
    const std::scoped_lock lock(state.mutex);
    if (state.live.erase(locale) == 0)
    {
        *logic_compat_darwin_error() = darwin_einval;
        return -1;
    }
    return 0;
}

float parse_locale_float(const char* input, char** end, LocaleHandle locale) noexcept
{
    return parse(input, end, locale, ::strtof_l);
}

double parse_locale_double(const char* input, char** end, LocaleHandle locale) noexcept
{
    return parse(input, end, locale, ::strtod_l);
}

long double parse_locale_long_double(const char* input, char** end, LocaleHandle locale) noexcept
{
    return parse(input, end, locale, ::strtold_l);
}

auto multibyte_max_length(LocaleHandle locale) noexcept -> i32
{
    return supports_locale(locale) ? 1 : 0;
}

auto mask_rune(i32 rune, unsigned long mask, LocaleHandle locale) noexcept -> i32
{
    // Negative runes bypass locale lookup. C/POSIX has no extended rune ranges.
    if (rune < 0 || !supports_locale(locale) || rune >= 256)
    {
        return 0;
    }
    return static_cast<i32>(default_rune_locale.rune_type[rune] & static_cast<u32>(mask));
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
