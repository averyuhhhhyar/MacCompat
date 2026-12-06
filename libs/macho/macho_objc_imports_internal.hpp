// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace logic_compat::macho::detail
{

template <typename Import>
bool append_objc_import(std::vector<Import>& imports, Import record, std::string_view name,
                        u64& remaining_bytes)
{
    const auto slot_bytes = imports.size() == imports.capacity() ? sizeof(Import) : 0;
    if (remaining_bytes <= slot_bytes || name.size() >= remaining_bytes - slot_bytes)
    {
        return false;
    }
    record.class_name = std::string{name};
    // The name is owned by the record. Count even its inline capacity, as for Inspection.
    const auto name_bytes = record.class_name.capacity() + 1;
    if (name_bytes > remaining_bytes)
    {
        return false;
    }
    auto available = remaining_bytes - name_bytes;
    if (imports.size() == imports.capacity())
    {
        const auto slots = available / sizeof(Import);
        if (slots == 0)
        {
            return false;
        }
        const auto capacity = imports.capacity();
        const auto growth = std::min<usize>(slots, std::max<usize>(1, capacity));
        imports.reserve(capacity + growth);
        const auto added = imports.capacity() - capacity;
        if (added > slots)
        {
            return false;
        }
        available -= added * sizeof(Import);
    }
    imports.push_back(std::move(record));
    remaining_bytes = available;
    return true;
}

} // namespace logic_compat::macho::detail
