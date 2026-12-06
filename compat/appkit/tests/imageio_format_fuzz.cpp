// SPDX-License-Identifier: GPL-3.0-or-later
#include "imageio_format.h"
#include "imageio_icns_rgb.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* bytes, std::size_t size)
{
    ImageIOFrame frames[imageio_max_frames];
    const auto count = imageio_frames(bytes, size, true, frames);
    if (count < -1 || count > imageio_max_frames)
    {
        std::abort();
    }
    for (int index = 0; index < count; ++index)
    {
        const auto& frame = frames[index];
        if (frame.offset > size || frame.size > size - frame.offset)
        {
            std::abort();
        }
        if (frame.legacy_type)
        {
            std::array<std::uint8_t, 128 * 128 * 4> rgba;
            const auto pixels = static_cast<std::size_t>(frame.width) * frame.height;
            if (pixels > rgba.size() / 4 || frame.mask_offset > size ||
                (frame.mask_offset && pixels > size - frame.mask_offset))
            {
                std::abort();
            }
            const auto* mask = frame.mask_offset ? bytes + frame.mask_offset : nullptr;
            if (!imageio_decode_icns_rgb(bytes + frame.offset, frame.size, mask, pixels,
                                         rgba.data()))
            {
                std::abort();
            }
        }
        else if (!imageio_is_png(bytes + frame.offset, frame.size))
        {
            std::abort();
        }
    }
    return 0;
}
