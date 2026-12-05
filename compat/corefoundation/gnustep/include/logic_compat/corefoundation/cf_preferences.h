// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

    extern const void* const logic_compat_preferences_any_host;
    extern const void* const logic_compat_preferences_current_user;

    void logic_compat_preferences_set_home(const char* home);
    const void* logic_compat_preferences_copy_app_value(const void* key, const void* app);
    void logic_compat_preferences_set_value(const void* key, const void* value, const void* app,
                                            const void* user, const void* host);
    unsigned char logic_compat_preferences_synchronize(const void* app, const void* user,
                                                       const void* host);

#ifdef __cplusplus
}
#endif
