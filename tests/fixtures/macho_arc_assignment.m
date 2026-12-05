// SPDX-License-Identifier: GPL-3.0-or-later

// Compiled with ARC so the storage operation in the consumer uses the runtime ABI.
void maccompat_assign_strong(__strong id* slot, __unsafe_unretained id replacement)
{
    *slot = replacement;
}

void maccompat_assign_weak(__weak id* slot, __unsafe_unretained id replacement)
{
    *slot = replacement;
}
