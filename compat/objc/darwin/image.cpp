// SPDX-License-Identifier: GPL-3.0-or-later
#include "ivar_ownership.hpp"
#include "runtime_internal.hpp"

#include <logic_compat/objc/image_notifications.hpp>

#include <algorithm>
#include <cstring>
#include <optional>
#include <unordered_map>

namespace logic_compat::objc::darwin
{
namespace
{

using macho::ErrorCode;
using macho::ParseError;

constexpr std::uint32_t vm_read = 1;
constexpr std::uint32_t vm_write = 2;
constexpr std::uint32_t vm_execute = 4;
constexpr std::size_t max_name_length = 4096;
constexpr std::size_t max_list_entries = 65536;
constexpr std::uint32_t max_instance_size = 16 * 1024 * 1024;

// Compiler-emitted records, x86_64.
struct ClassRo
{
    std::uint32_t flags;
    std::uint32_t instance_start;
    std::uint32_t instance_size;
    std::uint32_t reserved;
    std::uintptr_t ivar_layout;
    std::uintptr_t name;
    std::uintptr_t base_methods;
    std::uintptr_t base_protocols;
    std::uintptr_t ivars;
    std::uintptr_t weak_ivar_layout;
    std::uintptr_t base_properties;
};

struct ListHeader
{
    std::uint32_t entry_size_and_flags;
    std::uint32_t count;
};

struct Method
{
    std::uintptr_t name;
    std::uintptr_t types;
    std::uintptr_t imp;
};

struct RelativeMethod
{
    std::int32_t name;
    std::int32_t types;
    std::int32_t imp;
};

struct Ivar
{
    std::uintptr_t offset;
    std::uintptr_t name;
    std::uintptr_t type;
    std::uint32_t alignment_shift;
    std::uint32_t size;
};

struct Protocol
{
    std::uintptr_t isa;
    std::uintptr_t name;
    std::uintptr_t protocols;
};

struct Category
{
    std::uintptr_t name;
    std::uintptr_t cls;
    std::uintptr_t instance_methods;
    std::uintptr_t class_methods;
    std::uintptr_t protocols;
    std::uintptr_t instance_properties;
};

constexpr std::uint32_t relative_methods = 0x80000000;
constexpr std::uint32_t entry_size_mask = 0x0000fffc;
constexpr std::uint32_t list_flag_mask = 0xffff0000;
constexpr std::uintptr_t swift_class_bits = 3;
constexpr std::uintptr_t class_data_mask = ~std::uintptr_t{7};
constexpr std::uint32_t ro_meta = 1;
constexpr std::uint32_t ro_has_swift_initializer = 1U << 6;

struct Rejection
{
    ErrorCode code;
    std::string message;
};

template <typename Value> using Staged = std::expected<Value, Rejection>;

std::unexpected<Rejection> malformed(std::string message)
{
    return std::unexpected(Rejection{ErrorCode::malformed, std::move(message)});
}

std::unexpected<Rejection> unsupported(std::string message)
{
    return std::unexpected(Rejection{ErrorCode::unsupported_objc_metadata, std::move(message)});
}

// Bounds every dereference of image metadata to the image's own segments.
class ImageView
{
  public:
    ImageView(const macho::Inspection& image, const macho::MappedImage& mapping) : image_(image)
    {
        const auto base = reinterpret_cast<std::uintptr_t>(mapping.host_base());
        for (const auto& segment : image.segments)
        {
            if (segment.virtual_size != 0 && segment.initial_protection != 0 &&
                segment.virtual_address >= mapping.guest_base())
            {
                const auto begin = base + (segment.virtual_address - mapping.guest_base());
                ranges_.push_back(
                    {begin, begin + segment.virtual_size, segment.initial_protection});
                for (const auto& section : segment.sections)
                {
                    sections_.push_back({section.name,
                                         base + (section.address - mapping.guest_base()),
                                         section.size});
                }
            }
        }
    }

    [[nodiscard]] bool contains(std::uintptr_t address, std::size_t size,
                                std::uint32_t protection) const
    {
        return std::ranges::any_of(ranges_,
                                   [&](const Range& range)
                                   {
                                       return (range.protection & protection) == protection &&
                                              address >= range.begin && address <= range.end &&
                                              size <= range.end - address;
                                   });
    }

