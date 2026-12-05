// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

struct MaccompatObjcOwnershipProvider
{
    MaccompatObject (*retain)(MaccompatObject object);
    void (*release)(MaccompatObject object);
};

#ifdef __cplusplus
namespace logic_compat
{
inline constexpr MaccompatObjcOwnershipProvider objc_ownership_provider{logic_compat_objc_retain,
                                                                        logic_compat_objc_release};
}
#endif
