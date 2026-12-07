// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

struct TlvAddresses
{
    int* initialized;
    unsigned char* zero_fill;
};

// A zero `before` means the pristine image template. Equal markers only read.
typedef int TlvAccess(int before, int after, struct TlvAddresses* addresses);

enum
{
    tlv_alignment = 64,
    app_main_marker = 31,
    library_main_marker = 49,
    guest_success = 73
};

extern TlvAccess app_access;
extern TlvAccess library_access;
