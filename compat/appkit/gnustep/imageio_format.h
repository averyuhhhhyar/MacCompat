// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "imageio_icns_rgb.h"

#include <stdbool.h>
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
    size_t mask_offset;
    uint32_t width, height;
    unsigned icns_scale;
    unsigned legacy_type;
} ImageIOFrame;

// Legacy tags and masks correspond to GNUstep's NSBitmapImageRep+ICNS.m.
static const struct
{
    char rgb[5];
    char mask[5];
    uint32_t dimension;
    size_t prefix_size;
} icns_legacy_types[] = {
    {"is32", "s8mk", 16, 0},
    {"il32", "l8mk", 32, 0},
    {"ih32", "h8mk", 48, 0},
    {"it32", "t8mk", 128, 4},
};

static inline uint32_t imageio_big_endian(const uint8_t* bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) |
           bytes[3];
}

static inline int imageio_is_png(const uint8_t* bytes, size_t size)
{
    return size >= 8 && memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) == 0;
}

static inline bool imageio_has_png_header(const uint8_t* bytes, size_t size)
{
    // Signature, the fixed-size IHDR chunk (including its CRC).
    return size >= 33 && imageio_is_png(bytes, size) && imageio_big_endian(bytes + 8) == 13 &&
           memcmp(bytes + 12, "IHDR", 4) == 0;
}

static inline uint32_t imageio_png_crc(const uint8_t* bytes, size_t size)
{
    uint32_t crc = UINT32_MAX;
    for (size_t index = 0; index < size; ++index)
    {
        crc ^= bytes[index];
        for (int bit = 0; bit < 8; ++bit)
        {
            crc = (crc >> 1) ^ ((crc & 1) ? UINT32_C(0xedb88320) : 0);
        }
    }
    return ~crc;
}

static inline bool imageio_has_complete_png_chunks(const uint8_t* bytes, size_t size)
{
    if (!imageio_has_png_header(bytes, size))
    {
        return false;
    }
    bool saw_image_data = false;
    for (size_t offset = 8; size - offset >= 12;)
    {
        const size_t length = imageio_big_endian(bytes + offset);
        if (length > size - offset - 12)
        {
            return false;
        }
        const uint8_t* tag = bytes + offset + 4;
        // GNUstep's PNG decoder uses libpng's default: a damaged optional
        // chunk can be discarded without rejecting the image.
        const bool critical = (tag[0] & 0x20) == 0;
        if (critical && imageio_png_crc(tag, length + 4) != imageio_big_endian(tag + length + 4))
        {
            return false;
        }
        offset += length + 12;
        if (memcmp(tag, "IEND", 4) == 0)
        {
            return saw_image_data && length == 0 && offset == size;
        }
        saw_image_data |= memcmp(tag, "IDAT", 4) == 0;
    }
    return false;
}

static inline int imageio_png_frame(const uint8_t* bytes, ImageIOFrame* frame)
{
    if (!imageio_has_png_header(bytes, frame->size))
    {
        return 0;
    }
    frame->width = imageio_big_endian(bytes + 16);
    frame->height = imageio_big_endian(bytes + 20);
    return frame->width > 0 && frame->height > 0 && frame->width <= imageio_max_dimension &&
           frame->height <= imageio_max_dimension;
}

static inline unsigned imageio_icns_png_scale(const uint8_t* tag)
{
    if (memcmp(tag, "ic1", 3) == 0 && tag[3] >= '0' && tag[3] <= '4')
    {
        return 2;
    }
    return (memcmp(tag, "icp", 3) == 0 && tag[3] >= '4' && tag[3] <= '6') ||
           (memcmp(tag, "ic0", 3) == 0 && tag[3] >= '7' && tag[3] <= '9');
}

// Index supported frames in file order under one budget. Zero is a well-framed ICNS without
// supported frames; -1 is invalid or over budget. frames has imageio_max_frames entries.
static inline int imageio_frames(const uint8_t* bytes, size_t size, bool include_legacy_rgb,
                                 ImageIOFrame* frames)
{
    if (!bytes || size < 8 || size > imageio_max_input)
    {
        return -1;
    }
    if (imageio_is_png(bytes, size))
    {
        const ImageIOFrame png = {0, size, 0, 0, 0, 0, 0};
        frames[0] = png;
        return imageio_png_frame(bytes, frames) ? 1 : -1;
    }
    if (size == 8 || memcmp(bytes, "icns", 4) != 0 || imageio_big_endian(bytes + 4) != size)
    {
        return -1;
    }
    enum
    {
        legacy_type_count = sizeof(icns_legacy_types) / sizeof(icns_legacy_types[0])
    };
    size_t masks[legacy_type_count] = {0};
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
        ImageIOFrame frame = {offset + 8, record_size - 8, 0, 0, 0, 0, 0};
        const uint8_t* payload = bytes + frame.offset;
        const unsigned png_scale = imageio_icns_png_scale(record);
        if (png_scale && imageio_is_png(payload, frame.size))
        {
            frame.icns_scale = png_scale;
            if (!imageio_png_frame(payload, &frame))
            {
                return -1;
            }
        }
        else if (include_legacy_rgb)
        {
            for (unsigned i = 0; i < legacy_type_count; ++i)
            {
                const uint32_t dimension = icns_legacy_types[i].dimension;
                if (memcmp(record, icns_legacy_types[i].mask, 4) == 0)
                {
                    if (frame.size == (size_t)dimension * dimension && !masks[i])
                    {
                        masks[i] = frame.offset;
                    }
                    break;
                }
                if (memcmp(record, icns_legacy_types[i].rgb, 4) != 0)
                {
                    continue;
                }
                const size_t prefix = icns_legacy_types[i].prefix_size;
                const size_t pixels = (size_t)dimension * dimension;
                if (frame.size > prefix && frame.size - prefix != pixels * 3 &&
                    imageio_icns_rgb_planes(payload + prefix, frame.size - prefix, pixels, NULL) &&
                    !imageio_has_complete_png_chunks(payload, frame.size) &&
                    (!prefix ||
                     !imageio_has_complete_png_chunks(payload + prefix, frame.size - prefix)))
                {
                    frame.offset += prefix;
                    frame.size -= prefix;
                    frame.width = dimension;
                    frame.height = dimension;
                    frame.icns_scale = 1;
                    frame.legacy_type = i + 1;
                }
                break;
            }
        }
        if (frame.icns_scale)
        {
            const size_t pixels = (size_t)frame.width * frame.height;
            if (count == imageio_max_frames || pixels > remaining_pixels)
            {
                return -1;
            }
            remaining_pixels -= pixels;
            frames[count++] = frame;
        }
        offset += record_size;
    }
    for (int index = 0; index < count; ++index)
    {
        if (frames[index].legacy_type)
        {
            frames[index].mask_offset = masks[frames[index].legacy_type - 1];
        }
    }
    return count;
}
