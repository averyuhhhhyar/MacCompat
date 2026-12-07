// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <pthread.h>
#include <set>
#include <span>
#include <vector>

namespace logic_compat::macho::detail
{

struct ThreadBlocks;

class IntelTlvStorage
{
  public:
    IntelTlvStorage(std::span<const std::byte> fixed_template, usize alignment);
    ~IntelTlvStorage();

    IntelTlvStorage(const IntelTlvStorage&) = delete;
    IntelTlvStorage& operator=(const IntelTlvStorage&) = delete;

    // The caller must finish using the address before thread exit or image destruction.
    [[nodiscard]] void* address(usize offset) noexcept;

  private:
    friend struct ThreadBlocks;

    pthread_key_t thread_key_;
    usize alignment_;
    usize prefix_size_;
    std::vector<std::byte> template_;
    std::set<ThreadBlocks*> threads_;
};

} // namespace logic_compat::macho::detail
