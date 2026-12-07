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
    // Once the thread's exit hook has run with no TLV to retire, storage comes from a fixed
    // native arena per thread: 8 images in 4096 bytes laid out from a page boundary. The budget
    // covers template bytes and the padding that puts each template at its alignment and
    // prefix. Exceeding it aborts, as does access after TLV was retired. If a thread's first access
    // comes from another native destructor after this hook's slot on the final pass, its blocks
    // last until their image is destroyed and its block index until process exit.
    [[nodiscard]] void* address(usize offset) noexcept;

  private:
    friend struct ThreadBlocks;
    friend struct IntelTlvStorageTestAccess;

    pthread_key_t thread_key_;
    usize alignment_;
    usize prefix_size_;
    u64 late_id_{};
    std::vector<std::byte> template_;
    std::set<ThreadBlocks*> threads_;
};

} // namespace logic_compat::macho::detail
