// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

#ifdef TLV_TEST_HOST
extern void publish_accessors(TlvAccess* app, TlvAccess* library);
#endif

static struct TlvAddresses app_at_init;
static struct TlvAddresses library_at_init;
static int initializer_status = 10;

static int access_pair(int app_before, int library_before, struct TlvAddresses* app,
                       struct TlvAddresses* library)
{
    int status = app_access(app_before, app_main_marker, app);
    if (status != 0)
    {
        return 20 + status;
    }
    status = library_access(library_before, library_main_marker, library);
    return status == 0 ? 0 : 30 + status;
}

__attribute__((constructor)) static void initialize(void)
{
    initializer_status = access_pair(0, 0, &app_at_init, &library_at_init);
}

static int same_aligned_slots(struct TlvAddresses current, struct TlvAddresses original)
{
    return current.initialized == original.initialized && current.zero_fill == original.zero_fill &&
           (unsigned long)current.initialized % tlv_alignment == 0 &&
           (unsigned long)current.zero_fill % tlv_alignment == 0;
}

int main(void)
{
    struct TlvAddresses app, library;
    if (initializer_status != 0)
    {
        return initializer_status;
    }
    int status = access_pair(app_main_marker, library_main_marker, &app, &library);
    if (status != 0)
    {
        return status;
    }
    if (!same_aligned_slots(app, app_at_init) || !same_aligned_slots(library, library_at_init) ||
        app.initialized == library.initialized || app.zero_fill == library.zero_fill)
    {
        return 12;
    }
#ifdef TLV_TEST_HOST
    publish_accessors(app_access, library_access);
#endif
    return guest_success;
}
