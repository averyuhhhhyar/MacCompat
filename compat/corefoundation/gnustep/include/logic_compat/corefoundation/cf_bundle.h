// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

    // Returns an owned dictionary for a local bundle directory.
    const void* logic_compat_cf_bundle_copy_info_dictionary_in_directory(const void* url);
    // The borrowed directory is a .app root for a validated Contents/MacOS executable.
    // Returns owned metadata using only paths beneath that root.
    const void* logic_compat_cf_bundle_copy_confined_app_info(int bundle);

#ifdef __cplusplus
}
#endif
