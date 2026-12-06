// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The packet layout is described in
// https://en.wikipedia.org/wiki/Apple_Icon_Image_format#Compression.
// A null raster validates the three planes in time proportional to the encoded size.
static inline bool imageio_icns_rgb_planes(const uint8_t* source, size_t size, size_t pixels,
                                           uint8_t* rgba)
{
    size_t input = 0;
    for (size_t channel = 0; channel < 3; ++channel)
    {
        size_t pixel = 0;
        while (pixel < pixels)
        {
            if (input == size)
            {
                return false;
            }
            const uint8_t control = source[input++];
            const bool repeat = control >= 128;
            const size_t run = repeat ? (size_t)control - 125 : (size_t)control + 1;
            const size_t payload = repeat ? 1 : run;
            if (run > pixels - pixel || payload > size - input)
            {
                return false;
            }
            if (rgba)
            {
                for (size_t sample = 0; sample < run; ++sample)
                {
                    rgba[(pixel + sample) * 4 + channel] = source[input + (repeat ? 0 : sample)];
                }
            }
            pixel += run;
            input += payload;
        }
    }
    return input == size;
}

// The caller supplies pixels * 4 raster bytes and, if present, pixels mask bytes.
static inline bool imageio_decode_icns_rgb(const uint8_t* source, size_t size, const uint8_t* mask,
                                           size_t pixels, uint8_t* rgba)
{
    if (!imageio_icns_rgb_planes(source, size, pixels, rgba))
    {
        return false;
    }
    for (size_t pixel = 0; pixel < pixels; ++pixel)
    {
        rgba[pixel * 4 + 3] = mask ? mask[pixel] : 255;
    }
    return true;
}
