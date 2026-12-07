// SPDX-License-Identifier: GPL-3.0-or-later
#include <cerrno>
#include <cstdlib>
#include <sys/prctl.h>

// Only the runtime's optional query is wrapped, not calls inside host DSOs.
extern "C" int __wrap_prctl(int option, ...)
{
    if (option != PR_GET_TID_ADDRESS)
    {
        std::abort();
    }
    errno = EINVAL;
    return -1;
}

extern "C" const char* __wrap_gnu_get_libc_version()
{
    return "unverified-fixture";
}
