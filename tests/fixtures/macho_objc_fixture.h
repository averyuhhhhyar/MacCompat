// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

#define MACCOMPAT_FIXTURE_OBJC_VALUE 0x0123456789abcdefUL
#define MACCOMPAT_FIXTURE_OBJC_CLASS_VALUE 0xfedcba9876543210UL
#define MACCOMPAT_FIXTURE_INHERITED_VALUE 0x5678UL
#define MACCOMPAT_FIXTURE_OVERRIDE_VALUE 0x1234UL

struct MaccompatObjcFixtureResult
{
    MaccompatObjcWord value;
    int signature_rejected;
    int missing_rejected;
};
