// SPDX-License-Identifier: GPL-3.0-or-later
// Block runtime for guests, following the published block ABI ("Block
// Implementation Specification" in the Clang documentation). GNUstep base's
// own block functions are not used: with GCC's runtime its block classes are
// never registered, so its blocks cannot receive messages.
#include "blocks.hpp"

#include <logic_compat/objc/darwin.hpp>

#include <objc/runtime.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace logic_compat::objc::gnu
{
namespace
{

// Flag bits shared by block literals and __block variables. The low 16 bits
// hold twice the owner count of a heap copy.
constexpr int owner_mask = 0xfffe;
constexpr int owner_unit = 2;
constexpr int needs_free = 1 << 24;
constexpr int has_copy_dispose = 1 << 25;
constexpr int is_global = 1 << 28;

// Kinds passed to _Block_object_assign and _Block_object_dispose.
constexpr int field_is_object = 3;
constexpr int field_is_block = 7;
constexpr int field_is_byref = 8;
constexpr int byref_caller = 128;

struct Descriptor
{
    unsigned long reserved;
    unsigned long size;
    // Present when has_copy_dispose is set.
    void (*copy)(void* destination, const void* source);
    void (*dispose)(const void* block);
};

struct Block
{
    ::Class isa;
    int flags;
    int reserved;
    void (*invoke)();
    Descriptor* descriptor;
};

struct Byref
{
    void* isa;
    Byref* forwarding;
    int flags;
    int size;
    // Present when has_copy_dispose is set.
    void (*keep)(Byref* destination, Byref* source);
    void (*destroy)(Byref* variable);
};

::Class stack_class;
::Class malloc_class;
::Class global_class;

// Returns the flags after adding delta owners.
int adjust_owners(int& flags, int delta)
{
    return std::atomic_ref<int>(flags).fetch_add(delta * owner_unit) + delta * owner_unit;
}

void block_release(const void* object)
{
    auto* const block = static_cast<Block*>(const_cast<void*>(object));
    if (!block || (block->flags & needs_free) == 0)
    {
        return;
    }
    if ((adjust_owners(block->flags, -1) & owner_mask) == 0)
    {
        if ((block->flags & has_copy_dispose) != 0)
        {
            block->descriptor->dispose(block);
        }
        std::free(block);
    }
}

Byref* byref_copy(Byref* variable)
{
    auto* const current = variable->forwarding;
    if ((current->flags & needs_free) != 0)
    {
        adjust_owners(current->flags, 1);
        return current;
    }
    // Still on the stack: move it to the heap, owned by the stack frame and
    // by the caller, and make both copies forward to the heap one.
    auto* const copy = static_cast<Byref*>(std::malloc(static_cast<std::size_t>(variable->size)));
    if (!copy)
    {
        std::abort();
    }
    std::memcpy(copy, variable, static_cast<std::size_t>(variable->size));
    copy->flags = (variable->flags & ~owner_mask) | needs_free | 2 * owner_unit;
    copy->forwarding = copy;
    variable->forwarding = copy;
    if ((variable->flags & has_copy_dispose) != 0)
    {
        variable->keep(copy, variable);
    }
    return copy;
}

void byref_release(Byref* variable)
{
    auto* const current = variable->forwarding;
    if ((current->flags & needs_free) != 0 && (adjust_owners(current->flags, -1) & owner_mask) == 0)
    {
        if ((current->flags & has_copy_dispose) != 0)
        {
            current->destroy(current);
        }
        std::free(current);
    }
}

void object_assign(void* destination, const void* object, int kind)
{
    auto** const slot = static_cast<const void**>(destination);
    if ((kind & byref_caller) != 0)
    {
        // Called from a __block variable's own copy helper: ownership moves
        // with the variable.
        *slot = object;
    }
    else if ((kind & field_is_byref) != 0)
    {
        *slot = byref_copy(static_cast<Byref*>(const_cast<void*>(object)));
    }
    else if ((kind & field_is_block) == field_is_block)
    {
        *slot = block_copy(object);
    }
    else if ((kind & field_is_object) == field_is_object)
    {
        *slot = darwin::retain(static_cast<darwin::Id>(const_cast<void*>(object)));
    }
}

void object_dispose(const void* object, int kind)
{
    if ((kind & byref_caller) != 0)
    {
        return;
    }
    if ((kind & field_is_byref) != 0)
    {
        byref_release(static_cast<Byref*>(const_cast<void*>(object)));
    }
    else if ((kind & field_is_block) == field_is_block)
    {
        block_release(object);
    }
    else if ((kind & field_is_object) == field_is_object)
    {
        darwin::release(static_cast<darwin::Id>(const_cast<void*>(object)));
    }
}

// Messages. A stack or static block ignores ownership; only -copy moves a
// stack block to the heap.
namespace method
{

::id copy(::id self, ::SEL)
{
    return static_cast<::id>(block_copy(self));
}

::id copy_with_zone(::id self, ::SEL, void*)
{
    return static_cast<::id>(block_copy(self));
}

::id retain(::id self, ::SEL)
{
    auto* const block = reinterpret_cast<Block*>(self);
    if ((block->flags & needs_free) != 0)
    {
        adjust_owners(block->flags, 1);
    }
    return self;
}

void release(::id self, ::SEL)
{
    block_release(self);
}

unsigned long retain_count(::id self, ::SEL)
{
    const auto* const block = reinterpret_cast<const Block*>(self);
    return (block->flags & needs_free) != 0
               ? static_cast<unsigned long>((block->flags & owner_mask) / owner_unit)
               : 1;
}

void dealloc(::id, ::SEL)
{
}

} // namespace method

template <typename Function> IMP implementation(Function* function)
{
    return reinterpret_cast<IMP>(reinterpret_cast<void (*)()>(function));
}

template <typename Function> macho::HostSymbol function(std::string_view name, Function* target)
{
    return {name, reinterpret_cast<std::uintptr_t>(target), 0};
}

std::vector<macho::HostSymbol> define()
{
    const auto base = objc_allocateClassPair(objc_lookUpClass("NSObject"), "NSBlock", 0);
    const auto add = [&](const char* name, IMP method, const char* types)
    {
        class_addMethod(base, sel_registerName(name), method, types);
    };
    add("copy", implementation(&method::copy), "@16@0:8");
    add("copyWithZone:", implementation(&method::copy_with_zone), "@24@0:8^v16");
    add("retain", implementation(&method::retain), "@16@0:8");
    add("release", implementation(&method::release), "v16@0:8");
    add("retainCount", implementation(&method::retain_count), "Q16@0:8");
    add("dealloc", implementation(&method::dealloc), "v16@0:8");
    objc_registerClassPair(base);
    const auto subclass = [&](const char* name)
    {
        const auto cls = objc_allocateClassPair(base, name, 0);
        objc_registerClassPair(cls);
        return cls;
    };
    stack_class = subclass("__NSStackBlock");
    malloc_class = subclass("__NSMallocBlock");
    global_class = subclass("__NSGlobalBlock");
    const auto cls = [](std::string_view name, ::Class object)
    {
        return macho::HostSymbol{name, reinterpret_cast<std::uintptr_t>(object), sizeof(void*)};
    };
    return {cls("__NSConcreteStackBlock", stack_class),
            cls("__NSConcreteMallocBlock", malloc_class),
            cls("__NSConcreteGlobalBlock", global_class),
            function("__Block_copy", &block_copy),
            function("__Block_release", &block_release),
            function("__Block_object_assign", &object_assign),
            function("__Block_object_dispose", &object_dispose)};
}

} // namespace

void* block_copy(const void* object)
{
    auto* const block = static_cast<Block*>(const_cast<void*>(object));
    if (!block || (block->flags & is_global) != 0)
    {
        return block;
    }
    if ((block->flags & needs_free) != 0)
    {
        adjust_owners(block->flags, 1);
        return block;
    }
    auto* const copy = static_cast<Block*>(std::malloc(block->descriptor->size));
    if (!copy)
    {
        std::abort();
    }
    std::memcpy(copy, block, block->descriptor->size);
    copy->flags = (block->flags & ~owner_mask) | needs_free | owner_unit;
    copy->isa = malloc_class;
    if ((block->flags & has_copy_dispose) != 0)
    {
        block->descriptor->copy(copy, block);
    }
    return copy;
}

std::span<const macho::HostSymbol> block_symbols()
{
    static const auto* const symbols = new std::vector<macho::HostSymbol>(define());
    return *symbols;
}

} // namespace logic_compat::objc::gnu
