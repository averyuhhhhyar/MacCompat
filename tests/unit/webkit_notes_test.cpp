// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/appkit/gnustep/webkit_notes.h"

#include <gtest/gtest.h>

#include <string>
#include <string_view>

namespace
{
bool extract(std::string_view html, std::string& output)
{
    return logic_compat_extract_html_notes(
        html.data(), html.size(),
        [](void* context, const char* text, std::size_t size)
        {
            static_cast<std::string*>(context)->append(text, size);
        },
        &output);
}

TEST(WebKitNotes, PreservesReadableTextAndIgnoresResourceMarkup)
{
    std::string output;
    EXPECT_TRUE(extract("<!DOCTYPE html SYSTEM 'file:///nonexistent.dtd'>"
                        "<head><title>Hidden</title></head><h1>H&eacute;llo</h1>"
                        "<p>Read <b>these</b> notes &amp; enjoy.</p>"
                        "<iframe src='file:///nonexistent'><p>Embedded</p></iframe>"
                        "<style>Hidden</style><script>Hidden</script><img src='https://invalid/'>"
                        "<ul><li>First</li><li>Second</li></ul>",
                        output));
    EXPECT_EQ(output, "Héllo\nRead these notes & enjoy.\n- First\n- Second");
}

TEST(WebKitNotes, RejectsOversizedEmbeddedNulAndDeepContent)
{
    std::string output;
    EXPECT_TRUE(extract({}, output));
    EXPECT_FALSE(extract(std::string(logic_notes_input_limit + 1, 'x'), output));
    EXPECT_FALSE(extract(std::string_view("visible\0hidden", 14), output));
    std::string nested;
    for (unsigned i = 0; i < 120; ++i)
    {
        nested += "<div>";
    }
    nested += "deep";
    EXPECT_FALSE(extract(nested, output));
    EXPECT_TRUE(output.empty());
}
} // namespace
