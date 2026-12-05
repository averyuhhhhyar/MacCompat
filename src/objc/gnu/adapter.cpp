// SPDX-License-Identifier: GPL-3.0-or-later
// Runs Apple-ABI guest images on the GNU Objective-C runtime, so that a
// native Foundation (GNUstep base) serves them. Guest class records are
// converted into runtime classes; the records themselves are not class
// objects, so every guest reference to one is rewritten.
#include "../darwin/runtime_internal.hpp"
#include "blocks.hpp"

#include <objc/message.h>
#include <objc/runtime.h>

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

extern "C"
{
    // Exported by GCC's libobjc for compiler-generated property accessors.
    id objc_getProperty(id self, SEL command, std::ptrdiff_t offset, BOOL atomic);
    void objc_setProperty(id self, SEL command, std::ptrdiff_t offset, id value, BOOL atomic,
                          BOOL should_copy);
    void objc_copyStruct(void* destination, const void* source, std::ptrdiff_t size, BOOL atomic,
                         BOOL has_strong);
    // GNUstep base supplies zeroing weak references for this runtime; its
    // NSObject clears weak slots when it deallocates.
    id objc_initWeak(id* slot, id value);
    id objc_storeWeak(id* slot, id value);
    id objc_loadWeak(id* slot);
    id objc_loadWeakRetained(id* slot);
    void objc_destroyWeak(id* slot);
    void objc_copyWeak(id* destination, id* source);
    void objc_moveWeak(id* destination, id* source);
}

namespace logic_compat::objc::darwin
{
namespace
{

using GnuClass = ::Class;
using GnuId = ::id;
using GnuSel = ::SEL;

[[noreturn]] void fatal(const char* message, const char* detail = "")
{
    std::fprintf(stderr, "Objective-C: %s%s\n", message, detail);
    std::abort();
}

GnuClass gnu(Class cls)
{
    return reinterpret_cast<GnuClass>(cls);
}

Class handle(GnuClass cls)
{
    return reinterpret_cast<Class>(cls);
}

GnuId gnu(Id object)
{
    return reinterpret_cast<GnuId>(object);
}

template <typename Result, typename... Arguments>
Result message(GnuId receiver, GnuSel selector, Arguments... arguments)
{
    const auto implementation = reinterpret_cast<void (*)()>(objc_msg_lookup(receiver, selector));
    return reinterpret_cast<Result (*)(GnuId, GnuSel, Arguments...)>(implementation)(
        receiver, selector, arguments...);
}

struct Adapter
{
    Adapter()
    {
        root = objc_lookUpClass("NSObject");
        pool = objc_lookUpClass("NSAutoreleasePool");
        if (!root || !pool)
        {
            fatal("GNUstep base is not loaded: NSObject or NSAutoreleasePool is missing");
        }
    }

    // The runtime class for a guest record, or the pointer itself.
    [[nodiscard]] GnuClass resolve(Class cls) const
    {
        const auto found = converted.find(cls);
        return found == converted.end() ? gnu(cls) : found->second;
    }

    [[nodiscard]] bool known(const void* pointer)
    {
        if (converted.contains(pointer) || runtime_classes.contains(pointer))
        {
            return true;
        }
        // Foundation registers some classes lazily, so refresh on a miss.
        std::vector<GnuClass> classes(static_cast<std::size_t>(objc_getClassList(nullptr, 0)));
        objc_getClassList(classes.data(), static_cast<int>(classes.size()));
        for (const auto cls : classes)
        {
            runtime_classes.insert(cls);
            runtime_classes.insert(object_getClass(reinterpret_cast<GnuId>(cls)));
        }
        return runtime_classes.contains(pointer);
    }

