// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

using uintptr_t = __UINTPTR_TYPE__;
using intptr_t = __INTPTR_TYPE__;
using uint8_t = unsigned char;
struct mach_header
{
    unsigned magic;
};
struct mach_header_64;
constexpr unsigned MH_MAGIC_64 = 0xfeedfacf;

#define SWIFT_OBJC_INTEROP 1
#define OBJC_ADDLOADIMAGEFUNC_DEFINED 1
#define SWIFT_RUNTIME_WEAK_CHECK(symbol) (&symbol)
#define SWIFT_RUNTIME_WEAK_USE(call) (call)
#define assert(condition) ((condition) ? (void)0 : __builtin_trap())

extern "C"
{
    void objc_addLoadImageFunc(void (*function)(const mach_header*));
    void _dyld_register_func_for_add_image(void (*function)(const mach_header*, intptr_t));
    uint8_t* getsectiondata(const mach_header_64*, const char*, const char*, unsigned long*);
}

namespace swift
{
void initializeProtocolLookup();
void initializeProtocolConformanceLookup();
void initializeTypeMetadataRecordLookup();
void initializeDynamicReplacementLookup();
void initializeAccessibleFunctionsLookup();
void addImageProtocolsBlockCallbackUnsafe(const void*, const void*, uintptr_t);
void addImageProtocolConformanceBlockCallbackUnsafe(const void*, const void*, uintptr_t);
void addImageTypeMetadataRecordBlockCallbackUnsafe(const void*, const void*, uintptr_t);
void addImageDynamicReplacementBlockCallback(const void*, const void*, uintptr_t, const void*,
                                             uintptr_t);
void addImageAccessibleFunctionsBlockCallbackUnsafe(const void*, const void*, uintptr_t);
} // namespace swift
