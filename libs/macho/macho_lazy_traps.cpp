// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_lazy_traps_internal.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <system_error>

#include <sys/mman.h>

#ifndef __x86_64__
#error "missing-lazy-import entries are x86-64 machine code"
#endif

namespace logic_compat::macho::detail
{
namespace
{

constexpr usize prologue_size = 32;
constexpr usize entry_size = 16;
constexpr usize reservation = prologue_size + MissingLazyTraps::max_entries * entry_size;

template <typename Integer> void put(std::byte* destination, Integer value) noexcept
{
    std::memcpy(destination, &value, sizeof(value));
}

void put_code(std::byte* destination, std::initializer_list<u8> code) noexcept
{
    std::memcpy(destination, code.begin(), code.size());
}

auto os_failure(const char* operation, int error) -> std::unexpected<ParseError>
{
    return std::unexpected(
        ParseError{ErrorCode::mapping_failed, 0,
                   std::string(operation) + ": " + std::generic_category().message(error)});
}

} // namespace

MissingLazyTraps::MissingLazyTraps(MissingLazyHandler handler) noexcept : handler_(handler)
{
}

MissingLazyTraps::~MissingLazyTraps()
{
    if (base_)
    {
        munmap(base_, reservation);
    }
}

auto MissingLazyTraps::add(MissingLazyImport import, u64& budget) -> std::expected<uptr, ParseError>
{
    const auto limit = [](const char* message)
    {
        return std::unexpected(ParseError{ErrorCode::dependency_limit, 0, message});
    };
    if (imports_.size() == max_entries)
    {
        return limit("graph unresolved lazy imports exceed entry limit");
    }
    const u64 bytes =
        sizeof(import) + import.symbol.size() + import.importer.size() + import.provider.size() + 3;
    if (bytes > budget)
    {
        return limit("graph unresolved lazy imports exceed metadata limit");
    }
    if (!base_)
    {
        // Reserving every entry up front keeps the addresses handed out stable.
        void* const mapping =
            mmap(nullptr, reservation, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapping == MAP_FAILED)
        {
            return os_failure("cannot reserve unresolved lazy import entries", errno);
        }
        base_ = static_cast<std::byte*>(mapping);
    }
    budget -= bytes;
    const auto index = imports_.size();
    imports_.push_back(std::move(import));
    return reinterpret_cast<uptr>(base_ + prologue_size + index * entry_size);
}

auto MissingLazyTraps::seal() -> std::expected<void, ParseError>
{
    if (!base_)
    {
        return {};
    }
    const auto used = prologue_size + imports_.size() * entry_size;
    if (mprotect(base_, used, PROT_READ | PROT_WRITE) != 0)
    {
        return os_failure("cannot write unresolved lazy import entries", errno);
    }
    // A stub jumps here with only the guest's return address pushed. Keep its
    // frame chain and realign, in case the guest's own stack was misaligned.
    put_code(base_, {0x55,                   // push %rbp
                     0x48, 0x89, 0xe5,       // mov  %rsp, %rbp
                     0x48, 0x83, 0xe4, 0xf0, // and  $-16, %rsp
                     0x48, 0xbe});           // movabs $this, %rsi
    put(base_ + 10, reinterpret_cast<uptr>(this));
    put_code(base_ + 18, {0x48, 0xb8}); // movabs $enter, %rax
    put(base_ + 20, reinterpret_cast<uptr>(&MissingLazyTraps::enter));
    put_code(base_ + 28, {0xff, 0xd0,   // call *%rax
                          0x0f, 0x0b}); // ud2
    for (usize index = 0; index < imports_.size(); ++index)
    {
        const auto offset = prologue_size + index * entry_size;
        auto* const entry = base_ + offset;
        std::memset(entry, 0xcc, entry_size);
        put_code(entry, {0xbf}); // mov $index, %edi
        put(entry + 1, static_cast<u32>(index));
        put_code(entry + 5, {0xe9}); // jmp prologue
        put(entry + 6, -static_cast<i32>(offset + 10));
    }
    if (mprotect(base_, used, PROT_READ | PROT_EXEC) != 0)
    {
        return os_failure("cannot make unresolved lazy import entries executable", errno);
    }
    return {};
}

bool MissingLazyTraps::contains(uptr address) const noexcept
{
    const auto first = reinterpret_cast<uptr>(base_) + prologue_size;
    return base_ && address >= first && address - first < imports_.size() * entry_size;
}

void MissingLazyTraps::enter(u32 index, const MissingLazyTraps* traps) noexcept
{
    if (index < traps->imports_.size())
    {
        traps->handler_(traps->imports_[index]);
    }
    std::abort();
}

} // namespace logic_compat::macho::detail