    std::mutex mutex;
    std::unordered_map<const void*, GnuClass> converted;
    std::unordered_set<const void*> runtime_classes;
    // Protocols the adapter built; they live as long as the process.
    std::unordered_map<std::string, Protocol*> protocols;
    GnuClass root = nullptr;
    GnuClass pool = nullptr;
    GnuSel retain = sel_registerName("retain");
    GnuSel release = sel_registerName("release");
    GnuSel autorelease = sel_registerName("autorelease");
    GnuSel alloc = sel_registerName("alloc");
    GnuSel init = sel_registerName("init");
    GnuSel new_instance = sel_registerName("new");
    GnuSel class_object = sel_registerName("class");
    GnuSel is_kind_of_class = sel_registerName("isKindOfClass:");
    GnuSel responds_to_selector = sel_registerName("respondsToSelector:");
};

Adapter& adapter()
{
    static auto* const instance = new Adapter;
    return *instance;
}

constinit void* empty_cache[2] = {};

std::size_t aligned(std::size_t offset, std::size_t alignment)
{
    return (offset + alignment - 1) & ~(alignment - 1);
}

// The runtime's ivar placement, reproduced so that a layout the compiler
// fixed at compile time can be checked before anything is registered.
struct Layout
{
    std::size_t size;
    // True while the chain is this image's classes directly above NSObject:
    // clang then uses constant ivar offsets that cannot be corrected.
    bool compiled_offsets_are_constant;
};

GnuSel selector(const char* name)
{
    return sel_registerName(name);
}

// GCC's runtime cannot create protocols at run time, so the adapter builds
// objects in the layout of its module ABI 8 (libobjc/objc-private/module-abi-8.h).
// Conformance checks there compare names and walk the inherited list.
struct ProtocolList
{
    ProtocolList* next;
    std::size_t count;
    Protocol* list[1];
};

struct ProtocolObject
{
    GnuClass isa;
    const char* name;
    ProtocolList* inherited;
    void* instance_methods;
    void* class_methods;
};

Protocol* ensure_protocol(Adapter& state, const detail::StagedImage& image, std::string_view name,
                          unsigned depth)
{
    const std::string terminated(name);
    if (auto* const existing = objc_getProtocol(terminated.c_str()))
    {
        return existing;
    }
    if (const auto created = state.protocols.find(terminated); created != state.protocols.end())
    {
        return created->second;
    }
    const auto staged = std::ranges::find(image.protocols, name, &detail::StagedProtocol::name);
    if (staged == image.protocols.end() || depth > 32)
    {
        return nullptr;
    }
    // Published before its parents are resolved so that a cycle terminates.
    auto* const object =
        new ProtocolObject{objc_lookUpClass("Protocol"), name.data(), nullptr, nullptr, nullptr};
    auto* const protocol = reinterpret_cast<Protocol*>(object);
    state.protocols.emplace(terminated, protocol);
    std::vector<Protocol*> parents;
    for (const auto inherited : staged->inherited)
    {
        if (auto* const parent = ensure_protocol(state, image, inherited, depth + 1))
        {
            parents.push_back(parent);
        }
    }
    if (!parents.empty())
    {
        auto* const list = static_cast<ProtocolList*>(
            std::calloc(1, sizeof(ProtocolList) + (parents.size() - 1) * sizeof(Protocol*)));
        list->count = parents.size();
        std::ranges::copy(parents, list->list);
        object->inherited = list;
    }
    return protocol;
}

// Adds each method to this class, replacing one the class itself already
// defines. GCC's class_replaceMethod is not used: it replaces an inherited
// method in the superclass that defines it.
void add_methods(GnuClass cls, std::span<const detail::MethodRecord> methods)
{
    for (const auto& method : methods)
    {
        const auto name = selector(method.selector);
        const auto implementation = reinterpret_cast<IMP>(method.imp);
        if (class_addMethod(cls, name, implementation, method.types))
        {
            continue;
        }
        unsigned count = 0;
        Method* const own = class_copyMethodList(cls, &count);
        for (unsigned index = 0; index < count; ++index)
        {
            if (sel_isEqual(method_getName(own[index]), name))
            {
                method_setImplementation(own[index], implementation);
            }
        }
        std::free(own);
    }
}

void collect_load(std::vector<detail::LoadCall>& loads, GnuClass cls,
                  std::span<const detail::MethodRecord> class_methods)
{
    const auto load = std::ranges::find_if(class_methods,
                                           [](const detail::MethodRecord& method)
                                           {
                                               return std::string_view(method.selector) == "load";
                                           });
    if (load != class_methods.end())
    {
        loads.emplace_back(handle(cls), load->imp);
    }
}

} // namespace

namespace detail
{

std::expected<std::vector<LoadCall>, std::string> commit_image(const StagedImage& image)
{
    auto& state = adapter();
    const std::scoped_lock lock(state.mutex);
    std::unordered_map<Class, Layout> layouts;
    std::unordered_set<std::string_view> names;
    for (const auto& record : image.classes)
    {
        const std::string name(record.name);
        if (objc_lookUpClass(name.c_str()) || !names.insert(record.name).second ||
            state.converted.contains(record.cls))
        {
            return std::unexpected("class " + name + " is already registered");
        }
        const auto superclass = record.cls->superclass;
        Layout layout{0, false};
        if (const auto local = layouts.find(superclass); local != layouts.end())
        {
            layout = local->second;
        }
        else if (superclass)
        {
            if (!state.known(superclass))
            {
                return std::unexpected("superclass of " + name + " is not registered");
            }
            const auto parent = state.resolve(superclass);
            layout = {class_getInstanceSize(parent), parent == state.root};
        }
        for (const auto& ivar : record.ivars)
        {
            const auto offset = aligned(layout.size, ivar.alignment);
            if (layout.compiled_offsets_are_constant &&
                offset != static_cast<std::size_t>(*ivar.offset))
            {
                return std::unexpected("the compiled ivar layout of " + name +
                                       " cannot be reproduced by this runtime");
            }
            layout.size = offset + ivar.size;
        }
        if (layout.compiled_offsets_are_constant)
        {
            layout.size = std::max<std::size_t>(layout.size, record.instance_size);
        }
        layout.size = std::max(layout.size, sizeof(void*));
        layouts.emplace(record.cls, layout);
    }
    for (const auto& category : image.categories)
    {
        if (!layouts.contains(category.cls) && !state.known(category.cls))
        {
            return std::unexpected("a category extends a class that is not registered");
        }
    }
    for (const auto& reference : image.protocol_references)
    {
        const auto staged =
            std::ranges::find(image.protocols, reference.second, &StagedProtocol::name);
        const std::string name(reference.second);
        if (staged == image.protocols.end() && !objc_getProtocol(name.c_str()) &&
            !state.protocols.contains(name))
        {
            return std::unexpected("a protocol reference names an unknown protocol");
        }
    }

    for (const auto slot : image.selector_references)
    {
        *slot = reinterpret_cast<Sel>(selector(*slot));
    }
    for (const auto& protocol : image.protocols)
    {
        ensure_protocol(state, image, protocol.name, 0);
    }
    for (const auto& [slot, name] : image.protocol_references)
    {
        *slot = reinterpret_cast<ProtocolPrefix*>(ensure_protocol(state, image, name, 0));
    }
    std::vector<LoadCall> loads;
    for (const auto& record : image.classes)
    {
        const auto superclass = record.cls->superclass;
        // The name points into the image, which is never unmapped.
        const auto cls = objc_allocateClassPair(superclass ? state.resolve(superclass) : nullptr,
                                                record.name.data(), 0);
        if (!cls)
        {
            fatal("the runtime refused to create class ", record.name.data());
        }
        std::size_t unnamed = 0;
        for (const auto& ivar : record.ivars)
        {
            const auto shift = static_cast<unsigned char>(std::countr_zero(ivar.alignment));
            const char* const type = *ivar.type ? ivar.type : "?";
            std::string name = ivar.name;
            // A superclass ivar of the same name, or no name, needs a unique one.
            if (name.empty() || !class_addIvar(cls, name.c_str(), ivar.size, shift, type))
            {
                name += "$" + std::string(record.name) + std::to_string(unnamed++);
                if (!class_addIvar(cls, name.c_str(), ivar.size, shift, type))
                {
                    fatal("the runtime refused an ivar of class ", record.name.data());
                }
            }
            *ivar.offset = static_cast<std::int32_t>(
                ivar_getOffset(class_getInstanceVariable(cls, name.c_str())));
        }
        const auto size = layouts.find(record.cls)->second.size;
        if (const auto current = class_getInstanceSize(cls); current < size)
        {
            class_addIvar(cls, "$padding", size - current, 0, "?");
        }
        if (class_getInstanceSize(cls) != size)
        {
            fatal("the runtime laid out the ivars differently for class ", record.name.data());
        }
        const auto meta = object_getClass(reinterpret_cast<GnuId>(cls));
        add_methods(cls, record.instance_methods);
        add_methods(meta, record.class_methods);
        for (const auto adopted : record.protocols)
        {
            if (auto* const protocol = ensure_protocol(state, image, adopted, 0))
            {
                class_addProtocol(cls, protocol);
            }
        }
        objc_registerClassPair(cls);
        state.converted.emplace(record.cls, cls);
        state.converted.emplace(record.meta, meta);
        state.runtime_classes.insert(cls);
        state.runtime_classes.insert(meta);
        collect_load(loads, cls, record.class_methods);
    }
    for (const auto& category : image.categories)
    {
        const auto cls = state.resolve(category.cls);
        add_methods(cls, category.instance_methods);
        add_methods(object_getClass(reinterpret_cast<GnuId>(cls)), category.class_methods);
        for (const auto adopted : category.protocols)
        {
            if (auto* const protocol = ensure_protocol(state, image, adopted, 0))
            {
                class_addProtocol(cls, protocol);
            }
        }
        collect_load(loads, cls, category.class_methods);
    }
    for (const auto slot : image.class_references)
    {
        *slot = handle(state.resolve(*slot));
    }
    return loads;
}

struct Super
{
    Id receiver;
    Class cls;
};

} // namespace detail

Sel sel_register(std::string_view name)
{
    return reinterpret_cast<Sel>(selector(std::string(name).c_str()));
}

Class nsobject_class()
{
    return handle(adapter().root);
}

Class lookup_class(std::string_view name)
{
    return handle(objc_lookUpClass(std::string(name).c_str()));
}

bool is_class(const void* pointer)
{
    auto& state = adapter();
    const std::scoped_lock lock(state.mutex);
    return state.known(pointer);
}

const char* class_name(Class cls)
{
    return class_getName(gnu(cls));
}

Id retain(Id object)
{
    return object ? reinterpret_cast<Id>(message<GnuId>(gnu(object), adapter().retain)) : nullptr;
}

void release(Id object)
{
    if (object)
    {
        message<void>(gnu(object), adapter().release);
    }
}

Id autorelease(Id object)
{
    return object ? reinterpret_cast<Id>(message<GnuId>(gnu(object), adapter().autorelease))
                  : nullptr;
}

// The token is an NSAutoreleasePool. Draining one also drains younger pools.
void* pool_push()
{
    auto& state = adapter();
    return message<GnuId>(message<GnuId>(reinterpret_cast<GnuId>(state.pool), state.alloc),
                          state.init);
}

void pool_pop(void* token)
{
    if (!token)
    {
        fatal("autorelease pool token is null");
    }
    message<void>(static_cast<GnuId>(token), adapter().release);
}

extern "C"
{
    Imp logic_compat_objc_lookup_message(Id receiver, Sel selector)
    {
        return reinterpret_cast<Imp>(
            objc_msg_lookup(gnu(receiver), reinterpret_cast<GnuSel>(selector)));
    }

    Imp logic_compat_objc_lookup_super(const detail::Super* super, Sel selector)
    {
        objc_super target{gnu(super->receiver), gnu(super->cls)};
        return reinterpret_cast<Imp>(
            objc_msg_lookup_super(&target, reinterpret_cast<GnuSel>(selector)));
    }

    // The compiler names the class whose method is running, through a
    // rewritten __objc_superrefs slot.
    Imp logic_compat_objc_lookup_super2(const detail::Super* super, Sel selector)
    {
        objc_super target{gnu(super->receiver), class_getSuperclass(gnu(super->cls))};
        return reinterpret_cast<Imp>(
            objc_msg_lookup_super(&target, reinterpret_cast<GnuSel>(selector)));
    }
}

namespace
{

namespace guest
{

Id retain_autorelease(Id object)
{
    return autorelease(retain(object));
}

Id unsafe_claim_autoreleased_return_value(Id object)
{
    return object;
}

void store_strong(Id* slot, Id replacement)
{
    const auto previous = *slot;
    if (previous != replacement)
    {
        // The previous object's dealloc can read or overwrite this slot.
        *slot = retain(replacement);
        release(previous);
    }
}

GnuId alloc(GnuClass cls)
{
    return cls ? message<GnuId>(reinterpret_cast<GnuId>(cls), adapter().alloc) : nullptr;
}

GnuId alloc_init(GnuClass cls)
{
    return cls ? message<GnuId>(alloc(cls), adapter().init) : nullptr;
}

GnuId opt_new(GnuClass cls)
{
    return cls ? message<GnuId>(reinterpret_cast<GnuId>(cls), adapter().new_instance) : nullptr;
}

GnuClass opt_class(GnuId object)
{
    return object ? message<GnuClass>(object, adapter().class_object) : nullptr;
}

GnuId opt_self(GnuId object)
{
    return object;
}

BOOL opt_is_kind_of_class(GnuId object, GnuClass cls)
{
    return object && message<BOOL>(object, adapter().is_kind_of_class, cls);
}

BOOL opt_responds_to_selector(GnuId object, GnuSel name)
{
    return object && message<BOOL>(object, adapter().responds_to_selector, name);
}

GnuClass get_class(const char* name)
{
    return name ? objc_lookUpClass(name) : nullptr;
}

GnuClass get_meta_class(const char* name)
{
    const auto cls = get_class(name);
    return cls ? object_getClass(reinterpret_cast<GnuId>(cls)) : nullptr;
}

// Named by the unwind tables of any guest function with cleanups. Nothing can
// unwind through guest frames yet, so reaching it is a hard error.
[[noreturn]] void personality()
{
    fatal("an exception reached a guest frame: unwinding through Mach-O code is not implemented");
}

void set_property_atomic(GnuId self, GnuSel name, GnuId value, std::ptrdiff_t offset)
{
    objc_setProperty(self, name, offset, value, YES, NO);
}

void set_property_nonatomic(GnuId self, GnuSel name, GnuId value, std::ptrdiff_t offset)
{
    objc_setProperty(self, name, offset, value, NO, NO);
}

void set_property_atomic_copy(GnuId self, GnuSel name, GnuId value, std::ptrdiff_t offset)
{
    objc_setProperty(self, name, offset, value, YES, YES);
}

void set_property_nonatomic_copy(GnuId self, GnuSel name, GnuId value, std::ptrdiff_t offset)
{
    objc_setProperty(self, name, offset, value, NO, YES);
}

} // namespace guest

template <typename Target> macho::HostSymbol function(std::string_view name, Target* target)
{
    return {name, reinterpret_cast<std::uintptr_t>(target), 0};
}

macho::HostSymbol class_symbol(std::string_view name, const void* cls)
{
    return {name, reinterpret_cast<std::uintptr_t>(cls), sizeof(void*)};
}

} // namespace

std::span<const macho::HostSymbol> libobjc_symbols()
{
    static const std::vector<macho::HostSymbol> symbols = []
    {
        const auto root = adapter().root;
        const auto protocol = objc_lookUpClass("Protocol");
        const auto meta = [](GnuClass cls)
        {
            return object_getClass(reinterpret_cast<GnuId>(cls));
        };
        return std::vector<macho::HostSymbol>{
            class_symbol("_OBJC_CLASS_$_NSObject", root),
            class_symbol("_OBJC_METACLASS_$_NSObject", meta(root)),
            class_symbol("_OBJC_CLASS_$_Protocol", protocol),
            class_symbol("_OBJC_METACLASS_$_Protocol", meta(protocol)),
            {"__objc_empty_cache", reinterpret_cast<std::uintptr_t>(&empty_cache),
             sizeof(empty_cache)},
            function("_objc_msgSend", &logic_compat_objc_msgSend),
            function("_objc_msgSend_stret", &logic_compat_objc_msgSend_stret),
            function("_objc_msgSend_fpret", &logic_compat_objc_msgSend_fpret),
            function("_objc_msgSend_fp2ret", &logic_compat_objc_msgSend_fp2ret),
            function("_objc_msgSendSuper", &logic_compat_objc_msgSendSuper),
            function("_objc_msgSendSuper_stret", &logic_compat_objc_msgSendSuper_stret),
            function("_objc_msgSendSuper2", &logic_compat_objc_msgSendSuper2),
            function("_objc_msgSendSuper2_stret", &logic_compat_objc_msgSendSuper2_stret),
            function("_objc_retain", &retain),
            function("_objc_release", &release),
            function("_objc_autorelease", &autorelease),
            function("_objc_autoreleaseReturnValue", &autorelease),
            function("_objc_retainAutoreleasedReturnValue", &retain),
            function("_objc_retainAutoreleaseReturnValue", &guest::retain_autorelease),
            function("_objc_retainAutorelease", &guest::retain_autorelease),
            function("_objc_unsafeClaimAutoreleasedReturnValue",
                     &guest::unsafe_claim_autoreleased_return_value),
            function("_objc_storeStrong", &guest::store_strong),
            function("_objc_autoreleasePoolPush", &pool_push),
            function("_objc_autoreleasePoolPop", &pool_pop),
            function("_objc_alloc", &guest::alloc),
            function("_objc_alloc_init", &guest::alloc_init),
            function("_objc_opt_new", &guest::opt_new),
            function("_objc_opt_class", &guest::opt_class),
            function("_objc_opt_self", &guest::opt_self),
            function("_objc_opt_isKindOfClass", &guest::opt_is_kind_of_class),
            function("_objc_opt_respondsToSelector", &guest::opt_responds_to_selector),
            function("_objc_getClass", &guest::get_class),
            function("_objc_lookUpClass", &guest::get_class),
            function("_objc_getMetaClass", &guest::get_meta_class),
            function("_object_getClass", &::object_getClass),
            function("_object_getClassName", &::object_getClassName),
            function("_class_getName", &::class_getName),
            function("_class_getSuperclass", &::class_getSuperclass),
            function("_class_getInstanceSize", &::class_getInstanceSize),
            function("_class_respondsToSelector", &::class_respondsToSelector),
            function("_sel_registerName", &::sel_registerName),
            function("_sel_getUid", &::sel_registerName),
            function("_sel_getName", &::sel_getName),
            function("_objc_getProperty", &::objc_getProperty),
            function("_objc_setProperty", &::objc_setProperty),
            function("_objc_setProperty_atomic", &guest::set_property_atomic),
            function("_objc_setProperty_nonatomic", &guest::set_property_nonatomic),
            function("_objc_setProperty_atomic_copy", &guest::set_property_atomic_copy),
            function("_objc_setProperty_nonatomic_copy", &guest::set_property_nonatomic_copy),
            function("_objc_copyStruct", &::objc_copyStruct),
            function("_objc_initWeak", &::objc_initWeak),
            function("_objc_storeWeak", &::objc_storeWeak),
            function("_objc_loadWeak", &::objc_loadWeak),
            function("_objc_loadWeakRetained", &::objc_loadWeakRetained),
            function("_objc_destroyWeak", &::objc_destroyWeak),
            function("_objc_copyWeak", &::objc_copyWeak),
            function("_objc_moveWeak", &::objc_moveWeak),
            function("_objc_retainBlock", &gnu::block_copy),
            function("___objc_personality_v0", &guest::personality),
        };
    }();
    return symbols;
}

} // namespace logic_compat::objc::darwin
