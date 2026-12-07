// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

    // Install once on the nonfunctional GNUstep NSItemProvider, before guest entry.
    void logic_compat_install_item_provider_data(void);

#ifdef __cplusplus
}
#endif
