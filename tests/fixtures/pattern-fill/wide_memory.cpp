// SPDX-License-Identifier: GPL-3.0-or-later
using Size = decltype(sizeof(0));
static_assert(sizeof(Size) == 8 && sizeof(wchar_t) == 4 && alignof(wchar_t) == 4 &&
              wchar_t(-1) < 0);

// Observe the Intel return register of the private zero-fill entry point.
extern "C" void* intel_bzero(void*, Size) asm("___bzero");
extern "C" wchar_t* wmemchr(const wchar_t*, wchar_t, Size);
extern "C" int wmemcmp(const wchar_t*, const wchar_t*, Size);
extern "C" Size wcslen(const wchar_t*);

namespace
{
bool clears_only_requested_bytes(Size count)
{
    alignas(wchar_t) unsigned char storage[72];
    for (auto& byte : storage)
        byte = 0xa7;
    auto* first = storage + 3;
    if (intel_bzero(first, count) != first)
        return false;
    for (Size i = 0; i < sizeof(storage); ++i)
    {
        if (storage[i] != (i >= 3 && i < 3 + count ? 0 : 0xa7))
            return false;
    }
    return true;
}
} // namespace

int main()
{
    for (Size n = 0; n <= 65; ++n)
        if (!clears_only_requested_bytes(n))
            return 1;

    constexpr wchar_t text[] = {0x10441, L'\0', -1, 0x10441, 0x20441, -1};
    const auto* const first = text + 1;
    if (wmemchr(first, L'\0', 0) != nullptr || wmemchr(first, L'\0', 1) != first ||
        wmemchr(first, -1, 5) != first + 1 || wmemchr(first, 0x10441, 3) != first + 2 ||
        wmemchr(first, 0x20441, 3) != nullptr || wmemchr(first, 0x20441, 4) != first + 3)
        return 2;

    constexpr wchar_t other[] = {L'\0', -1, 0x20441, -1};
    if (wmemcmp(text, other, 0) != 0 || wmemcmp(first, other, 2) != 0 ||
        wmemcmp(first, other, 4) >= 0 || wmemcmp(other, first, 4) <= 0 ||
        wmemcmp(first + 1, text, 1) >= 0 || wmemcmp(text, first + 1, 1) <= 0)
        return 3;
    constexpr wchar_t terminated[] = {0x10441, -1, L'\0', L'x', L'\0'};
    if (wcslen(terminated) != 2 || wcslen(terminated + 2) != 0 || wcslen(terminated + 3) != 1)
        return 4;
    return 0;
}
