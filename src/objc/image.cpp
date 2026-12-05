// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/image.hpp>

#include "runtime_internal.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <span>
#include <string_view>

namespace logic_compat::objc
{
namespace
{

using macho::ErrorCode;
using macho::ParseError;
using Bytes = std::span<std::byte>;
constexpr std::size_t pointer_size = sizeof(std::uint64_t);
constexpr std::size_t class_size = 40;
constexpr std::size_t ro_size = 72;
constexpr std::size_t absolute_method_size = 24;
constexpr std::size_t relative_method_size = 12;
constexpr std::uint32_t relative_method_flag = 0x80000000;
constexpr std::size_t max_selrefs = 32;
constexpr std::uint32_t read = 1;
constexpr std::uint32_t write = 2;
constexpr std::uint32_t execute = 4;
static_assert(sizeof(std::uintptr_t) == pointer_size);

bool fits(std::uint64_t size, std::uint64_t offset, std::uint64_t length)
{
    return offset <= size && length <= size - offset;
}

template <typename T> T field(Bytes bytes, std::size_t offset)
{
    T value{};
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

Bytes at(Bytes pool, std::uint64_t address, std::size_t size)
{
    const auto base = reinterpret_cast<std::uintptr_t>(pool.data());
    if (address < base || !fits(pool.size(), address - base, size))
    {
        return {};
    }
    return pool.subspan(address - base, size);
}

std::optional<std::uint64_t> relative_address(Bytes entry, std::size_t offset)
{
    // Each signed displacement is relative to the address of its own field.
    const auto origin = reinterpret_cast<std::uintptr_t>(entry.data() + offset);
    const std::int64_t delta = field<std::int32_t>(entry, offset);
    if (delta < 0)
    {
        const auto distance = static_cast<std::uint64_t>(-delta);
        if (distance > origin)
        {
            return std::nullopt;
        }
        return origin - distance;
    }
    const auto distance = static_cast<std::uint64_t>(delta);
    if (distance > std::numeric_limits<std::uintptr_t>::max() - origin)
    {
        return std::nullopt;
    }
    return origin + distance;
}

std::string_view name_at(Bytes pool, std::uint64_t address)
{
    const auto head = at(pool, address, 1);
    if (head.empty())
    {
        return {};
    }
    const auto remaining = pool.subspan(static_cast<std::size_t>(head.data() - pool.data()));
    const auto candidate = remaining.first(std::min<std::size_t>(remaining.size(), 128));
    const auto end = std::ranges::find(candidate, std::byte{0});
    if (end == candidate.end())
    {
        return {};
    }
    return {reinterpret_cast<const char*>(candidate.data()),
            static_cast<std::size_t>(end - candidate.begin())};
}

Bytes section_view(const macho::Inspection& image, const macho::MappedImage& mapping,
                   std::string_view name, std::uint32_t permissions)
{
    Bytes result;
    for (const auto& segment : image.segments)
    {
        for (const auto& section : segment.sections)
        {
            if (section.name != name)
            {
                continue;
            }
            if (!result.empty() || !section.has_file_contents || section.size == 0 ||
                (segment.initial_protection & permissions) != permissions ||
                section.segment_name != segment.name || section.address < segment.virtual_address ||
                section.address < mapping.guest_base())
            {
                return {};
            }
            const auto within_segment = section.address - segment.virtual_address;
            const auto offset = section.address - mapping.guest_base();
            if (!fits(segment.file_size, within_segment, section.size) ||
                section.file_offset != segment.file_offset + within_segment ||
                !fits(mapping.size(), offset, section.size))
            {
                return {};
            }
            result = {mapping.host_base() + offset, static_cast<std::size_t>(section.size)};
        }
    }
    return result;
}

} // namespace

std::expected<MaccompatClass, ParseError> register_image(const macho::BoundGraph& bound,
                                                         std::size_t image_index)
{
    if (image_index >= bound.mappings().size())
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_objc_metadata, 0,
                                          "Objective-C image index is outside the graph"});
    }
    const auto& mapping = bound.mappings()[image_index];
    const auto& image = bound.inspections()[image_index];
    const auto reject = [&](ErrorCode code, const char* message)
    {
        return std::unexpected(ParseError{code, image.slice_offset, message});
    };
    const auto malformed = [&](const char* message)
    {
        return reject(ErrorCode::malformed, message);
    };
    for (const auto& segment : image.segments)
    {
        for (const auto& section : segment.sections)
        {
            if (section.size != 0 &&
                (section.name == "__objc_catlist" || section.name == "__objc_nlclslist" ||
                 section.name == "__objc_protolist"))
            {
                return reject(ErrorCode::unsupported_objc_metadata,
                              "unsupported Objective-C category, protocol or non-lazy class");
            }
        }
    }
    const auto classlist = section_view(image, mapping, "__objc_classlist", read);
    const auto classdata = section_view(image, mapping, "__objc_data", read);
    const auto constants = section_view(image, mapping, "__objc_const", read);
    const auto relative_lists = section_view(image, mapping, "__objc_methlist", read);
    const auto classnames = section_view(image, mapping, "__objc_classname", read);
    const auto methodnames = section_view(image, mapping, "__objc_methname", read);
    const auto types = section_view(image, mapping, "__objc_methtype", read);
    const auto cstrings = section_view(image, mapping, "__cstring", read);
    const auto linked_name_at = [&](Bytes preferred, std::uint64_t address)
    {
        // The linker may merge class names and type encodings into __cstring.
        const auto name = name_at(preferred, address);
        return name.empty() ? name_at(cstrings, address) : name;
    };
    const auto code = section_view(image, mapping, "__text", read | execute);
    const auto selrefs = section_view(image, mapping, "__objc_selrefs", read | write);
    if (classlist.size() != pointer_size || selrefs.empty() || selrefs.size() % pointer_size != 0 ||
        selrefs.size() / pointer_size > max_selrefs)
    {
        return malformed("invalid Objective-C class list or selector references");
    }
    const auto class_address = field<std::uint64_t>(classlist, 0);
    const auto cls = at(classdata, class_address, class_size);
    if (cls.empty() || class_address % pointer_size != 0)
    {
        return malformed("Objective-C class pointer is outside class data");
    }
    const auto meta_address = field<std::uint64_t>(cls, 0);
    const auto meta = at(classdata, meta_address, class_size);
    if (field<std::uint64_t>(cls, 8) != 0)
    {
        return reject(ErrorCode::unsupported_objc_metadata,
                      "only a root Objective-C class is supported");
    }
    if (meta.empty() || meta_address % pointer_size != 0 || meta_address == class_address ||
        field<std::uint64_t>(meta, 0) != meta_address ||
        field<std::uint64_t>(meta, 8) != class_address)
    {
        return malformed("invalid Objective-C root metaclass");
    }
    const auto ro = at(constants, field<std::uint64_t>(cls, 32), ro_size);
    const auto meta_ro = at(constants, field<std::uint64_t>(meta, 32), ro_size);
    if (ro.empty() || meta_ro.empty())
    {
        return malformed("Objective-C class read-only data is outside the image");
    }
    // The supported compiler layout is a root class (RO_ROOT) and its root
    // metaclass (RO_ROOT | RO_META), without layout or metadata extensions.
    if (field<std::uint32_t>(meta_ro, 0) != 3 || field<std::uint32_t>(meta_ro, 4) != class_size ||
        field<std::uint32_t>(meta_ro, 8) != class_size)
    {
        return malformed("invalid Objective-C root metaclass layout");
    }
    if (field<std::uint32_t>(ro, 0) != 2 || field<std::uint32_t>(ro, 8) > pointer_size)
    {
        return reject(ErrorCode::unsupported_objc_metadata,
                      "unsupported Objective-C root class layout");
    }
    for (const auto offset : {16U, 40U, 48U, 56U, 64U})
    {
        if (field<std::uint64_t>(ro, offset) || field<std::uint64_t>(meta_ro, offset))
        {
            return reject(ErrorCode::unsupported_objc_metadata,
                          "Objective-C ivars, properties and protocols are unsupported");
        }
    }
    const auto class_name = linked_name_at(classnames, field<std::uint64_t>(ro, 24));
    if (class_name.empty() ||
        class_name != linked_name_at(classnames, field<std::uint64_t>(meta_ro, 24)))
    {
        return malformed("invalid Objective-C class name");
    }
    struct DecodedMethod
    {
        std::string_view name;
        std::string_view encoding;
        MaccompatObjcImp imp;
    };
    const auto decode_method =
        [&](std::uint64_t method_list_address) -> std::expected<DecodedMethod, ParseError>
    {
        constexpr std::size_t method_header_size = 8;
        const auto method_pool = at(relative_lists, method_list_address, method_header_size).empty()
                                     ? constants
                                     : relative_lists;
        const auto header = at(method_pool, method_list_address, method_header_size);
        if (header.empty())
        {
            return malformed("Objective-C method list is outside its section");
        }
        const auto layout = field<std::uint32_t>(header, 0);
        const bool relative = layout == (relative_method_flag | relative_method_size);
        if (!relative && layout != absolute_method_size)
        {
            return reject(ErrorCode::unsupported_objc_metadata,
                          "unsupported Objective-C method list flags or stride");
        }
        const auto method_size = relative ? relative_method_size : absolute_method_size;
        const auto methods = at(method_pool, method_list_address, method_header_size + method_size);
        if (methods.empty() || field<std::uint32_t>(header, 4) != 1)
        {
            return malformed("expected exactly one Objective-C method entry");
        }
        const auto entry = methods.subspan(method_header_size);
        std::uint64_t name_address = 0;
        std::uint64_t encoding_address = 0;
        std::uint64_t imp_address = 0;
        if (relative)
        {
            const auto reference = relative_address(entry, 0);
            const auto slot = reference ? at(selrefs, *reference, pointer_size) : Bytes{};
            if (slot.empty() ||
                static_cast<std::size_t>(slot.data() - selrefs.data()) % pointer_size != 0)
            {
                return malformed(
                    "relative Objective-C selector offset does not name a selector slot");
            }
            name_address = field<std::uint64_t>(slot, 0);
            const auto encoding_target = relative_address(entry, 4);
            const auto imp_target = relative_address(entry, 8);
            if (!encoding_target || !imp_target)
            {
                return malformed("relative Objective-C method offset overflows");
            }
            encoding_address = *encoding_target;
            imp_address = *imp_target;
        }
        else
        {
            name_address = field<std::uint64_t>(entry, 0);
            encoding_address = field<std::uint64_t>(entry, 8);
            imp_address = field<std::uint64_t>(entry, 16);
        }
        const auto method_name = name_at(methodnames, name_address);
        const auto encoding = linked_name_at(types, encoding_address);
        const auto target = at(code, imp_address, 1);
        if (relative && encoding.empty())
        {
            return malformed("relative Objective-C type offset does not name an encoding");
        }
        if (relative && target.empty())
        {
            return malformed(
                "relative Objective-C implementation offset is outside executable code");
        }
        if (method_name.empty() || encoding.empty() || target.empty())
        {
            return malformed("invalid Objective-C method name, encoding or implementation");
        }
        if (encoding != "Q@:" && encoding != "Q16@0:8")
        {
            return reject(ErrorCode::unsupported_objc_metadata,
                          "unsupported Objective-C method encoding");
        }
        return DecodedMethod{method_name, encoding,
                             reinterpret_cast<MaccompatObjcImp>(target.data())};
    };
    const auto instance_method = decode_method(field<std::uint64_t>(ro, 32));
    if (!instance_method)
    {
        return std::unexpected(instance_method.error());
    }
    std::optional<DecodedMethod> class_method;
    if (const auto meta_methods = field<std::uint64_t>(meta_ro, 32); meta_methods != 0)
    {
        const auto method = decode_method(meta_methods);
        if (!method)
        {
            return std::unexpected(method.error());
        }
        class_method = *method;
    }

    const auto classrefs = section_view(image, mapping, "__objc_classrefs", read | write);
    const bool has_classrefs = std::ranges::any_of(
        image.segments,
        [](const auto& segment)
        {
            return std::ranges::any_of(segment.sections,
                                       [](const auto& section)
                                       {
                                           return section.name == "__objc_classrefs" &&
                                                  section.size != 0;
                                       });
        });
    if (has_classrefs &&
        (classrefs.size() != pointer_size || field<std::uint64_t>(classrefs, 0) != class_address))
    {
        return malformed("expected one writable Objective-C class reference to the local root");
    }
    if (has_classrefs)
    {
        const auto class_slot = reinterpret_cast<std::uintptr_t>(classrefs.data());
        const auto selector_begin = reinterpret_cast<std::uintptr_t>(selrefs.data());
        if (class_slot < selector_begin + selrefs.size() &&
            selector_begin < class_slot + classrefs.size())
        {
            return malformed("Objective-C class and selector references overlap");
        }
    }
    const auto selref_count = selrefs.size() / pointer_size;
    std::array<std::string_view, max_selrefs> names;
    for (std::size_t index = 0; index < selref_count; ++index)
    {
        names[index] = name_at(methodnames, field<std::uint64_t>(selrefs, index * pointer_size));
        if (names[index].empty())
        {
            return malformed("invalid Objective-C selector reference");
        }
    }

    const auto registered = logic_compat_objc_allocate(nullptr, class_name.data(), 0);
    if (!registered)
    {
        return reject(ErrorCode::unsupported_objc_metadata,
                      "cannot allocate the Objective-C class");
    }
    std::array<MaccompatSelector, max_selrefs> selectors;
    for (std::size_t index = 0; index < selref_count; ++index)
    {
        selectors[index] = logic_compat_objc_selector(names[index].data());
        if (!selectors[index])
        {
            logic_compat_objc_dispose_class(registered);
            return reject(ErrorCode::unsupported_objc_metadata,
                          "Objective-C selector table is full");
        }
    }
    const auto selector = logic_compat_objc_selector(instance_method->name.data());
    if (!selector ||
        !logic_compat_objc_add_method(registered, selector, instance_method->imp,
                                      instance_method->encoding.data()) ||
        (class_method && !detail::add_class_method(
                             registered, logic_compat_objc_selector(class_method->name.data()),
                             class_method->imp, class_method->encoding.data())))
    {
        logic_compat_objc_dispose_class(registered);
        return reject(ErrorCode::unsupported_objc_metadata,
                      "cannot install the Objective-C method");
    }
    for (std::size_t index = 0; index < selref_count; ++index)
    {
        std::memcpy(selrefs.data() + index * pointer_size, &selectors[index], pointer_size);
    }
    if (has_classrefs)
    {
        std::memcpy(classrefs.data(), &registered, pointer_size);
    }
    logic_compat_objc_register(registered);
    return registered;
}

} // namespace logic_compat::objc
