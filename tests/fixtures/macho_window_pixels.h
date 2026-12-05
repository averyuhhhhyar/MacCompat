// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "macho_window_fixture.h"

enum
{
    frame_pitch = MACCOMPAT_FIXTURE_WINDOW_WIDTH * 4 + MACCOMPAT_FIXTURE_FRAME_PADDING
};

_Alignas(4) static unsigned char frame[MACCOMPAT_FIXTURE_WINDOW_HEIGHT][frame_pitch];

static void draw_frame(unsigned top_left)
{
    for (int y = 0; y < MACCOMPAT_FIXTURE_WINDOW_HEIGHT; ++y)
    {
        const int top = y < MACCOMPAT_FIXTURE_WINDOW_HEIGHT / 2;
        for (int x = 0; x < MACCOMPAT_FIXTURE_WINDOW_WIDTH; ++x)
        {
            const int left = x < MACCOMPAT_FIXTURE_WINDOW_WIDTH / 2;
            const unsigned rgb = top ? (left ? top_left : MACCOMPAT_FIXTURE_RGB_TOP_RIGHT)
                                     : (left ? MACCOMPAT_FIXTURE_RGB_BOTTOM_LEFT
                                             : MACCOMPAT_FIXTURE_RGB_BOTTOM_RIGHT);
            frame[y][4 * x] = (unsigned char)(rgb >> 16);
            frame[y][4 * x + 1] = (unsigned char)(rgb >> 8);
            frame[y][4 * x + 2] = (unsigned char)rgb;
            frame[y][4 * x + 3] = 255;
        }
    }
}
