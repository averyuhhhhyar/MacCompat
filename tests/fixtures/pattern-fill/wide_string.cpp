// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_STRING_VIEW
#include <string_view>
using Text = std::wstring_view;
#else
#include <string>
using Text = std::wstring;
#endif

namespace
{
bool matches(const Text& text, const wchar_t* needle)
{
    return text.find(needle, 0, 3) == 4 && text.find(needle, 5, 3) == Text::npos &&
           text.compare(4, 3, needle, 3) == 0 && text.compare(0, 3, needle, 3) < 0;
}
} // namespace

int main()
{
    const wchar_t data[]{0x10441, 0, -1, 0x20441, 0x10441, 0, 5, -1};
    const wchar_t needle[]{0x10441, 0, 5};
    return matches(Text(data, 8), needle) ? 73 : 2;
}
