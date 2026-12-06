// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdbool.h>

@class NSArray, NSData, NSURL;

// Read a bounded regular image file without blocking on special files.
NSData* logic_compat_read_image_file(NSURL* url);

// AppKit also uses GNUstep's bitmap decoder for ICNS families without PNG frames.
NSArray* logic_compat_image_representations(NSData* data, bool include_native_icns);
