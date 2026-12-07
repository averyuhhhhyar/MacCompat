// SPDX-License-Identifier: GPL-3.0-or-later
// Imports the shared symbols without defining them, so each slot below is written by
// both the ordinary bind stream and the weak-bind stream.
#include "shared.hpp"

static int (*volatile function_pointer)() = shared_identity;
static unsigned char* volatile data_pointer = shared_bytes + 3;

int caller_through_stub()
{
    return shared_identity();
}

int caller_through_pointer()
{
    return function_pointer();
}

int caller_through_data()
{
    return *data_pointer;
}
