// SPDX-License-Identifier: GPL-3.0-or-later
#include "imageio_format.h"
#include "imageio_icns_rgb.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

namespace
{
using Bytes = std::vector<std::uint8_t>;
using Frames = std::array<ImageIOFrame, imageio_max_frames>;
const Bytes red_16x16_rle{253, 255, 253, 255, 253, 0, 253, 0, 253, 0, 253, 0};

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

int scan(const Bytes& bytes, Frames& frames, bool include_legacy_rgb = false)
{
    return imageio_frames(bytes.data(), bytes.size(), include_legacy_rgb, frames.data());
}

TEST(ImageIOFormat, IndexesStandalonePngAndChecksHeaderBounds)
{
    Frames frames;
    auto png = png_header(32);
    ASSERT_EQ(scan(png, frames), 1);
    EXPECT_EQ(frames[0].offset, 0);
    EXPECT_EQ(frames[0].width, 32);
    EXPECT_EQ(frames[0].icns_scale, 0);
    png.pop_back();
    EXPECT_EQ(scan(png, frames), -1);
    EXPECT_EQ(scan(png_header(0), frames), -1);
    EXPECT_EQ(scan(png_header(imageio_max_dimension + 1), frames), -1);
}

TEST(ImageIOFormat, DistinguishesOptionalAndCriticalPngChecksumErrors)
{
    const Bytes red_png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0,    0,    0,    13,
                        'I',  'H', 'D', 'R', 0,    0,    0,    1,    0,    0,    0,    1,
                        8,    2,   0,   0,   0,    0x90, 0x77, 0x53, 0xde, 0,    0,    0,
                        12,   'I', 'D', 'A', 'T',  0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0,
                        0,    3,   1,   1,   0,    0xc9, 0xfe, 0x92, 0xef, 0,    0,    0,
                        0,    'I', 'E', 'N', 'D',  0xae, 0x42, 0x60, 0x82};
    // Optional pixel density metadata, with an intentionally incorrect checksum.
    const Bytes density{0,    0, 0, 9,    'p',  'H', 'Y', 's', 0, 0, 0x0b,
                        0x13, 0, 0, 0x0b, 0x13, 1,   0,   0,   0, 0};
    auto png = red_png;
    ASSERT_TRUE(imageio_has_complete_png_chunks(png.data(), png.size()));
    png.insert(png.begin() + 33, density.begin(), density.end());
    EXPECT_TRUE(imageio_has_complete_png_chunks(png.data(), png.size()));
    png.back() ^= 1;
    EXPECT_FALSE(imageio_has_complete_png_chunks(png.data(), png.size()));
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

TEST(ImageIOFormat, IndexesLegacyAndPngTogetherWithSeparatePixelSizesAndScales)
{
    Frames frames;
    Bytes icns{'i', 'c', 'n', 's', 0, 0, 0, 0};
    append_record(icns, "ic11", png_header(32));
    append_record(icns, "is32", red_16x16_rle);
    append_record(icns, "icp5", png_header(32));
    append_record(icns, "s8mk", Bytes(256, 127));
    ASSERT_EQ(scan(icns, frames, true), 3);
    EXPECT_EQ(frames[0].width, 32);
    EXPECT_EQ(frames[0].icns_scale, 2);
    EXPECT_EQ(frames[1].width, 16);
    EXPECT_NE(frames[1].legacy_type, 0);
    ASSERT_NE(frames[1].mask_offset, 0);
    EXPECT_EQ(icns.at(frames[1].mask_offset), 127);
    EXPECT_EQ(frames[2].width, 32);
    EXPECT_EQ(frames[2].icns_scale, 1);
    ASSERT_EQ(scan(icns, frames), 2);
    EXPECT_EQ(frames[1].icns_scale, 1);
}

TEST(ImageIOFormat, IgnoresUnsupportedNativeEncodings)
{
    Frames frames;
    const Bytes jpeg2000{0xff, 0x4f, 0xff, 0x51};
    Bytes icns{'i', 'c', 'n', 's', 0, 0, 0, 0};
    append_record(icns, "ic08", jpeg2000);
    append_record(icns, "is32", jpeg2000);
    append_record(icns, "ics8", Bytes(256, 0));
    // A raw RGB frame can have the same length and bytes as a valid RLE stream.
    Bytes raw;
    for (std::uint8_t channel : {64, 96, 128})
    {
        for (unsigned packet = 0; packet < 2; ++packet)
        {
            raw.push_back(125);
            raw.insert(raw.end(), 126, channel);
        }
        raw.push_back(129);
        raw.push_back(channel);
    }
    ASSERT_EQ(raw.size(), 256 * 3);
    ASSERT_TRUE(imageio_icns_rgb_planes(raw.data(), raw.size(), 256, nullptr));
    append_record(icns, "is32", raw);
    EXPECT_EQ(scan(icns, frames, true), 0);
    append_record(icns, "icp4", png_header(16));
    EXPECT_EQ(scan(icns, frames, true), 1);
}

TEST(ImageIOFormat, IndexesRleWithAConflictingJpeg2000Signature)
{
    Frames frames;
    Bytes icns{'i', 'c', 'n', 's', 0, 0, 0, 0};
    Bytes rgb{255, 79, 255, 81};
    // The two initial 130-sample runs match the JPEG 2000 codestream signature.
    // Each plane ends with a 114-sample run after the remaining full runs.
    for (const int full_runs : {5, 7, 7})
    {
        for (int run = 0; run < full_runs; ++run)
        {
            rgb.insert(rgb.end(), {255, 0});
        }
        rgb.insert(rgb.end(), {239, 0});
    }
    append_record(icns, "il32", rgb);
    ASSERT_EQ(scan(icns, frames, true), 1);
    ASSERT_NE(frames[0].legacy_type, 0);
    std::array<std::uint8_t, 32 * 32 * 4> rgba{};
    ASSERT_TRUE(imageio_decode_icns_rgb(icns.data() + frames[0].offset, frames[0].size, nullptr,
                                        32 * 32, rgba.data()));
    EXPECT_EQ(rgba[0], 79);
    EXPECT_EQ(rgba[130 * 4], 81);
}

TEST(ImageIOFormat, DoesNotDecodeACompletePngAsLegacyRgb)
{
    // Synthetic red 16×16 PNG with a private chunk chosen so that the entire file also
    // parses as three RLE planes. The final RLE literal consumes the chunk CRC and IEND.
    const Bytes png{
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
        0x44, 0x52, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x10, 0x08, 0x02, 0x00, 0x00,
        0x00, 0x90, 0x91, 0x68, 0x36, 0x00, 0x00, 0x00, 0x17, 0x49, 0x44, 0x41, 0x54, 0x78,
        0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0x40, 0x12, 0x22, 0x4d, 0xf5, 0xa8, 0x86, 0x51, 0x0d,
        0x43, 0x4a, 0x03, 0x00, 0x90, 0xf9, 0xff, 0x01, 0xf9, 0xe1, 0xfa, 0x78, 0x00, 0x00,
        0x00, 0x13, 0x76, 0x70, 0x41, 0x67, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0x00,
        0xa0, 0x00, 0xff, 0x00, 0xfb, 0x00, 0xff, 0x00, 0xeb, 0x00, 0x0f, 0xcb, 0xa3, 0x17,
        0xa4, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    };
    ASSERT_TRUE(imageio_icns_rgb_planes(png.data(), png.size(), 16 * 16, nullptr));
    Frames frames;
    ASSERT_EQ(scan(png, frames), 1);
    Bytes icns{'i', 'c', 'n', 's', 0, 0, 0, 0};
    append_record(icns, "is32", png);
    EXPECT_EQ(scan(icns, frames, true), 0);
    append_record(icns, "icp4", png);
    ASSERT_EQ(scan(icns, frames, true), 1);
    EXPECT_EQ(frames[0].legacy_type, 0);

    auto rgb = png;
    constexpr std::size_t private_chunk_length_offset = 68;
    rgb[private_chunk_length_offset] = 0xff;
    append_record(icns, "is32", rgb);
    rgb = png;
    rgb.back() ^= 1; // Alter the IEND CRC without changing any RLE packet boundaries.
    append_record(icns, "is32", rgb);
    ASSERT_EQ(scan(icns, frames, true), 3);
    EXPECT_NE(frames[1].legacy_type, 0);
    EXPECT_NE(frames[2].legacy_type, 0);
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
    for (int i = 0; i < 4; ++i)
    {
        append_record(large_icons, "ic10", png_header(imageio_max_dimension));
    }
    EXPECT_EQ(scan(large_icons, frames, true), 4);
    append_record(large_icons, "is32", red_16x16_rle);
    EXPECT_EQ(scan(large_icons, frames, true), -1);
    EXPECT_EQ(scan(large_icons, frames), 4);
    append_record(large_icons, "ic10", png_header(imageio_max_dimension));
    EXPECT_EQ(scan(large_icons, frames), -1);

    Bytes native_icons{'i', 'c', 'n', 's', 0, 0, 0, 0};
    for (int i = 0; i < imageio_max_frames + 1; ++i)
    {
        append_record(native_icons, "is32", red_16x16_rle);
    }
    EXPECT_EQ(scan(native_icons, frames, true), -1);
}

TEST(ImageIOFormat, BoundsLegacyRunsAndAppliesTheAlphaMask)
{
    const Bytes rgb{128, 255, 2, 3, 4, 5, 128, 1};
    const Bytes mask{0, 128, 255};
    std::array<std::uint8_t, 12> rgba{};
    ASSERT_TRUE(imageio_decode_icns_rgb(rgb.data(), rgb.size(), mask.data(), 3, rgba.data()));
    EXPECT_EQ(rgba, (decltype(rgba){255, 3, 1, 0, 255, 4, 1, 128, 255, 5, 1, 255}));
    EXPECT_TRUE(imageio_decode_icns_rgb(rgb.data(), rgb.size(), nullptr, 3, rgba.data()));
    EXPECT_EQ(rgba[3], 255);
    EXPECT_FALSE(imageio_decode_icns_rgb(rgb.data(), rgb.size(), nullptr, 2, rgba.data()));
    EXPECT_FALSE(imageio_decode_icns_rgb(rgb.data(), rgb.size() - 1, nullptr, 3, rgba.data()));
    auto trailing = rgb;
    trailing.push_back(0);
    EXPECT_FALSE(
        imageio_decode_icns_rgb(trailing.data(), trailing.size(), nullptr, 3, rgba.data()));
}
} // namespace
