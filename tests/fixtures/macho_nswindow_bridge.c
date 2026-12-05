// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_nswindow_fixture.h"

struct MaccompatNSWindowBridge maccompat_fixture_host_nswindow;

MaccompatObject maccompat_fixture_nswindow_receiver(void)
{
    return maccompat_fixture_host_nswindow.receiver;
}

int maccompat_fixture_nswindow_wait_for_close(void)
{
    return maccompat_fixture_host_nswindow.wait_for_close(maccompat_fixture_host_nswindow.context);
}

int maccompat_fixture_nswindow_post_close(void)
{
    return maccompat_fixture_host_nswindow.post_close();
}

int maccompat_fixture_nswindow_verify_frame(int after_space)
{
    return maccompat_fixture_host_nswindow.verify_frame(after_space);
}

void CGContextSetRGBFillColor(CGContextRef context, double red, double green, double blue,
                              double alpha)
{
    maccompat_fixture_host_nswindow.set_rgb_fill_color(context, red, green, blue, alpha);
}

void CGContextFillRect(CGContextRef context, CGRect rect)
{
    maccompat_fixture_host_nswindow.fill_rect(context, rect);
}
