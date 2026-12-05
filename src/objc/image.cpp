// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/image.hpp>

#include <algorithm>
#include <array>
#include <cstring>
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
constexpr std::size_t method_size = 24;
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
            if (section.name == "__objc_methlist" && section.size != 0)
            {
                return reject(ErrorCode::unsupported_objc_metadata,
                              "relative Objective-C method lists are unsupported");
            }
            if (section.size != 0 &&
                (section.name == "__objc_catlist" || section.name == "__objc_nlclslist" ||
                 section.name == "__objc_protolist" || section.name == "__objc_classrefs"))
            {
                return reject(ErrorCode::unsupported_objc_metadata,
                              "unsupported Objective-C category, protocol or class references");
            }
        }
    }
    const auto classlist = section_view(image, mapping, "__objc_classlist", read);
    const auto classdata = section_view(image, mapping, "__objc_data", read);
    const auto constants = section_view(image, mapping, "__objc_const", read);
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
    if (field<std::uint32_t>(ro, 0) != 2 || field<std::uint32_t>(meta_ro, 0) != 3 ||
        field<std::uint32_t>(ro, 8) > pointer_size || field<std::uint64_t>(meta_ro, 32) != 0)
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
    const auto methods = at(constants, field<std::uint64_t>(ro, 32), 8 + method_size);
    if (!methods.empty() && (field<std::uint32_t>(methods, 0) & 0x80000000U) != 0)
    {
        return reject(ErrorCode::unsupported_objc_metadata,
                      "relative Objective-C method lists are unsupported");
    }
    if (methods.empty() || field<std::uint32_t>(methods, 0) != method_size ||
        field<std::uint32_t>(methods, 4) != 1)
    {
        return malformed("expected exactly one traditional Objective-C method entry");
    }
    const auto method_name = name_at(methodnames, field<std::uint64_t>(methods, 8));
    const auto encoding = linked_name_at(types, field<std::uint64_t>(methods, 16));
    const auto target = at(code, field<std::uint64_t>(methods, 24), 1);
    if (method_name.empty() || encoding.empty() || target.empty())
    {
        return malformed("invalid Objective-C method name, encoding or implementation");
    }
    if (encoding != "Q@:" && encoding != "Q16@0:8")
    {
        return reject(ErrorCode::unsupported_objc_metadata,
                      "unsupported Objective-C method encoding");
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
    const auto selector = logic_compat_objc_selector(method_name.data());
    const auto imp = reinterpret_cast<MaccompatObjcImp>(target.data());
    if (!selector || !logic_compat_objc_add_method(registered, selector, imp, encoding.data()))
    {
        logic_compat_objc_dispose_class(registered);
        return reject(ErrorCode::unsupported_objc_metadata,
                      "cannot install the Objective-C method");
    }
    for (std::size_t index = 0; index < selref_count; ++index)
    {
        std::memcpy(selrefs.data() + index * pointer_size, &selectors[index], pointer_size);
    }
    logic_compat_objc_register(registered);
    return registered;
}

} // namespace logic_compat::objc
