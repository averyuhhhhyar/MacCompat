// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/exports.hpp>
#include <logic_compat/macho/fixups.hpp>

#include <memory>

namespace logic_compat::macho
{
namespace detail
{
struct ImageSource;
}

// Owns the inspected Intel slice; subsequent reports do not access the file.
class InspectionSnapshot
{
  public:
    [[nodiscard]] static auto read(const std::filesystem::path& path, Options options = {})
        -> std::expected<InspectionSnapshot, ParseError>;
    ~InspectionSnapshot();
    InspectionSnapshot(InspectionSnapshot&&) noexcept;
    InspectionSnapshot& operator=(InspectionSnapshot&&) noexcept;

    // A moved-from snapshot has no source. The three report accessors require one.
    [[nodiscard]] bool has_source() const noexcept
    {
        return source_ != nullptr;
    }
    [[nodiscard]] const Inspection& header() const;
    [[nodiscard]] auto fixups() const -> std::expected<ChainedFixups, ParseError>;
    [[nodiscard]] auto exports() const -> std::expected<std::vector<NamedExport>, ParseError>;

  private:
    explicit InspectionSnapshot(std::unique_ptr<const detail::ImageSource> source);
    std::unique_ptr<const detail::ImageSource> source_;
};
} // namespace logic_compat::macho
