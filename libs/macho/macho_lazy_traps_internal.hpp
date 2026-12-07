// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

namespace logic_compat::macho::detail
{

// Entry points for lazy pointers whose strong import has no provider. Calling
// one passes its import to the handler and then aborts, so control never
// returns to the guest. The entries live in one private mapping owned by this
// object; the records are immutable once sealed, so any thread may enter.
class MissingLazyTraps
{
  public:
    static constexpr usize max_entries = 16384;

    explicit MissingLazyTraps(MissingLazyHandler handler) noexcept;
    ~MissingLazyTraps();
    MissingLazyTraps(const MissingLazyTraps&) = delete;
    MissingLazyTraps& operator=(const MissingLazyTraps&) = delete;

    // Charges the record to budget. The returned address is stable, and
    // executable only after seal() succeeds.
    [[nodiscard]] auto add(MissingLazyImport import, u64& budget)
        -> std::expected<uptr, ParseError>;
    [[nodiscard]] auto seal() -> std::expected<void, ParseError>;

    [[nodiscard]] auto imports() const noexcept -> std::span<const MissingLazyImport>
    {
        return imports_;
    }
    [[nodiscard]] bool contains(uptr address) const noexcept;

  private:
    [[noreturn]] static void enter(u32 index, const MissingLazyTraps* traps) noexcept;

    MissingLazyHandler handler_;
    std::vector<MissingLazyImport> imports_;
    std::byte* base_ = nullptr;
};

} // namespace logic_compat::macho::detail
