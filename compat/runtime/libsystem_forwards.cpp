// SPDX-License-Identifier: GPL-3.0-or-later
#include "host_images_internal.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>

#include <unistd.h>

namespace logic_compat::runtime
{

void append_libsystem_forwards(std::vector<macho::HostSymbol>& exports)
{
    static_assert(sizeof(usize) == 8 && sizeof(void*) == 8);
    static_assert(std::numeric_limits<wchar_t>::is_signed && sizeof(wchar_t) == 4 &&
                  alignof(wchar_t) == 4);
    const std::array approved{
        function("_getpid", static_cast<i32 (*)()>(&::getpid)),
        function("_geteuid", static_cast<u32 (*)()>(&::geteuid)),
        function("_memcpy", static_cast<void* (*)(void*, const void*, usize)>(&std::memcpy)),
        function("_memmove", static_cast<void* (*)(void*, const void*, usize)>(&std::memmove)),
        function("_memset", static_cast<void* (*)(void*, int, usize)>(&std::memset)),
        function("_memcmp", static_cast<int (*)(const void*, const void*, usize)>(&std::memcmp)),
        function("_memchr", static_cast<void* (*)(void*, int, usize)>(&std::memchr)),
        function("_wmemchr",
                 static_cast<const wchar_t* (*)(const wchar_t*, wchar_t, usize)>(&std::wmemchr)),
        function("_wmemcmp", &std::wmemcmp),
        function("_wcslen", static_cast<usize (*)(const wchar_t*)>(&std::wcslen)),
        function("_strnlen", static_cast<usize (*)(const char*, usize)>(&::strnlen)),
        function("_strcat", static_cast<char* (*)(char*, const char*)>(&std::strcat)),
        function("_strncat", static_cast<char* (*)(char*, const char*, usize)>(&std::strncat)),
        function("_arc4random", static_cast<u32 (*)()>(&::arc4random)),
        function("_free", static_cast<void (*)(void*)>(&std::free)),
        function("_arc4random_buf", &::arc4random_buf),
        function("_strlen", static_cast<usize (*)(const char*)>(&std::strlen)),
        function("_strcmp", static_cast<int (*)(const char*, const char*)>(&std::strcmp)),
        function("_strncmp", static_cast<int (*)(const char*, const char*, usize)>(&std::strncmp)),
        function("_strchr", static_cast<char* (*)(char*, int)>(&std::strchr)),
        function("_strrchr", static_cast<char* (*)(char*, int)>(&std::strrchr)),
        function("_strstr", static_cast<char* (*)(char*, const char*)>(&std::strstr)),
        function("_strcpy", static_cast<char* (*)(char*, const char*)>(&std::strcpy)),
        function("_strncpy", static_cast<char* (*)(char*, const char*, usize)>(&std::strncpy)),
        function("_arc4random_uniform", &::arc4random_uniform),
    };
    for (const auto& forward : approved)
    {
        if (std::ranges::find(exports, forward.name, &macho::HostSymbol::name) == exports.end())
        {
            exports.push_back(forward);
        }
    }
}

} // namespace logic_compat::runtime
