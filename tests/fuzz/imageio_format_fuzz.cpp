// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/appkit/gnustep/imageio_format.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* bytes, std::size_t size)
{
    ImageIOFrame frames[imageio_max_frames];
    const auto count = imageio_png_frames(bytes, size, frames);
    if (count > imageio_max_frames)
    {
        std::abort();
    }
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto& frame = frames[index];
        if (frame.offset > size || frame.size > size - frame.offset ||
            !imageio_is_png(bytes + frame.offset, frame.size))
        {
            std::abort();
        }
    }
    return 0;
}
