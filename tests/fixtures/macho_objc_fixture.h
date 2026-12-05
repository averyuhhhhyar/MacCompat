// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

#define MACCOMPAT_FIXTURE_OBJC_VALUE 0x0123456789abcdefUL
#define MACCOMPAT_FIXTURE_OBJC_CLASS_VALUE 0xfedcba9876543210UL
#define MACCOMPAT_FIXTURE_INHERITED_VALUE 0x5678UL
#define MACCOMPAT_FIXTURE_OVERRIDE_VALUE 0x1234UL

enum MaccompatPoolObject
{
    MaccompatPoolOuter,
    MaccompatPoolFirst,
    MaccompatPoolSecond,
    MaccompatPoolReentrant,
    MaccompatPoolObjectCount
};

struct MaccompatStrongSlotResult
{
    int old_deallocs;
    int replacement_deallocs;
    int unexpected_deallocs;
    int old_saw_replacement;
    int replacement_saw_nil;
    MaccompatObjcWord value_after_replacement;
    MaccompatObjcWord value_after_self_assignment;
};

struct MaccompatWeakSlotResult
{
    int both_saw_old;
    int deallocs;
    int unexpected_deallocs;
    int deallocs_after_old_release;
    int witness_cleared;
    int loaded_replacement;
    int retained_load_kept_replacement;
    int replacement_cleared;
    int disposed_pair_cleared;
};

struct MaccompatWeakTransferResult
{
    int copy_preserved_source;
    int copy_survived_reassignment;
    int move_cleared_source;
    int disposal_cleared_only_moved;
    int release_cleared_copy_and_reused_source;
};

struct MaccompatObjcFixtureResult
{
    MaccompatObjcWord value;
    int signature_rejected;
    int missing_rejected;
    int autorelease_identity;
    int releases_before_pop;
    int inner_release_count;
    MaccompatObjcWord outer_value;
    int release_count;
    int release_order[MaccompatPoolObjectCount];
    int retain_identity;
    int counted_autorelease_identity;
    int deallocs_after_pop;
    int counted_class_survived;
    MaccompatObjcWord retained_value;
    int dealloc_count;
    int dealloc_arguments_matched;
    int counted_class_removed;
    struct MaccompatStrongSlotResult strong_slot;
    struct MaccompatWeakSlotResult weak_slot;
    struct MaccompatWeakTransferResult weak_transfer;
};
