// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/image.hpp>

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
constexpr std::size_t max_classrefs = 32;
constexpr std::uint32_t read = 1;
constexpr std::uint32_t write = 2;
constexpr std::uint32_t execute = 4;
static_assert(sizeof(std::uintptr_t) == pointer_size);

bool fits(std::uint64_t size, std::uint64_t offset, std::uint64_t length)
{
    return offset <= size && length <= size - offset;
}

bool overlaps(Bytes left, Bytes right)
{
    if (left.empty() || right.empty())
    {
        return false;
    }
    return left.data() < right.data() + right.size() && right.data() < left.data() + left.size();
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
    return register_image(bound, image_index, {});
}

std::expected<MaccompatClass, ParseError>
register_image(const macho::BoundGraph& bound, std::size_t image_index,
               std::span<const ImportedClass> imported_classes)
{
    const auto classes = register_image_classes(bound, image_index, imported_classes);
    if (!classes)
    {
        return std::unexpected(classes.error());
    }
    return classes->front();
}

std::expected<ImageClasses, ParseError>
register_image_classes(const macho::BoundGraph& bound, std::size_t image_index,
                       std::span<const ImportedClass> imported_classes)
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
    bool has_classrefs = false;
    bool has_superrefs = false;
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
            has_classrefs |= section.name == "__objc_classrefs" && section.size != 0;
            has_superrefs |= section.name == "__objc_superrefs";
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
    constexpr auto max_classes = ImageClasses{}.size();
    if ((classlist.size() != pointer_size && classlist.size() != max_classes * pointer_size) ||
        selrefs.empty() || selrefs.size() % pointer_size != 0 ||
        selrefs.size() / pointer_size > max_selrefs)
    {
        return malformed("invalid Objective-C class list or selector references");
    }
    struct DecodedMethod
    {
        std::string_view name;
        std::string_view encoding;
        MaccompatObjcImp imp;
    };
    const auto decode_entry = [&](Bytes entry,
                                  bool relative) -> std::expected<DecodedMethod, ParseError>
    {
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
        return DecodedMethod{method_name, encoding,
                             reinterpret_cast<MaccompatObjcImp>(target.data())};
    };
    const auto decode_list = [&](std::uint64_t address, std::span<DecodedMethod> destination,
                                 bool view_methods) -> std::expected<void, ParseError>
    {
        constexpr std::size_t header_size = 8;
        const auto pool =
            at(relative_lists, address, header_size).empty() ? constants : relative_lists;
        const auto header = at(pool, address, header_size);
        if (header.empty())
        {
            return malformed("Objective-C method list is outside its section");
        }
        const auto layout = field<std::uint32_t>(header, 0);
        const bool relative = layout == (relative_method_flag | relative_method_size);
        if (!relative && (view_methods || layout != absolute_method_size))
        {
            return reject(ErrorCode::unsupported_objc_metadata,
                          "unsupported Objective-C method list flags or stride");
        }
        const auto stride = relative ? relative_method_size : absolute_method_size;
        const auto count = field<std::uint32_t>(header, 4);
        if (count < (view_methods ? 2U : 1U) || count > destination.size())
        {
            return malformed(view_methods ? "expected two or three NSView method entries"
                                          : "expected exactly one Objective-C method entry");
        }
        const auto list = at(pool, address, header_size + count * stride);
        if (list.empty())
        {
            return malformed("Objective-C method entries extend outside their section");
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto method =
                decode_entry(list.subspan(header_size + i * stride, stride), relative);
            if (!method)
            {
                return std::unexpected(method.error());
            }
            const auto encoding = method->encoding;
            const bool supported =
                view_methods
                    ? ((method->name == "drawRect:" &&
                        encoding == "v48@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16") ||
                       (method->name == "keyDown:" && encoding == "v24@0:8@16") ||
                       (count == 3 && method->name == "bounds" &&
                        encoding == "{CGRect={CGPoint=dd}{CGSize=dd}}16@0:8"))
                    : (encoding == "Q@:" || encoding == "Q16@0:8" || encoding == "c24@0:8@16");
            const auto previous = destination.first(i);
            if (!supported ||
                std::ranges::find(previous, method->name, &DecodedMethod::name) != previous.end())
            {
                return reject(ErrorCode::unsupported_objc_metadata,
                              "unsupported Objective-C method encoding or duplicate selector");
            }
            destination[i] = *method;
        }
        return {};
    };
    struct ClassRecord
    {
        std::uint64_t address;
        std::uint64_t meta_address;
        Bytes cls;
        Bytes meta;
        std::string_view name;
        std::array<DecodedMethod, 3> instance_methods{};
        DecodedMethod class_method{};
        MaccompatClass imported_parent = nullptr;
        MaccompatClass handle = nullptr;
    };
    std::array<ClassRecord, max_classes> records{};
    const auto classes = std::span(records).first(classlist.size() / pointer_size);
    for (std::size_t index = 0; index < classes.size(); ++index)
    {
        auto& record = classes[index];
        record.address = field<std::uint64_t>(classlist, index * pointer_size);
        record.cls = at(classdata, record.address, class_size);
        if (record.cls.empty() || record.address % pointer_size != 0)
        {
            return malformed("Objective-C class pointer is outside class data");
        }
        record.meta_address = field<std::uint64_t>(record.cls, 0);
        record.meta = at(classdata, record.meta_address, class_size);
        if (record.meta.empty() || record.meta_address % pointer_size != 0)
        {
            return malformed("Objective-C metaclass pointer is outside class data");
        }
    }
    const auto no_superclass = [](const ClassRecord& record)
    {
        return field<std::uint64_t>(record.cls, 8) == 0;
    };
    if (!no_superclass(classes.front()) && classes.size() == 2)
    {
        std::swap(classes[0], classes[1]);
    }
    const auto& root = classes.front();
    if (!no_superclass(root))
    {
        return malformed("invalid Objective-C superclass link");
    }
    std::array<std::uint64_t, 2 * max_classes> addresses{};
    for (std::size_t index = 0; index < classes.size(); ++index)
    {
        addresses[2 * index] = classes[index].address;
        addresses[2 * index + 1] = classes[index].meta_address;
    }
    const auto used_addresses = std::span(addresses).first(2 * classes.size());
    std::ranges::sort(used_addresses);
    for (std::size_t index = 1; index < used_addresses.size(); ++index)
    {
        if (used_addresses[index] - used_addresses[index - 1] < class_size)
        {
            return malformed("overlapping Objective-C class or metaclass records");
        }
    }
    const auto& data_imports = bound.objc_data_imports();
    const auto import_count =
        std::ranges::count(data_imports, image_index, &macho::BoundObjcDataImport::image_index);
    const auto view_authority = std::ranges::find(imported_classes, "NSView", &ImportedClass::name);
    const auto authorized_view_slot =
        [&](Bytes record, std::size_t field_offset, macho::ObjcDataBindKind kind)
    {
        const auto offset =
            static_cast<std::uint64_t>(record.data() - mapping.host_base()) + field_offset;
        return std::ranges::any_of(
            data_imports,
            [&](const auto& binding)
            {
                return binding.image_index == image_index && binding.slot_offset == offset &&
                       binding.kind == kind && binding.class_name == "NSView" &&
                       binding.target == field<std::uint64_t>(record, field_offset) &&
                       view_authority != imported_classes.end() &&
                       binding.provider_index == view_authority->provider_index;
            });
    };
    for (auto& record : classes)
    {
        const bool is_root = &record == &root;
        if (!is_root && field<std::uint64_t>(record.cls, 8) != root.address)
        {
            if (import_count == 0)
            {
                return malformed("invalid Objective-C superclass link");
            }
            using Kind = macho::ObjcDataBindKind;
            if (!authorized_view_slot(record.cls, 8, Kind::class_object) ||
                !authorized_view_slot(record.meta, 0, Kind::metaclass) ||
                !authorized_view_slot(record.meta, 8, Kind::metaclass))
            {
                return reject(ErrorCode::unsupported_objc_metadata,
                              "invalid or unauthorized Objective-C NSView inheritance bind");
            }
            record.imported_parent = logic_compat_objc_get_class("NSView");
            if (!record.imported_parent)
            {
                return reject(ErrorCode::unsupported_objc_metadata, "NSView is not registered");
            }
        }
        else if (field<std::uint64_t>(record.meta, 0) != root.meta_address ||
                 field<std::uint64_t>(record.meta, 8) !=
                     (is_root ? root.address : root.meta_address))
        {
            return malformed("invalid Objective-C metaclass superclass or isa link");
        }
        const auto ro = at(constants, field<std::uint64_t>(record.cls, 32), ro_size);
        const auto meta_ro = at(constants, field<std::uint64_t>(record.meta, 32), ro_size);
        if (ro.empty() || meta_ro.empty())
        {
            return malformed("Objective-C class read-only data is outside the image");
        }
        // RO_ROOT is present on the root pair; RO_META identifies metaclass data.
        if (field<std::uint32_t>(meta_ro, 0) != (is_root ? 3U : 1U) ||
            field<std::uint32_t>(meta_ro, 4) != class_size ||
            field<std::uint32_t>(meta_ro, 8) != class_size)
        {
            return malformed("invalid Objective-C metaclass layout");
        }
        const auto instance_size = field<std::uint32_t>(ro, 8);
        if (field<std::uint32_t>(ro, 0) != (is_root ? 2U : 0U) || instance_size > pointer_size ||
            field<std::uint32_t>(ro, 4) > instance_size)
        {
            return reject(ErrorCode::unsupported_objc_metadata,
                          "unsupported Objective-C class layout");
        }
        for (const auto offset : {16U, 40U, 48U, 56U, 64U})
        {
            if (field<std::uint64_t>(ro, offset) || field<std::uint64_t>(meta_ro, offset))
            {
                return reject(ErrorCode::unsupported_objc_metadata,
                              "Objective-C ivars, properties and protocols are unsupported");
            }
        }
        record.name = linked_name_at(classnames, field<std::uint64_t>(ro, 24));
        if (record.name.empty() ||
            record.name != linked_name_at(classnames, field<std::uint64_t>(meta_ro, 24)) ||
            (!is_root && record.name == root.name))
        {
            return malformed("invalid or duplicate Objective-C class name");
        }
        const auto methods = field<std::uint64_t>(ro, 32);
        const auto meta_methods = field<std::uint64_t>(meta_ro, 32);
        if (record.imported_parent && (!methods || meta_methods))
        {
            return malformed("expected NSView instance methods only");
        }
        if (methods)
        {
            const auto destination =
                std::span(record.instance_methods)
                    .first(record.imported_parent ? record.instance_methods.size() : 1);
            const auto result =
                decode_list(methods, destination, record.imported_parent != nullptr);
            if (!result)
            {
                return std::unexpected(result.error());
            }
        }
        if (meta_methods)
        {
            const auto result =
                decode_list(meta_methods, std::span(&record.class_method, 1), false);
            if (!result)
            {
                return std::unexpected(result.error());
            }
        }
    }
    if (import_count != (classes.back().imported_parent ? 3 : 0))
    {
        return malformed("unexpected Objective-C data bind outside inheritance links");
    }

    const auto classrefs = section_view(image, mapping, "__objc_classrefs", read | write);
    const auto superrefs = section_view(image, mapping, "__objc_superrefs", read | write);
    const auto valid_reference_table = [](Bytes table)
    {
        return !table.empty() && table.size() % pointer_size == 0 &&
               table.size() / pointer_size <= max_classrefs &&
               reinterpret_cast<std::uintptr_t>(table.data()) % pointer_size == 0;
    };
    if (has_classrefs && !valid_reference_table(classrefs))
    {
        return malformed("invalid writable Objective-C class reference table");
    }
    if (has_superrefs && !valid_reference_table(superrefs))
    {
        return malformed("invalid writable Objective-C super reference table");
    }
    if (overlaps(superrefs, selrefs) || overlaps(superrefs, classrefs))
    {
        return malformed("Objective-C super references overlap selector or class references");
    }
    std::array<const ClassRecord*, max_classrefs> super_owners{};
    const auto superref_count = superrefs.size() / pointer_size;
    for (std::size_t index = 0; index < superref_count; ++index)
    {
        const auto address = field<std::uint64_t>(superrefs, index * pointer_size);
        const auto owner = std::ranges::find_if(classes,
                                                [&](const ClassRecord& record)
                                                {
                                                    return record.address == address ||
                                                           record.meta_address == address;
                                                });
        if (owner == classes.end())
        {
            return malformed(
                "Objective-C super reference does not name a local class or metaclass");
        }
        super_owners[index] = &*owner;
    }
    struct ClassReference
    {
        const ClassRecord* local = nullptr;
        MaccompatClass imported = nullptr;
    };
    std::array<ClassReference, max_classrefs> referenced_classes{};
    if (has_classrefs)
    {
        if (overlaps(classrefs, selrefs))
        {
            return malformed("Objective-C class and selector references overlap");
        }
        for (std::size_t index = 0; index < classrefs.size() / pointer_size; ++index)
        {
            const auto address = field<std::uint64_t>(classrefs, index * pointer_size);
            const auto offset = static_cast<std::uint64_t>(classrefs.data() - mapping.host_base()) +
                                index * pointer_size;
            const auto& imports = bound.class_imports();
            const auto binding = std::ranges::find_if(
                imports,
                [&](const auto& import)
                {
                    return import.image_index == image_index && import.slot_offset == offset;
                });
            if (binding == imports.end())
            {
                const auto record = std::ranges::find(classes, address, &ClassRecord::address);
                if (record == classes.end())
                {
                    return malformed(
                        "Objective-C class reference does not name a local class or bound import");
                }
                referenced_classes[index].local = &*record;
                continue;
            }
            if (binding->target != address)
            {
                return malformed("Objective-C class reference differs from its bound target");
            }
            if (!std::ranges::any_of(imported_classes,
                                     [&](const ImportedClass& imported)
                                     {
                                         return imported.provider_index ==
                                                    binding->provider_index &&
                                                imported.name == binding->class_name;
                                     }))
            {
                return reject(ErrorCode::unsupported_objc_metadata,
                              "Objective-C class reference lacks an authorized import");
            }
            auto& handle = referenced_classes[index].imported;
            handle = logic_compat_objc_get_class(binding->class_name.c_str());
            if (!handle)
            {
                return reject(ErrorCode::unsupported_objc_metadata,
                              "imported Objective-C class is not registered");
            }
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

    std::array<MaccompatSelector, max_selrefs> selectors;
    for (std::size_t index = 0; index < selref_count; ++index)
    {
        selectors[index] = logic_compat_objc_selector(names[index].data());
        if (!selectors[index])
        {
            return reject(ErrorCode::unsupported_objc_metadata,
                          "Objective-C selector table is full");
        }
    }
    ImageClasses handles{};
    for (std::size_t i = 0; i < classes.size(); ++i)
    {
        auto& record = classes[i];
        const auto parent = record.imported_parent ? record.imported_parent : handles.front();
        record.handle = logic_compat_objc_allocate(parent, record.name.data(), 0);
        handles[i] = record.handle;
        const auto install = [&](const DecodedMethod& method)
        {
            return !method.imp || logic_compat_objc_add_method(
                                      record.handle, logic_compat_objc_selector(method.name.data()),
                                      method.imp, method.encoding.data());
        };
        const auto& meta = record.class_method;
        if (!record.handle || !std::ranges::all_of(record.instance_methods, install) ||
            (meta.imp && !logic_compat_objc_add_class_method(
                             record.handle, logic_compat_objc_selector(meta.name.data()), meta.imp,
                             meta.encoding.data())))
        {
            dispose_image_classes(handles);
            return reject(ErrorCode::unsupported_objc_metadata,
                          "cannot allocate the Objective-C class or install its method");
        }
    }
    for (std::size_t index = 0; index < selref_count; ++index)
    {
        std::memcpy(selrefs.data() + index * pointer_size, &selectors[index], pointer_size);
    }
    for (std::size_t index = 0; index < classrefs.size() / pointer_size; ++index)
    {
        const auto& reference = referenced_classes[index];
        const auto handle = reference.local ? reference.local->handle : reference.imported;
        std::memcpy(classrefs.data() + index * pointer_size, &handle, pointer_size);
    }
    for (std::size_t index = 0; index < superref_count; ++index)
    {
        // The original receiver distinguishes class sends from instance sends.
        std::memcpy(superrefs.data() + index * pointer_size, &super_owners[index]->handle,
                    pointer_size);
    }
    for (const auto& record : classes)
    {
        logic_compat_objc_register(record.handle);
    }
    return handles;
}

void dispose_image_classes(const ImageClasses& classes)
{
    for (auto it = classes.rbegin(); it != classes.rend(); ++it)
    {
        logic_compat_objc_dispose_class(*it);
    }
}

} // namespace logic_compat::objc
