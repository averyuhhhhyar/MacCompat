// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum
{
    imageio_max_input = 16 * 1024 * 1024,
    imageio_max_frames = 32,
    imageio_max_dimension = 1024,
    imageio_max_pixels = 4 * 1024 * 1024
};

typedef struct ImageIOFrame
{
    size_t offset, size;
    uint32_t width, height;
} ImageIOFrame;

static inline uint32_t imageio_big_endian(const uint8_t* bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) |
           bytes[3];
}

static inline int imageio_is_png(const uint8_t* bytes, size_t size)
{
    return size >= 8 && memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) == 0;
}

static inline int imageio_png_frame(const uint8_t* bytes, ImageIOFrame* frame)
{
    // Signature, the fixed-size IHDR chunk (including its CRC).
    if (frame->size < 33 || imageio_big_endian(bytes + 8) != 13 ||
        memcmp(bytes + 12, "IHDR", 4) != 0)
    {
        return 0;
    }
    frame->width = imageio_big_endian(bytes + 16);
    frame->height = imageio_big_endian(bytes + 20);
    return frame->width > 0 && frame->height > 0 && frame->width <= imageio_max_dimension &&
           frame->height <= imageio_max_dimension;
}

static inline int imageio_icns_image_type(const uint8_t* tag)
{
    return (memcmp(tag, "icp", 3) == 0 && tag[3] >= '4' && tag[3] <= '6') ||
           (memcmp(tag, "ic0", 3) == 0 && tag[3] >= '7' && tag[3] <= '9') ||
           (memcmp(tag, "ic1", 3) == 0 && tag[3] >= '0' && tag[3] <= '4');
}

// Index PNG frames in order. Zero is a well-framed ICNS without PNGs;
// -1 means invalid or unsupported input. frames has imageio_max_frames entries.
static inline int imageio_png_frames(const uint8_t* bytes, size_t size, ImageIOFrame* frames)
{
    if (!bytes || size < 8 || size > imageio_max_input)
    {
        return -1;
    }
    if (imageio_is_png(bytes, size))
    {
        frames[0].offset = 0;
        frames[0].size = size;
        return imageio_png_frame(bytes, frames) ? 1 : -1;
    }
    if (size == 8 || memcmp(bytes, "icns", 4) != 0 || imageio_big_endian(bytes + 4) != size)
    {
        return -1;
    }
    int count = 0;
    size_t remaining_pixels = imageio_max_pixels;
    for (size_t offset = 8; offset < size;)
    {
        if (size - offset < 8)
        {
            return -1;
        }
        const uint8_t* record = bytes + offset;
        const size_t record_size = imageio_big_endian(record + 4);
        if (record_size < 8 || record_size > size - offset)
        {
            return -1;
        }
        if (imageio_icns_image_type(record) && imageio_is_png(record + 8, record_size - 8))
        {
            if (count == imageio_max_frames)
            {
                return -1;
            }
            ImageIOFrame* frame = &frames[count];
            frame->offset = offset + 8;
            frame->size = record_size - 8;
            if (!imageio_png_frame(record + 8, frame) ||
                (size_t)frame->width * frame->height > remaining_pixels)
            {
                return -1;
            }
            remaining_pixels -= (size_t)frame->width * frame->height;
            ++count;
        }
        offset += record_size;
    }
    return count;
}
