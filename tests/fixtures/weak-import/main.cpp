// SPDX-License-Identifier: GPL-3.0-or-later
#include "shared.hpp"

int caller_through_stub();
int caller_through_pointer();
int caller_through_data();
int provider_identity();
#ifdef WITH_ALTERNATE
int alternate_identity();
#endif

int main()
{
    const int chosen = shared_identity();
    if (caller_through_stub() != chosen || caller_through_pointer() != chosen ||
        provider_identity() != chosen)
    {
        return 99;
    }
#ifdef WITH_ALTERNATE
    if (alternate_identity() != chosen)
    {
        return 98;
    }
#endif
    return caller_through_data() == chosen ? chosen : 97;
}
