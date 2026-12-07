// SPDX-License-Identifier: GPL-3.0-or-later
#include "guest_abi.hpp"

namespace
{
struct AddressInfo
{
    const char* path;
    const void* base;
    const char* name;
    const void* address;
};
extern "C" int dladdr(const void*, AddressInfo*);
extern "C" const void* sel_registerName(const char*);
extern "C" const char protocol_descriptor[] __asm__("_$s8E11Probe0A10ReplayableMp");
unsigned seen[5];
bool installed;

void consume(unsigned kind, const void* header, const void* section, uintptr_t bytes)
{
    AddressInfo info{};
    assert(dladdr(section, &info) && info.base == header);
    assert(bytes == 4);
    unsigned value;
    __builtin_memcpy(&value, section, sizeof(value));
    if (kind == 0 && !installed)
    {
        // Swift's protocol record is a signed relative reference to its descriptor.
        const auto target = reinterpret_cast<uintptr_t>(section) + static_cast<int>(value);
        assert(target == reinterpret_cast<uintptr_t>(protocol_descriptor));
    }
    else
    {
        assert(value == (installed ? 200 : 100) + kind);
    }
    assert(++seen[kind] == (installed ? 2U : 1U));
}
} // namespace

namespace swift
{
void addImageProtocolsBlockCallbackUnsafe(const void* header, const void* section, uintptr_t bytes)
{
    consume(0, header, section, bytes);
}
void addImageProtocolConformanceBlockCallbackUnsafe(const void* header, const void* section,
                                                    uintptr_t bytes)
{
    consume(1, header, section, bytes);
}
void addImageTypeMetadataRecordBlockCallbackUnsafe(const void* header, const void* section,
                                                   uintptr_t bytes)
{
    consume(2, header, section, bytes);
}
void addImageDynamicReplacementBlockCallback(const void* header, const void* section,
                                             uintptr_t bytes, const void* second, uintptr_t size2)
{
    consume(3, header, section, bytes);
    if (!installed)
    {
        assert(!second && size2 == 0);
        return;
    }
    assert(second && size2 == 4 && *static_cast<const unsigned*>(second) == 205);
    // The late image's raw selector string has already been replaced by a GNU selector.
    unsigned long size = 0;
    auto* refs = getsectiondata(static_cast<const mach_header_64*>(header), "__DATA",
                                "__objc_selrefs", &size);
    assert(refs && size % sizeof(void*) == 0);
    const auto* selectors = reinterpret_cast<const void* const*>(refs);
    const auto* wanted = sel_registerName("notificationSentinel");
    for (uintptr_t i = 0; i < size / sizeof(void*); ++i)
    {
        if (selectors[i] == wanted)
        {
            return;
        }
    }
    __builtin_trap();
}
void addImageAccessibleFunctionsBlockCallbackUnsafe(const void* header, const void* section,
                                                    uintptr_t bytes)
{
    consume(4, header, section, bytes);
}
} // namespace swift

__attribute__((constructor)) static void install()
{
    swift::initializeProtocolLookup();
    swift::initializeProtocolConformanceLookup();
    swift::initializeTypeMetadataRecordLookup();
    swift::initializeDynamicReplacementLookup();
    swift::initializeAccessibleFunctionsLookup();
    for (auto count : seen)
    {
        assert(count == 1);
    }
    installed = true;
}

extern "C" int saw_late_image()
{
    for (auto count : seen)
    {
        if (count != 2)
        {
            return 0;
        }
    }
    return installed;
}
