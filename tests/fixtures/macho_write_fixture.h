// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#define MACCOMPAT_FIXTURE_WRITE_PAYLOAD "maccompat write\n"

struct MaccompatWriteFixture
{
    int output_fd;
    int full_fd;
    long written;
    long invalid_result;
    long blocked_result;
    int success_errno;
    int invalid_errno;
    int blocked_errno;
};
