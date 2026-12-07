// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <algorithm>
#include <array>
#include <bzlib.h>

#include <gtest/gtest.h>

namespace
{

TEST(Bzip2Image, OnlyExportsSixNativeStreamEntryPoints)
{
    using namespace logic_compat::macho;
    const auto images = logic_compat::runtime::host_images();
    const auto image =
        std::ranges::find(images, "/usr/lib/libbz2.1.0.dylib", &HostImage::install_name);
    ASSERT_NE(image, images.end());
    EXPECT_EQ(image->resolve, nullptr);
    EXPECT_FALSE(image->deferred);
    const std::array expected{
        host_function("_BZ2_bzCompressInit", &BZ2_bzCompressInit),
        host_function("_BZ2_bzCompress", &BZ2_bzCompress),
        host_function("_BZ2_bzCompressEnd", &BZ2_bzCompressEnd),
        host_function("_BZ2_bzDecompressInit", &BZ2_bzDecompressInit),
        host_function("_BZ2_bzDecompress", &BZ2_bzDecompress),
        host_function("_BZ2_bzDecompressEnd", &BZ2_bzDecompressEnd),
    };
    ASSERT_EQ(image->symbols.size(), expected.size());
    for (const auto& native : expected)
    {
        const auto symbol = std::ranges::find(image->symbols, native.name, &HostSymbol::name);
        ASSERT_NE(symbol, image->symbols.end()) << native.name;
        EXPECT_EQ(symbol->address, native.address) << native.name;
        EXPECT_EQ(symbol->size, 0U) << native.name;
    }
}

} // namespace
