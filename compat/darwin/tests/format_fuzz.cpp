// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>

// Use only conversions common to Darwin and Linux in the C locale. Keep every format
// paired with correctly promoted arguments; arbitrary bytes are values, never varargs types.
extern "C" int LLVMFuzzerTestOneInput(const u8* data, usize size)
{
    if (size < 8)
        return 0;
    const unsigned value =
        (unsigned{data[0]} << 24) | (unsigned{data[1]} << 16) | (unsigned{data[2]} << 8) | data[3];
    const int width = static_cast<int>(data[4]) - 128;
    const int precision = static_cast<int>(data[5]) - 8;
    const usize capacity = data[6] % 65;
    std::string text(reinterpret_cast<const char*>(data + 8), size - 8);
    std::array<char, 66> expected, actual;
    expected.fill('#');
    actual.fill('#');
    const auto check = [&](const char* format, auto... args)
    {
        const int reference = std::snprintf(expected.data() + 1, capacity, format, args...);
        *logic_compat_darwin_error() = 71;
        const int result =
            logic_compat::darwin::print_string(actual.data() + 1, capacity, format, args...);
        if (reference < 0 || result != reference || actual != expected ||
            *logic_compat_darwin_error() != 71)
            std::abort();
    };
    switch (data[7] % 5)
    {
    case 0:
        check("[%#*.*x]", width, precision, value);
        break;
    case 1:
        check("%+*.*d", width, precision, static_cast<int>(value));
        break;
    case 2:
        check("%*.*s", width, precision, text.c_str());
        break;
    case 3:
        check("%c|%#llo|%.0u", static_cast<int>(data[0]), static_cast<unsigned long long>(value),
              value);
        break;
    case 4:
        check("%lu:%%:%.*s:%d", static_cast<unsigned long>(value), precision, text.c_str(), width);
        break;
    }
    return 0;
}