    template <typename Record>
    [[nodiscard]] Record* record(std::uintptr_t address, std::uint32_t protection = vm_read,
                                 std::size_t count = 1) const
    {
        return address % alignof(Record) == 0 && count <= max_list_entries &&
                       contains(address, count * sizeof(Record), protection)
                   ? reinterpret_cast<Record*>(address)
                   : nullptr;
    }

    [[nodiscard]] const char* string(std::uintptr_t address) const
    {
        for (const auto& range : ranges_)
        {
            if ((range.protection & vm_read) != 0 && address >= range.begin && address < range.end)
            {
                const auto limit = std::min<std::size_t>(range.end - address, max_name_length + 1);
                const auto* const text = reinterpret_cast<const char*>(address);
                const auto* const end = static_cast<const char*>(std::memchr(text, 0, limit));
                return end && end != text ? text : nullptr;
            }
        }
        return nullptr;
    }

    [[nodiscard]] Staged<std::span<const std::uint8_t>> layout(std::uintptr_t address,
                                                               std::uint32_t instance_size) const
    {
        if (address == 0)
        {
            return std::span<const std::uint8_t>{};
        }
        for (const auto& range : ranges_)
        {
            if ((range.protection & vm_read) != 0 && address >= range.begin && address < range.end)
            {
                // Each nonzero byte consumes at least one pointer-sized word.
                const auto limit =
                    std::min<std::size_t>(range.end - address, instance_size / sizeof(void*) + 1);
                const auto* bytes = reinterpret_cast<const std::uint8_t*>(address);
                if (const auto* end =
                        static_cast<const std::uint8_t*>(std::memchr(bytes, 0, limit)))
                {
                    return std::span(bytes, end + 1);
                }
            }
        }
        return malformed("invalid or unterminated Objective-C ivar layout");
    }

    // A section's contents as host pointers, or an empty span if absent.
    template <typename Element>
    [[nodiscard]] Staged<std::span<Element>> pointers(std::string_view name) const
    {
        const auto section = std::ranges::find(sections_, name, &Section::name);
        if (section == sections_.end() || section->size == 0)
        {
            return std::span<Element>{};
        }
        const auto count = section->size / sizeof(Element);
        auto* const first = section->size % sizeof(Element) == 0
                                ? record<Element>(section->address, vm_read | vm_write, count)
                                : nullptr;
        if (!first)
        {
            return malformed("invalid Objective-C section " + std::string(name));
        }
        return std::span(first, count);
    }

    [[nodiscard]] std::uint64_t slice_offset() const
    {
        return image_.slice_offset;
    }

  private:
    struct Range
    {
        std::uintptr_t begin;
        std::uintptr_t end;
        std::uint32_t protection;
    };
    struct Section
    {
        std::string_view name;
        std::uintptr_t address;
        std::uint64_t size;
    };

