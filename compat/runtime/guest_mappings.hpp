// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

#include <map>

namespace logic_compat::runtime
{

// Created under run_main's exclusive launch scope. Owns anonymous mappings; borrows image pages.
class GuestMappings
{
  public:
    explicit GuestMappings(const macho::BoundGraph& graph);
    ~GuestMappings();
    GuestMappings(const GuestMappings&) = delete;
    GuestMappings& operator=(const GuestMappings&) = delete;

    static void* map(void* address, usize length, i32 protection, i32 flags, i32 fd,
                     i64 offset) noexcept;
    static i32 protect(void* address, usize length, i32 protection) noexcept;
    static i32 unmap(void* address, usize length) noexcept;

  private:
    struct Range
    {
        uptr begin;
        uptr end;
        bool contains(uptr start, uptr finish) const noexcept;
    };
    struct ImagePages
    {
        Range pages;
        bool changed = false;
    };
    std::vector<ImagePages> image_pages_;
    using Extents = std::map<uptr, uptr>; // Start -> exclusive end; adjacent ranges are coalesced.
    Extents anonymous_;
    auto containing_extent(uptr begin, uptr end) noexcept -> Extents::iterator;
};

} // namespace logic_compat::runtime
