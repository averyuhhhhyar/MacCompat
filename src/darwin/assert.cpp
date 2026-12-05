// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/assert.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

void logic_compat_darwin_assert_rtn(const char* function, const char* file, int line,
                                    const char* expression) noexcept
{
    const char* const location = file ? file : "?";
    const char* const condition = expression ? expression : "?";

    // Pre-UNIX03 assert uses an all-ones pointer instead of a function name.
    if (reinterpret_cast<std::uintptr_t>(function) == UINTPTR_MAX)
    {
        std::fprintf(stderr, "%s:%d: failed assertion `%s'\n", location, line, condition);
    }
    else if (!function)
    {
        std::fprintf(stderr, "Assertion failed: (%s), file %s, line %d.\n", condition, location,
                     line);
    }
    else
    {
        std::fprintf(stderr, "Assertion failed: (%s), function %s, file %s, line %d.\n", condition,
                     function, location, line);
    }
    std::fflush(stderr);
    std::abort();
}
