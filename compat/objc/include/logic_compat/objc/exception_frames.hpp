// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

namespace logic_compat::objc::darwin
{
// Owns the host unwinder's borrowed FDEs and LSDA copies during a guest run.
class ExceptionFrames
{
  public:
    ExceptionFrames() = default;
    ExceptionFrames(const ExceptionFrames&) = delete;
    ExceptionFrames& operator=(const ExceptionFrames&) = delete;
    ~ExceptionFrames();

    [[nodiscard]] auto install(const macho::BoundGraph& graph)
        -> std::expected<void, macho::ParseError>;

  private:
    std::vector<u8> frames_;
    std::vector<std::vector<u8>> exception_tables_;
    bool registered_ = false;
};
} // namespace logic_compat::objc::darwin
