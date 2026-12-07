// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/exception_frames.hpp>

#include "../darwin/exception_table.hpp"
#include "exception_internal.hpp"
#include <logic_compat/byte_range.hpp>
#include <logic_compat/decode_integer.hpp>
#include <logic_compat/macho/compact_unwind.hpp>
#include <logic_compat/objc/darwin.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <typeinfo>

namespace logic_compat::objc::darwin
{
namespace
{
extern "C" void __register_frame(const void*);
extern "C" void __deregister_frame(const void*);
using Bytes = std::span<const std::byte>;

// The three Intel descriptor words are the RTTI address point, name and class.
// Only our own descriptor is admitted to the host personality's type table.
class ExceptionType final : public std::type_info
{
  public:
    ExceptionType() : std::type_info("NSException"), cls_(gnu::lookup_class("NSException"))
    {
    }

    bool __do_catch(const std::type_info* thrown, void** adjusted, unsigned) const override
    {
        const auto object = object_from_guest_throw(thrown, *adjusted);
        for (auto cls = object_getClass(object); cls; cls = class_getSuperclass(cls))
        {
            if (cls == cls_)
            {
                *adjusted = object;
                return true;
            }
        }
        return false;
    }

  private:
    ::Class cls_;
};
static_assert(sizeof(ExceptionType) == 3 * sizeof(uptr));

u32 word(Bytes bytes, usize offset)
{
    return decode_integer<u32>(bytes.subspan(offset).first<4>(), std::endian::little);
}

template <typename T> void append(std::vector<u8>& bytes, T value)
{
    const auto encoded = std::bit_cast<std::array<u8, sizeof(T)>>(value);
    bytes.insert(bytes.end(), encoded.begin(), encoded.end());
}

void finish_entry(std::vector<u8>& bytes, usize start)
{
    while (bytes.size() % 8)
    {
        bytes.push_back(0); // DW_CFA_nop
    }
    const u32 size = bytes.size() - start - 4;
    std::memcpy(bytes.data() + start, &size, sizeof(size));
}

void append_cie(std::vector<u8>& bytes)
{
    // zPLR: absolute personality, LSDA and code pointers; CFA = RBP + 16,
    // saved RIP = CFA - 8 and saved RBP = CFA - 16 (synchronous call sites).
    bytes = {0, 0, 0, 0, 0, 0, 0, 0, 1, 'z', 'P', 'L', 'R', 0, 1, 0x78, 16, 11, 0};
    append(bytes, reinterpret_cast<uptr>(&catchall_personality));
    bytes.insert(bytes.end(), {0, 0, 0x0c, 6, 16, 0x90, 1, 0x86, 2});
    finish_entry(bytes, 0);
}

bool append_fde(std::vector<u8>& bytes, uptr code, u32 code_size, u32 encoding, uptr lsda)
{
    constexpr std::array<u8, 6> dwarf_register{0, 3, 12, 13, 14, 15};
    const unsigned slots = (encoding >> 16) & 255;
    const auto start = bytes.size();
    append(bytes, u32{0});
    append(bytes, static_cast<u32>(start + 4)); // backward CIE pointer
    append(bytes, code);
    append(bytes, uptr{code_size});
    bytes.push_back(sizeof(uptr));
    append(bytes, lsda);
    unsigned seen = 0;
    for (unsigned i = 0; i < 5; ++i)
    {
        const unsigned reg = (encoding >> (3 * i)) & 7;
        if (!reg)
        {
            continue;
        }
        if (reg >= dwarf_register.size() || i >= slots || (seen & (1U << reg)))
        {
            bytes.resize(start);
            return false;
        }
        seen |= 1U << reg;
        bytes.push_back(0x80 | dwarf_register[reg]); // DW_CFA_offset, unit -8
        const auto offset = slots - i + 2;
        if (offset >= 128)
        {
            bytes.push_back(128 | (offset & 127));
        }
        bytes.push_back(offset >= 128 ? offset >> 7 : offset);
    }
    finish_entry(bytes, start);
    return true;
}

const macho::Section* section(const macho::Segment& text, std::string_view name)
{
    const auto it = std::ranges::find(text.sections, name, &macho::Section::name);
    if (it == text.sections.end() || it->segment_name != text.name || !it->has_file_contents ||
        it->address < text.virtual_address ||
        it->address - text.virtual_address != it->file_offset ||
        !byte_range_fits(text.file_size, it->file_offset, it->size))
    {
        return nullptr;
    }
    return &*it;
}

bool slot_contains(const macho::MappedImage& mapping, const macho::Inspection& image, u64 address,
                   uptr expected)
{
    if (address < mapping.guest_base() ||
        !byte_range_fits(mapping.size(), address - mapping.guest_base(), sizeof(uptr)))
    {
        return false;
    }
    for (const auto& segment : image.segments)
    {
        if ((segment.initial_protection & 1) && address >= segment.virtual_address &&
            byte_range_fits(segment.file_size, address - segment.virtual_address, sizeof(uptr)))
        {
            uptr slot;
            std::memcpy(&slot, mapping.host_base() + (address - mapping.guest_base()),
                        sizeof(slot));
            return slot == expected;
        }
    }
    return false;
}

// Only LSDA-bearing compact functions can be catch or cleanup frames. Use
// their descriptor PCs as keys to the loader's checked compact record lookup.
Bytes lsda_descriptors(Bytes unwind)
{
    if (unwind.size() < 28 || word(unwind, 0) != 1)
    {
        return {};
    }
    const usize directory = word(unwind, 20);
    const usize count = word(unwind, 24);
    if (count < 2 || !byte_range_fits(unwind.size(), directory, count * 12))
    {
        return {};
    }
    const usize first = word(unwind, directory + 8);
    const usize end = word(unwind, directory + (count - 1) * 12 + 8);
    if (end < first || end > unwind.size() || (end - first) % 8)
    {
        return {};
    }
    return unwind.subspan(first, end - first);
}

struct ImageTables
{
    const macho::Inspection& image;
    const macho::MappedImage& mapping;
    const macho::Segment& text;
    const macho::Section& code;
    const macho::Section& exceptions;
    const std::byte* header;

