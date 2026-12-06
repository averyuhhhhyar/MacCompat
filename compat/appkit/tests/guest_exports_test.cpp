// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/guest_exports.hpp>

#include <algorithm>
#include <cstdint>

#include <gtest/gtest.h>

namespace
{

TEST(AppKitGuestExports, ProvidesCallableFunctionsAndPointerSizedDataSlots)
{
    using logic_compat::macho::HostSymbol;
    const auto exports = logic_compat::appkit::guest_exports();
    const auto idle = std::ranges::find(
        exports.core_graphics, "_CGEventSourceSecondsSinceLastEventType", &HostSymbol::name);
    ASSERT_NE(idle, exports.core_graphics.end());
    ASSERT_NE(idle->address, 0U);
    EXPECT_EQ(idle->size, 0U);
    using IdleQuery = double (*)(std::int32_t, std::uint32_t) noexcept;
    EXPECT_EQ(reinterpret_cast<IdleQuery>(idle->address)(-1, 0xFFFFFFFFU), 0.0);

    const auto pixel_width =
        std::ranges::find(exports.image_io, "_kCGImagePropertyPixelWidth", &HostSymbol::name);
    ASSERT_NE(pixel_width, exports.image_io.end());
    EXPECT_NE(pixel_width->address, 0U);
    EXPECT_EQ(pixel_width->size, sizeof(void*));
}

} // namespace
