// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdbool.h>

@class NSData, NSDictionary;

// Bounds the work of GNUstep's recursive binary plist reader before deserialization.
bool logic_compat_valid_storyboard_plist(NSData* data);
bool logic_compat_valid_storyboard_archive(NSDictionary* archive);
