// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdbool.h>

@class NSArray, NSData;

// Read a bounded regular image file from a newly opened descriptor. The caller closes it.
NSData* logic_compat_read_image_descriptor(int descriptor);

// AppKit icons can include RLE RGB ICNS records (is32, il32, ih32, it32) with 8-bit masks.
// JPEG 2000, raw RGB, ARGB, indexed color, and nested ICNS variants are unsupported.
NSArray* logic_compat_image_representations(NSData* data, bool bundle_icon);
