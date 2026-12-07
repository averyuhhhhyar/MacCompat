// SPDX-License-Identifier: GPL-3.0-or-later
#include <string>

int main()
{
    const std::wstring original(L"track:\u03a9/track:\u03a9", 15);
    std::wstring edited(original);
    edited[0] = L'T';
    edited.append(L"/\0\U0001d11e", 3);

    if (original.size() != 15 || original[0] != L't' || edited.size() != 18 || edited[0] != L'T')
    {
        return 21;
    }

    // This range starts in the copy and ends past the NUL in the appended suffix.
    constexpr wchar_t join[] = L"\u03a9/\0\U0001d11e";
    if (edited.find(join, 0, 4) != 14 || edited.find(join, 15, 4) != std::wstring::npos)
    {
        return 22;
    }
    if (edited.compare(14, 4, join, 4) != 0 ||
        edited.compare(14, 4, L"\u03a9/\0\U0001d11f", 4) >= 0)
    {
        return 23;
    }
    return 73;
}
