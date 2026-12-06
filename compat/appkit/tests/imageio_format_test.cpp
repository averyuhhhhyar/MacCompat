// SPDX-License-Identifier: GPL-3.0-or-later
#include "imageio_format.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

namespace
{
using Bytes = std::vector<std::uint8_t>;
using Frames = std::array<ImageIOFrame, imageio_max_frames>;

void put32(Bytes& bytes, std::size_t offset, std::uint32_t value)
{
    for (const unsigned shift : {24U, 16U, 8U, 0U})
    {
        bytes.at(offset++) = static_cast<std::uint8_t>(value >> shift);
    }
}

Bytes png_header(std::uint32_t dimension)
{
    Bytes bytes{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
    bytes.resize(33);
    put32(bytes, 16, dimension);
    put32(bytes, 20, dimension);
    return bytes;
}

void append_record(Bytes& icns, std::string_view type, const Bytes& contents)
{
    const auto offset = icns.size();
    icns.insert(icns.end(), type.begin(), type.end());
    icns.resize(icns.size() + 4);
    icns.insert(icns.end(), contents.begin(), contents.end());
    put32(icns, offset + 4, static_cast<std::uint32_t>(icns.size() - offset));
    put32(icns, 4, static_cast<std::uint32_t>(icns.size()));
}

int scan(const Bytes& bytes, Frames& frames)
{
    return imageio_png_frames(bytes.data(), bytes.size(), frames.data());
}

TEST(ImageIOFormat, IndexesStandalonePngAndChecksHeaderBounds)
{
    Frames frames;
    auto png = png_header(32);
    ASSERT_EQ(scan(png, frames), 1);
    EXPECT_EQ(frames[0].offset, 0);
    EXPECT_EQ(frames[0].width, 32);
    png.pop_back();
    EXPECT_EQ(scan(png, frames), -1);
    EXPECT_EQ(scan(png_header(0), frames), -1);
    EXPECT_EQ(scan(png_header(imageio_max_dimension + 1), frames), -1);
}

TEST(ImageIOFormat, IndexesPngRecordsInOrderAndRejectsTruncatedRecords)
{
    Frames frames;
    Bytes icns{'i', 'c', 'n', 's', 0, 0, 0, 0};
    append_record(icns, "TOC ", {});
    EXPECT_EQ(scan(icns, frames), 0);
    append_record(icns, "icp5", png_header(32));
    append_record(icns, "icp4", png_header(16));
    ASSERT_EQ(scan(icns, frames), 2);
    EXPECT_EQ(frames[0].width, 32);
    EXPECT_EQ(frames[1].width, 16);
    const auto truncated = frames[1].offset - 1;
    icns.resize(truncated);
    put32(icns, 4, static_cast<std::uint32_t>(truncated));
    EXPECT_EQ(scan(icns, frames), -1);
}

TEST(ImageIOFormat, EnforcesFrameAndPixelBudgets)
{
    Frames frames;
    Bytes icons{'i', 'c', 'n', 's', 0, 0, 0, 0};
    for (int i = 0; i < imageio_max_frames; ++i)
    {
        append_record(icons, "icp4", png_header(16));
    }
    EXPECT_EQ(scan(icons, frames), imageio_max_frames);
    append_record(icons, "icp4", png_header(16));
    EXPECT_EQ(scan(icons, frames), -1);

    Bytes large_icons{'i', 'c', 'n', 's', 0, 0, 0, 0};
    for (int i = 0; i < 5; ++i)
    {
        append_record(large_icons, "ic10", png_header(imageio_max_dimension));
    }
    EXPECT_EQ(scan(large_icons, frames), -1);
}
} // namespace