    struct Table
    {
        Bytes bytes;
        uptr type = 0;

        usize storage_size() const
        {
            return type ? ((bytes.size() + 7) & ~usize{7}) + sizeof(uptr) : bytes.size();
        }

        void copy_to(std::vector<u8>& copy) const
        {
            std::memcpy(copy.data(), bytes.data(), bytes.size());
            if (type)
            {
                // Keep the indirect pcrel sdata4 reference inside the owned copy.
                const usize slot = copy.size() - sizeof(uptr);
                const usize field = bytes.size() - sizeof(i32);
                const i32 displacement = static_cast<i32>(slot - field);
                std::memcpy(copy.data() + field, &displacement, sizeof(displacement));
                std::memcpy(copy.data() + slot, &type, sizeof(type));
            }
        }
    };

    Table supported_lsda(const macho::CompactUnwindRecord& record) const
    {
        // RBP mode, no continuation bit or reserved bit in the register list.
        if ((record.encoding & 0x8f008000U) != 0x01000000U || !record.personality_slot_offset ||
            !record.lsda_offset || *record.lsda_offset < exceptions.file_offset ||
            record.start_offset < code.file_offset)
        {
            return {};
        }
        const auto size = record.end_offset - record.start_offset;
        const usize offset = *record.lsda_offset - exceptions.file_offset;
        u64 slot;
        if (!byte_range_fits(code.size, record.start_offset - code.file_offset, size) ||
            offset >= exceptions.size ||
            add_overflows(text.virtual_address, *record.personality_slot_offset, slot) ||
            !slot_contains(mapping, image, slot, reinterpret_cast<uptr>(&catchall_personality)))
        {
            return {};
        }
        const Bytes table(header + *record.lsda_offset,
                          std::min<usize>(65536, exceptions.size - offset));
        const auto length = detail::single_type_table_size(table, size);
        if (!length)
        {
            return {};
        }
        const auto bytes = table.first(length);
        if (bytes[1] == std::byte{0xff})
        {
            return {bytes};
        }
        const auto displacement = decode_integer<u32>(bytes.last<4>(), std::endian::little);
        if (!displacement)
        {
            return {bytes};
        }
        u64 field;
        const auto type = ns_exception_type_symbol().address;
        if (add_overflows(text.virtual_address, *record.lsda_offset + length - 4, field) ||
            __builtin_add_overflow(field, std::bit_cast<i32>(displacement), &slot) ||
            slot % alignof(uptr) || !slot_contains(mapping, image, slot, type))
        {
            return {};
        }
        return {bytes, type};
    }
};
} // namespace

macho::HostSymbol ns_exception_type_symbol()
{
    static const ExceptionType descriptor;
    return {"_OBJC_EHTYPE_$_NSException", reinterpret_cast<uptr>(&descriptor), sizeof(descriptor)};
}

ExceptionFrames::~ExceptionFrames()
{
    if (registered_)
    {
        __deregister_frame(frames_.data());
    }
}

auto ExceptionFrames::install(const macho::BoundGraph& graph)
    -> std::expected<void, macho::ParseError>
{
    // Each compact lookup validates its directory and selected page. Bound total
    // rescanning and retained metadata independently of the loader's source budget.
    usize scan_budget = 64 * 1024 * 1024;
    usize copy_budget = 4 * 1024 * 1024;
    if (!frames_.empty())
    {
        return std::unexpected(macho::ParseError{macho::ErrorCode::unsupported_unwind, 0,
                                                 "unwind tables already prepared"});
    }
    append_cie(frames_);
    for (usize index = 0; index < graph.inspections().size(); ++index)
    {
        const auto& image = graph.inspections()[index];
        const auto& mapping = graph.mappings()[index];
        const auto text = std::ranges::find(image.segments, "__TEXT", &macho::Segment::name);
        if (text == image.segments.end() || (text->initial_protection & 5) != 5 ||
            text->file_offset != 0 || text->virtual_address < mapping.guest_base() ||
            !byte_range_fits(mapping.size(), text->virtual_address - mapping.guest_base(),
                             text->file_size))
        {
            continue;
        }
        const auto* code = section(*text, "__text");
        const auto* exceptions = section(*text, "__gcc_except_tab");
        const auto* compact = section(*text, "__unwind_info");
        if (!code || !exceptions || !compact)
        {
            continue;
        }
        const auto* base = mapping.host_base() + (text->virtual_address - mapping.guest_base());
        const auto sections =
            graph.find_unwind_sections(reinterpret_cast<uptr>(base + code->file_offset));
        if (!sections)
        {
            return std::unexpected(sections.error());
        }
        if (!*sections || (*sections)->image_index != index)
        {
            continue;
        }
        const auto unwind = (*sections)->compact_unwind;
        const auto descriptors = lsda_descriptors(unwind);
        const ImageTables tables{image, mapping, *text, *code, *exceptions, base};
        u64 previous_end = 0;
        for (usize pos = 0; pos < descriptors.size(); pos += 8)
        {
            if (unwind.size() > scan_budget)
            {
                return std::unexpected(macho::ParseError{macho::ErrorCode::unsupported_unwind,
                                                         image.slice_offset + compact->file_offset,
                                                         "compact unwind registration work limit"});
            }
            scan_budget -= unwind.size();
            const u32 pc = word(descriptors, pos);
            const auto found = macho::find_compact_unwind_record(unwind, pc);
            if (!found)
            {
                auto error = found.error();
                error.offset += image.slice_offset + compact->file_offset;
                return std::unexpected(std::move(error));
            }
            if (!*found)
            {
                continue;
            }
            const auto& record = **found;
            const auto size = record.end_offset - record.start_offset;
            if (record.start_offset != pc || pc < previous_end ||
                record.lsda_offset != word(descriptors, pos + 4))
            {
                continue;
            }
            const auto table = tables.supported_lsda(record);
            if (table.bytes.empty())
            {
                continue;
            }
            const usize storage = table.storage_size();
            if (storage + 64 > copy_budget)
            {
                return std::unexpected(macho::ParseError{
                    macho::ErrorCode::unsupported_unwind, image.slice_offset + *record.lsda_offset,
                    "compact unwind registration storage limit"});
            }
            auto& copy = exception_tables_.emplace_back(storage);
            table.copy_to(copy);
            if (append_fde(frames_, reinterpret_cast<uptr>(base + pc), size, record.encoding,
                           reinterpret_cast<uptr>(copy.data())))
            {
                previous_end = record.end_offset;
                copy_budget -= storage + 64;
            }
            else
            {
                exception_tables_.pop_back();
            }
        }
    }
    if (!exception_tables_.empty())
    {
        append(frames_, u32{0});
        __register_frame(frames_.data());
        registered_ = true;
    }
    return {};
}
} // namespace logic_compat::objc::darwin
