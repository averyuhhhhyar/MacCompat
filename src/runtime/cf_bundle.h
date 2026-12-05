// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

    // Returns an owned dictionary for a local bundle directory.
    const void* logic_compat_cf_bundle_copy_info_dictionary_in_directory(const void* url);

#ifdef __cplusplus
}
#endif