    const macho::Inspection& image_;
    std::vector<Range> ranges_;
    std::vector<Section> sections_;
};

Staged<std::vector<detail::MethodRecord>> methods(const ImageView& view, std::uintptr_t address)
{
    std::vector<detail::MethodRecord> result;
    if (address == 0)
    {
        return result;
    }
    const auto* const header = view.record<ListHeader>(address);
    if (!header)
    {
        return malformed("Objective-C method list is outside the image");
    }
    const bool relative = (header->entry_size_and_flags & relative_methods) != 0;
    const auto entry_size = header->entry_size_and_flags & entry_size_mask;
    if ((header->entry_size_and_flags & list_flag_mask & ~relative_methods) != 0 ||
        entry_size != (relative ? sizeof(RelativeMethod) : sizeof(Method)))
    {
        return unsupported("unsupported Objective-C method list flags or entry size");
    }
    const auto first = address + sizeof(ListHeader);
    const auto invalid = []
    {
        return malformed("invalid Objective-C method name, types or implementation");
    };
    if (header->count > max_list_entries ||
        !view.contains(first, std::size_t{header->count} * entry_size, vm_read))
    {
        return malformed("Objective-C method entries extend outside the image");
    }
    result.reserve(header->count);
    for (std::uint32_t index = 0; index < header->count; ++index)
    {
        const auto entry = first + std::uintptr_t{index} * entry_size;
        std::uintptr_t name = 0;
        std::uintptr_t types = 0;
        std::uintptr_t implementation = 0;
        if (relative)
        {
            const auto* const method = reinterpret_cast<const RelativeMethod*>(entry);
            // The name field locates a selector reference, not the string.
            const auto* const reference = view.record<std::uintptr_t>(
                entry + static_cast<std::uintptr_t>(std::intptr_t{method->name}));
            if (!reference)
            {
                return invalid();
            }
            name = *reference;
            types = entry + 4 + static_cast<std::uintptr_t>(std::intptr_t{method->types});
            implementation = entry + 8 + static_cast<std::uintptr_t>(std::intptr_t{method->imp});
        }
        else
        {
            const auto* const method = reinterpret_cast<const Method*>(entry);
            name = method->name;
            types = method->types;
            implementation = method->imp;
        }
        const auto* const selector = view.string(name);
        const auto* const encoding = types ? view.string(types) : "";
        if (!selector || !encoding || !view.contains(implementation, 1, vm_read | vm_execute))
        {
            return invalid();
        }
        result.push_back({selector, encoding, reinterpret_cast<Imp>(implementation)});
    }
    return result;
}

Staged<std::string_view> protocol_name(const ImageView& view, std::uintptr_t address)
{
    const auto* const protocol = view.record<Protocol>(address);
    const auto* const name = protocol ? view.string(protocol->name) : nullptr;
    if (!name)
    {
        return malformed("invalid Objective-C protocol record or name");
    }
    return std::string_view(name);
}

Staged<std::vector<std::string_view>> protocol_names(const ImageView& view, std::uintptr_t address)
{
    std::vector<std::string_view> names;
    if (address == 0)
    {
        return names;
    }
    const auto* const count = view.record<std::uintptr_t>(address);
    const auto* const list =
        count && *count <= max_list_entries
            ? view.record<std::uintptr_t>(address + sizeof(std::uintptr_t), vm_read, *count)
            : nullptr;
    if (!list)
    {
        return malformed("Objective-C protocol list is outside the image");
    }
    for (const auto reference : std::span(list, *count))
    {
        const auto name = protocol_name(view, reference);
        if (!name)
        {
            return std::unexpected(name.error());
        }
        names.push_back(*name);
    }
    return names;
}

Staged<std::vector<detail::IvarRecord>> ivars(const ImageView& view, std::uintptr_t address)
{
    std::vector<detail::IvarRecord> result;
    if (address == 0)
    {
        return result;
    }
    const auto* const header = view.record<ListHeader>(address);
    const auto* const list =
        header && header->entry_size_and_flags == sizeof(Ivar)
            ? view.record<Ivar>(address + sizeof(ListHeader), vm_read, header->count)
            : nullptr;
    if (!list)
    {
        return malformed("invalid Objective-C ivar list");
    }
    for (const auto& ivar : std::span(list, header->count))
    {
        if (ivar.offset == 0)
        {
            continue;
        }
        auto* const offset = view.record<std::int32_t>(ivar.offset, vm_read | vm_write);
        // An all-ones shift means pointer alignment.
        const auto shift = ivar.alignment_shift == ~std::uint32_t{0} ? 3 : ivar.alignment_shift;
        const auto* const name = ivar.name ? view.string(ivar.name) : "";
        const auto* const type = ivar.type ? view.string(ivar.type) : "";
        if (!offset || shift > 12 || ivar.size > max_instance_size)
        {
            return malformed("invalid Objective-C ivar offset or alignment");
        }
        result.push_back(
            {offset, std::uint32_t{1} << shift, ivar.size, name ? name : "", type ? type : ""});
    }
    return result;
}

Staged<detail::StagedImage> stage(const ImageView& view)
{
    detail::StagedImage image;
#define LOGIC_TRY(target, expression)                                                              \
    auto target = (expression);                                                                    \
    if (!target)                                                                                   \
    {                                                                                              \
        return std::unexpected(std::move(target.error()));                                         \
    }

    LOGIC_TRY(class_list, view.pointers<std::uintptr_t>("__objc_classlist"));
    // Registration rewrites selector references, so detect a repeat first.
    if (std::ranges::any_of(*class_list,
                            [](std::uintptr_t address)
                            {
                                return is_class(reinterpret_cast<const void*>(address));
                            }))
    {
        return unsupported("the image's classes are already registered");
    }
    LOGIC_TRY(selector_references, view.pointers<const char*>("__objc_selrefs"));
    for (auto& reference : *selector_references)
    {
        if (!view.string(reinterpret_cast<std::uintptr_t>(reference)))
        {
            return malformed("Objective-C selector reference does not name a string");
        }
        image.selector_references.push_back(&reference);
    }

    LOGIC_TRY(protocol_list, view.pointers<std::uintptr_t>("__objc_protolist"));
    for (const auto address : *protocol_list)
    {
        auto* const object = view.record<detail::ProtocolPrefix>(address, vm_read | vm_write);
        LOGIC_TRY(name, protocol_name(view, address));
        LOGIC_TRY(inherited, protocol_names(view, view.record<Protocol>(address)->protocols));
        if (!object)
        {
            return malformed("Objective-C protocol record is not writable");
        }
        image.protocols.push_back({object, *name, std::move(*inherited)});
    }
    LOGIC_TRY(protocol_references, view.pointers<detail::ProtocolPrefix*>("__objc_protorefs"));
    for (auto& reference : *protocol_references)
    {
        LOGIC_TRY(name, protocol_name(view, reinterpret_cast<std::uintptr_t>(reference)));
        image.protocol_references.emplace_back(&reference, *name);
    }

    std::unordered_map<Class, std::size_t> local;
    std::vector<detail::StagedClass> classes;
    for (const auto address : *class_list)
    {
        auto* const cls = view.record<ClassObject>(address, vm_read | vm_write);
        auto* const meta = cls ? view.record<ClassObject>(
                                     reinterpret_cast<std::uintptr_t>(cls->isa), vm_read | vm_write)
                               : nullptr;
        if (!meta || meta == cls || !local.emplace(cls, classes.size()).second)
        {
            return malformed("invalid or repeated Objective-C class record");
        }
        if ((cls->data & swift_class_bits) != 0)
        {
            return unsupported("Swift class metadata is unsupported");
        }
        const auto* const ro = view.record<ClassRo>(cls->data & class_data_mask);
        const auto* const meta_ro = view.record<ClassRo>(meta->data & class_data_mask);
        const auto* const name = ro ? view.string(ro->name) : nullptr;
        if (!meta_ro || !name || (ro->flags & ro_meta) != 0 || (meta_ro->flags & ro_meta) == 0 ||
            ro->instance_start > ro->instance_size || ro->instance_size > max_instance_size)
        {
            return malformed("invalid Objective-C class data");
        }
        // A Swift @objc @implementation can have an untagged class data pointer.
        if ((ro->flags & ro_has_swift_initializer) != 0)
        {
            return unsupported("class " + std::string(name) +
                               " requires a Swift layout initializer");
        }
        LOGIC_TRY(instance_methods, methods(view, ro->base_methods));
        LOGIC_TRY(class_methods, methods(view, meta_ro->base_methods));
        LOGIC_TRY(instance_variables, ivars(view, ro->ivars));
        LOGIC_TRY(strong, view.layout(ro->ivar_layout, ro->instance_size));
        LOGIC_TRY(weak, view.layout(ro->weak_ivar_layout, ro->instance_size));
        if (const auto result = detail::stage_ivar_ownership(
                ro->flags, ro->instance_start, ro->instance_size, *strong, *weak, *instance_methods,
                *instance_variables);
            !result)
        {
            return unsupported("class " + std::string(name) + ": " + std::string(result.error()));
        }
        LOGIC_TRY(adopted, protocol_names(view, ro->base_protocols));
        classes.push_back({cls, meta, name, ro->instance_start, ro->instance_size,
                           std::move(*instance_methods), std::move(*class_methods),
                           std::move(*instance_variables), std::move(*adopted)});
    }
    const auto known = [&](Class cls)
    {
        return local.contains(cls) || is_class(cls);
    };
    // Order superclasses first; a chain longer than the class count is a cycle.
    std::vector<bool> placed(classes.size());
    const auto place = [&](this const auto& self, std::size_t index,
                           std::size_t depth) -> Staged<void>
    {
        if (placed[index])
        {
            return {};
        }
        auto& record = classes[index];
        const auto superclass = record.cls->superclass;
        if (depth > classes.size() || (superclass && !known(superclass)))
        {
            return malformed("superclass of " + std::string(record.name) +
                             " is cyclic or not a registered class");
        }
        if (const auto parent = local.find(superclass); superclass && parent != local.end())
        {
            if (auto result = self(parent->second, depth + 1); !result)
            {
                return result;
            }
        }
        const auto expected_meta_parent = superclass ? superclass->isa : record.cls;
        if (record.meta->superclass != expected_meta_parent || !record.meta->isa ||
            (!is_class(record.meta->isa) &&
             std::ranges::none_of(classes,
                                  [&](const detail::StagedClass& other)
                                  {
                                      return other.meta == record.meta->isa;
                                  })))
        {
            return malformed("invalid Objective-C metaclass links for " + std::string(record.name));
        }
        placed[index] = true;
        image.classes.push_back(std::move(record));
        return {};
    };
    for (std::size_t index = 0; index < classes.size(); ++index)
    {
        if (auto result = place(index, 0); !result)
        {
            return std::unexpected(std::move(result.error()));
        }
    }

    for (const std::string_view section : {"__objc_classrefs", "__objc_superrefs"})
    {
        LOGIC_TRY(references, view.pointers<Class>(section));
        for (auto& reference : *references)
        {
            const auto metaclass = [&](const detail::StagedClass& record)
            {
                return record.meta == reference;
            };
            if (reference && !known(reference) && std::ranges::none_of(image.classes, metaclass))
            {
                return malformed("Objective-C class reference names an unknown class");
            }
            if (reference)
            {
                image.class_references.push_back(&reference);
            }
        }
    }

    LOGIC_TRY(category_list, view.pointers<std::uintptr_t>("__objc_catlist"));
    for (const auto address : *category_list)
    {
        const auto* const category = view.record<Category>(address);
        const auto cls = category ? reinterpret_cast<Class>(category->cls) : nullptr;
        if (!cls || !known(cls))
        {
            return malformed("Objective-C category extends a class that is not registered");
        }
        LOGIC_TRY(instance_methods, methods(view, category->instance_methods));
        LOGIC_TRY(class_methods, methods(view, category->class_methods));
        LOGIC_TRY(adopted, protocol_names(view, category->protocols));
        image.categories.push_back(
            {cls, std::move(*instance_methods), std::move(*class_methods), std::move(*adopted)});
    }
#undef LOGIC_TRY
    return image;
}

} // namespace

std::expected<RegisteredImage, ParseError> register_image(const macho::BoundGraph& bound,
                                                          std::size_t image_index)
{
    const auto reject = [&](ErrorCode code, std::string message)
    {
        const auto offset = image_index < bound.inspections().size()
                                ? bound.inspections()[image_index].slice_offset
                                : 0;
        return std::unexpected(ParseError{code, offset, std::move(message)});
    };
    if (image_index >= bound.mappings().size() || bound.graph().images[image_index].host_provided)
    {
        return reject(ErrorCode::unsupported_objc_metadata,
                      "Objective-C image index does not name a mapped file image");
    }
    // Forces the root classes to exist before any superclass is checked.
    static_cast<void>(nsobject_class());
    const ImageView view(bound.inspections()[image_index], bound.mappings()[image_index]);
    const auto staged = stage(view);
    if (!staged)
    {
        return reject(staged.error().code, staged.error().message);
    }
    const bool notify = receives_image_notifications(bound.inspections()[image_index]);
    if (notify && !bound.image_header(image_index))
    {
        return reject(ErrorCode::malformed, "missing mapped header for Objective-C notification");
    }
    const auto loads = detail::commit_image(*staged);
    if (!loads)
    {
        return reject(ErrorCode::unsupported_objc_metadata, loads.error());
    }
    if (notify)
    {
        notify_image_commit(bound, image_index);
    }
    const auto load = sel_register("load");
    for (const auto& [cls, implementation] : *loads)
    {
        reinterpret_cast<void (*)(Class, Sel)>(implementation)(cls, load);
    }
    return RegisteredImage{staged->classes.size(), staged->categories.size(),
                           staged->protocols.size()};
}

} // namespace logic_compat::objc::darwin
