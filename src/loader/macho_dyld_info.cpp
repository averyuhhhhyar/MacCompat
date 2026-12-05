// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_dyld_info_internal.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <map>
#include <string_view>
#include <tuple>
#include <utility>

namespace logic_compat::macho::detail
{
namespace
{

using Bytes = std::span<const std::byte>;

constexpr std::uint32_t vm_write = 2;
constexpr std::uint32_t vm_execute = 4;
constexpr std::uint64_t pointer_size = 8;
constexpr std::size_t max_fixups = 1'048'576;
constexpr std::size_t max_symbol_length = 4096;
constexpr std::size_t max_name_bytes = 16 * 1024 * 1024;
constexpr unsigned pointer_type = 1;
constexpr unsigned weak_import_flag = 1;

bool fits(std::uint64_t extent, std::uint64_t offset, std::uint64_t size)
{
    return offset <= extent && size <= extent - offset;
}

class Cursor
{
  public:
    explicit Cursor(Bytes data) : data_(data)
    {
    }

    [[nodiscard]] bool at_end() const noexcept
    {
        return position_ == data_.size();
    }
    [[nodiscard]] std::size_t position() const noexcept
    {
        return position_;
    }
    std::uint8_t byte() noexcept
    {
        return std::to_integer<std::uint8_t>(data_[position_++]);
    }
    std::optional<std::uint64_t> uleb() noexcept
    {
        std::uint64_t value = 0;
        for (unsigned shift = 0; !at_end(); shift += 7)
        {
            const auto next = byte();
            const std::uint64_t payload = next & 0x7f;
            if (shift > 63 || (shift == 63 && payload > 1))
            {
                return std::nullopt;
            }
            value |= payload << shift;
            if ((next & 0x80) == 0)
            {
                return value;
            }
        }
        return std::nullopt;
    }
    std::optional<std::int64_t> sleb() noexcept
    {
        std::uint64_t value = 0;
        for (unsigned shift = 0; !at_end() && shift < 70; shift += 7)
        {
            const auto next = byte();
            if (shift < 64)
            {
                value |= std::uint64_t{next & 0x7fU} << shift;
            }
            if ((next & 0x80) == 0)
            {
                if ((next & 0x40) != 0 && shift + 7 < 64)
                {
                    value |= ~std::uint64_t{0} << (shift + 7);
                }
                return static_cast<std::int64_t>(value);
            }
        }
        return std::nullopt;
    }
    std::optional<std::string_view> symbol() noexcept
    {
        const auto tail = data_.subspan(position_);
        const auto window = tail.first(std::min(tail.size(), max_symbol_length + 1));
        const auto terminator = std::ranges::find(window, std::byte{0});
        if (terminator == window.end() || terminator == window.begin())
        {
            return std::nullopt;
        }
        const auto length = static_cast<std::size_t>(terminator - window.begin());
        position_ += length + 1;
        return std::string_view(reinterpret_cast<const char*>(tail.data()), length);
    }

  private:
    Bytes data_;
    std::size_t position_ = 0;
};

class Decoder
{
  public:
    Decoder(Bytes slice, const Inspection& image) : slice_(slice), image_(image)
    {
    }

    std::expected<ChainedFixups, ParseError> run();

  private:
    using Failure = std::unexpected<ParseError>;
    using Status = std::expected<void, ParseError>;

    struct BindState
    {
        bool has_segment = false;
        std::size_t segment = 0;
        std::uint64_t offset = 0;
        std::optional<std::int32_t> ordinal;
        std::optional<std::string> symbol;
        bool weak = false;
        std::int64_t addend = 0;
        unsigned type = 0;
        std::optional<std::uint32_t> import_index;
    };

    [[nodiscard]] Failure fail(ErrorCode code, std::uint64_t offset, std::string message) const
    {
        return std::unexpected(ParseError{code, image_.slice_offset + offset, std::move(message)});
    }
    Status prepare_layout();
    std::expected<Bytes, ParseError> table(const LinkEditData& data, const char* name) const;
    std::expected<std::uint64_t, ParseError> location(bool has_segment, std::size_t segment,
                                                      std::uint64_t offset,
                                                      std::uint64_t opcode_offset) const;
    Status add_rebase(bool has_segment, std::size_t segment, std::uint64_t offset,
                      std::uint64_t opcode_offset);
    Status add_bind(BindState& state, std::uint64_t opcode_offset);
    Status decode_rebases(const LinkEditData& data);
    Status decode_binds(const LinkEditData& data, bool lazy);
    Status reconcile();

    Bytes slice_;
    const Inspection& image_;
    std::vector<const Segment*> segments_;
    const Segment* linkedit_ = nullptr;
    std::uint64_t guest_base_ = 0;
    std::size_t dependency_count_ = 0;
    std::size_t name_bytes_ = 0;
    std::map<std::tuple<std::string, std::int32_t, bool, std::int64_t>, std::uint32_t> imports_;
    ChainedFixups fixups_;
};

Decoder::Status Decoder::prepare_layout()
{
    for (const auto& segment : image_.segments)
    {
        if (segment.name == "__LINKEDIT")
        {
            linkedit_ = &segment;
        }
        if (segment.virtual_size != 0 && segment.name != "__PAGEZERO")
        {
            segments_.push_back(&segment);
        }
    }
    std::ranges::sort(segments_, {}, &Segment::virtual_address);
    if (segments_.empty() || segments_.front()->name != "__TEXT" ||
        segments_.front()->file_offset != 0 || !linkedit_)
    {
        return fail(ErrorCode::unsupported_fixups, 0,
                    "dyld-info fixups require __TEXT at image base and a __LINKEDIT segment");
    }
    guest_base_ = segments_.front()->virtual_address;
    std::uint64_t previous_end = guest_base_;
    for (const auto* segment : segments_)
    {
        if (segment->virtual_address < previous_end ||
            segment->virtual_size >
                std::numeric_limits<std::uint64_t>::max() - segment->virtual_address)
        {
            return fail(ErrorCode::malformed, 0,
                        "dyld-info fixups have overlapping or overflowing segment ranges");
        }
        previous_end = segment->virtual_address + segment->virtual_size;
    }
    dependency_count_ =
        static_cast<std::size_t>(std::ranges::count_if(image_.dynamic_libraries,
                                                       [](const DynamicLibrary& library)
                                                       {
                                                           return library.kind != "id";
                                                       }));
    return {};
}

std::expected<Bytes, ParseError> Decoder::table(const LinkEditData& data, const char* name) const
{
    if (data.size == 0)
    {
        return Bytes{};
    }
    if (data.file_offset < linkedit_->file_offset ||
        !fits(linkedit_->file_size, data.file_offset - linkedit_->file_offset, data.size) ||
        !fits(slice_.size(), data.file_offset, data.size))
    {
        return fail(ErrorCode::malformed, data.file_offset,
                    std::string("dyld-info ") + name + " table lies outside __LINKEDIT");
    }
    return slice_.subspan(data.file_offset, data.size);
}

std::expected<std::uint64_t, ParseError> Decoder::location(bool has_segment, std::size_t segment,
                                                           std::uint64_t offset,
                                                           std::uint64_t opcode_offset) const
{
    if (!has_segment)
    {
        return fail(ErrorCode::malformed, opcode_offset,
                    "dyld-info fixup precedes its segment and offset");
    }
    if (segment >= image_.segments.size())
    {
        return fail(ErrorCode::malformed, opcode_offset,
                    "dyld-info segment index exceeds load commands");
    }
    const auto& target = image_.segments[segment];
    if ((target.initial_protection & vm_write) == 0 ||
        (target.initial_protection & vm_execute) != 0 || target.virtual_address < guest_base_)
    {
        return fail(ErrorCode::malformed, opcode_offset,
                    "dyld-info pointer fixup is outside writable data");
    }
    if (!fits(target.file_size, offset, pointer_size) ||
        !fits(target.virtual_size, offset, pointer_size) ||
        !fits(slice_.size(), target.file_offset, target.file_size))
    {
        return fail(ErrorCode::malformed, opcode_offset,
                    "dyld-info fixup leaves the file-backed segment");
    }
    if (fixups_.rebases.size() + fixups_.binds.size() == max_fixups)
    {
        return fail(ErrorCode::unsupported_fixups, opcode_offset,
                    "dyld-info fixup count exceeds limit");
    }
    return target.virtual_address - guest_base_ + offset;
}

Decoder::Status Decoder::add_rebase(bool has_segment, std::size_t segment, std::uint64_t offset,
                                    std::uint64_t opcode_offset)
{
    const auto where = location(has_segment, segment, offset, opcode_offset);
    if (!where)
    {
        return std::unexpected(where.error());
    }
    const auto file_location = image_.segments[segment].file_offset + offset;
    std::uint64_t raw = 0;
    for (std::size_t index = 0; index < pointer_size; ++index)
    {
        raw |= std::to_integer<std::uint64_t>(slice_[file_location + index]) << (8 * index);
    }
    const auto upper = std::ranges::upper_bound(segments_, raw, {}, &Segment::virtual_address);
    if (upper == segments_.begin() ||
        raw - (*std::prev(upper))->virtual_address >= (*std::prev(upper))->virtual_size)
    {
        return fail(ErrorCode::unsupported_fixups, file_location, "rebase target outside segments");
    }
    fixups_.rebases.push_back({*where, raw - guest_base_});
    return {};
}

Decoder::Status Decoder::add_bind(BindState& state, std::uint64_t opcode_offset)
{
    const auto where = location(state.has_segment, state.segment, state.offset, opcode_offset);
    if (!where)
    {
        return std::unexpected(where.error());
    }
    if (!state.symbol || !state.ordinal)
    {
        return fail(ErrorCode::malformed, opcode_offset,
                    "dyld-info bind precedes its symbol or library ordinal");
    }
    if (state.type != pointer_type)
    {
        return fail(ErrorCode::unsupported_fixups, opcode_offset,
                    "only pointer binds are supported");
    }
    if (!state.import_index)
    {
        const auto next = static_cast<std::uint32_t>(fixups_.imports.size());
        const auto [entry, inserted] = imports_.try_emplace(
            std::tuple(*state.symbol, *state.ordinal, state.weak, state.addend), next);
        if (inserted)
        {
            if (state.symbol->size() > max_name_bytes - name_bytes_)
            {
                return fail(ErrorCode::unsupported_fixups, opcode_offset,
                            "decoded dyld-info import names exceed size limit");
            }
            name_bytes_ += state.symbol->size();
            fixups_.imports.push_back({*state.symbol, *state.ordinal, state.weak, state.addend});
        }
        state.import_index = entry->second;
    }
    fixups_.binds.push_back({*where, *state.import_index, 0});
    return {};
}

Decoder::Status Decoder::decode_rebases(const LinkEditData& data)
{
    const auto bytes = table(data, "rebase");
    if (!bytes)
    {
        return std::unexpected(bytes.error());
    }
    Cursor cursor(*bytes);
    bool has_segment = false;
    std::size_t segment = 0;
    std::uint64_t offset = 0;
    unsigned type = 0;
    while (!cursor.at_end())
    {
        const auto opcode_offset = data.file_offset + cursor.position();
        const auto malformed = [&](const char* message)
        {
            return fail(ErrorCode::malformed, opcode_offset, message);
        };
        const auto encoded = cursor.byte();
        const unsigned immediate = encoded & 0x0f;
        const auto rebase = [&](std::uint64_t count, std::uint64_t skip) -> Status
        {
            if (type != pointer_type)
            {
                return fail(ErrorCode::unsupported_fixups, opcode_offset,
                            "only pointer rebases are supported");
            }
            for (std::uint64_t index = 0; index < count; ++index)
            {
                if (auto added = add_rebase(has_segment, segment, offset, opcode_offset); !added)
                {
                    return added;
                }
                offset += skip + pointer_size;
            }
            return {};
        };
        std::optional<std::uint64_t> first = 0;
        std::optional<std::uint64_t> second = 0;
        Status status;
        switch (encoded & 0xf0)
        {
        case 0x00:
            return {};
        case 0x10:
            type = immediate;
            break;
        case 0x20:
            first = cursor.uleb();
            has_segment = true;
            segment = immediate;
            offset = first.value_or(0);
            break;
        case 0x30:
            first = cursor.uleb();
            offset += first.value_or(0);
            break;
        case 0x40:
            offset += immediate * pointer_size;
            break;
        case 0x50:
            status = rebase(immediate, 0);
            break;
        case 0x60:
            first = cursor.uleb();
            if (first)
            {
                status = rebase(*first, 0);
            }
            break;
        case 0x70:
            first = cursor.uleb();
            if (first)
            {
                status = rebase(1, *first);
            }
            break;
        case 0x80:
            first = cursor.uleb();
            second = first ? cursor.uleb() : std::nullopt;
            if (second)
            {
                status = rebase(*first, *second);
            }
            break;
        default:
            return malformed("unknown dyld-info rebase opcode");
        }
        if (!first || !second)
        {
            return malformed("truncated or oversized dyld-info rebase operand");
        }
        if (!status)
        {
            return status;
        }
    }
    return {};
}

Decoder::Status Decoder::decode_binds(const LinkEditData& data, bool lazy)
{
    const auto bytes = table(data, lazy ? "lazy bind" : "bind");
    if (!bytes)
    {
        return std::unexpected(bytes.error());
    }
    Cursor cursor(*bytes);
    BindState state;
    if (lazy)
    {
        state.type = pointer_type;
    }
    while (!cursor.at_end())
    {
        const auto opcode_offset = data.file_offset + cursor.position();
        const auto malformed = [&](const char* message)
        {
            return fail(ErrorCode::malformed, opcode_offset, message);
        };
        const auto encoded = cursor.byte();
        const unsigned immediate = encoded & 0x0f;
        const unsigned opcode = encoded & 0xf0;
        if (lazy && (opcode == 0x50 || opcode >= 0x80) && opcode != 0x90)
        {
            return malformed("opcode is not valid in the lazy bind table");
        }
        const auto set_ordinal = [&](std::int64_t ordinal) -> Status
        {
            if (ordinal < -3 ||
                (ordinal > 0 && static_cast<std::uint64_t>(ordinal) > dependency_count_))
            {
                return malformed("dyld-info library ordinal is outside dependency list");
            }
            state.ordinal = static_cast<std::int32_t>(ordinal);
            state.import_index.reset();
            return {};
        };
        const auto bind = [&](std::uint64_t count, std::uint64_t skip) -> Status
        {
            for (std::uint64_t index = 0; index < count; ++index)
            {
                if (auto added = add_bind(state, opcode_offset); !added)
                {
                    return added;
                }
                state.offset += skip + pointer_size;
            }
            return {};
        };
        std::optional<std::uint64_t> first = 0;
        std::optional<std::uint64_t> second = 0;
        Status status;
        switch (opcode)
        {
        case 0x00:
            if (!lazy)
            {
                return {};
            }
            break;
        case 0x10:
            status = set_ordinal(immediate);
            break;
        case 0x20:
            first = cursor.uleb();
            if (first)
            {
                constexpr std::uint64_t limit = std::numeric_limits<std::int32_t>::max();
                status = set_ordinal(static_cast<std::int64_t>(std::min(*first, limit)));
            }
            break;
        case 0x30:
            status = set_ordinal(immediate == 0 ? 0 : static_cast<std::int64_t>(immediate) - 16);
            break;
        case 0x40:
        {
            if ((immediate & ~weak_import_flag) != 0)
            {
                return fail(ErrorCode::unsupported_fixups, opcode_offset,
                            "unsupported dyld-info symbol flags");
            }
            const auto name = cursor.symbol();
            if (!name)
            {
                return malformed("dyld-info symbol is empty, unterminated or exceeds length limit");
            }
            state.symbol = std::string(*name);
            state.weak = (immediate & weak_import_flag) != 0;
            state.import_index.reset();
            break;
        }
        case 0x50:
            state.type = immediate;
            break;
        case 0x60:
        {
            const auto addend = cursor.sleb();
            if (!addend)
            {
                return malformed("truncated or oversized dyld-info addend");
            }
            state.addend = *addend;
            state.import_index.reset();
            break;
        }
        case 0x70:
            first = cursor.uleb();
            state.has_segment = true;
            state.segment = immediate;
            state.offset = first.value_or(0);
            break;
        case 0x80:
            first = cursor.uleb();
            state.offset += first.value_or(0);
            break;
        case 0x90:
            status = bind(1, 0);
            break;
        case 0xa0:
            first = cursor.uleb();
            if (first)
            {
                status = bind(1, *first);
            }
            break;
        case 0xb0:
            status = bind(1, immediate * pointer_size);
            break;
        case 0xc0:
            first = cursor.uleb();
            second = first ? cursor.uleb() : std::nullopt;
            if (second)
            {
                status = bind(*first, *second);
            }
            break;
        default:
            return fail(ErrorCode::unsupported_fixups, opcode_offset,
                        "unsupported dyld-info bind opcode");
        }
        if (!first || !second)
        {
            return malformed("truncated or oversized dyld-info bind operand");
        }
        if (!status)
        {
            return status;
        }
    }
    return {};
}

Decoder::Status Decoder::reconcile()
{
    std::ranges::sort(fixups_.rebases, {}, &ChainedRebase::location);
    std::ranges::sort(fixups_.binds, {}, &ChainedBind::location);
    const auto overlapping = [](const auto& fixups)
    {
        return std::ranges::adjacent_find(fixups,
                                          [](const auto& first, const auto& second)
                                          {
                                              return second.location - first.location <
                                                     pointer_size;
                                          }) != fixups.end();
    };
    if (overlapping(fixups_.rebases) || overlapping(fixups_.binds))
    {
        return fail(ErrorCode::malformed, 0, "duplicate or overlapping dyld-info fixups");
    }
    std::vector<ChainedRebase> rebases;
    rebases.reserve(fixups_.rebases.size());
    auto bind = fixups_.binds.begin();
    for (const auto& rebase : fixups_.rebases)
    {
        while (bind != fixups_.binds.end() && bind->location + pointer_size <= rebase.location)
        {
            ++bind;
        }
        if (bind == fixups_.binds.end() || rebase.location + pointer_size <= bind->location)
        {
            rebases.push_back(rebase);
        }
        else if (bind->location != rebase.location)
        {
            return fail(ErrorCode::malformed, 0, "dyld-info bind partially overlaps a rebase");
        }
    }
    fixups_.rebases = std::move(rebases);
    return {};
}

std::expected<ChainedFixups, ParseError> Decoder::run()
{
    const auto& info = *image_.dyld_info;
    if (auto layout = prepare_layout(); !layout)
    {
        return std::unexpected(std::move(layout.error()));
    }
    if (info.weak_bind.size != 0)
    {
        return fail(ErrorCode::unsupported_fixups, info.weak_bind.file_offset,
                    "weak-definition coalescing (dyld-info weak binds) is unsupported");
    }
    auto status = decode_rebases(info.rebase);
    status = status ? decode_binds(info.bind, false) : status;
    status = status ? decode_binds(info.lazy_bind, true) : status;
    status = status ? reconcile() : status;
    if (!status)
    {
        return std::unexpected(std::move(status.error()));
    }
    return std::move(fixups_);
}

} // namespace

std::expected<ChainedFixups, ParseError> decode_dyld_info(std::span<const std::byte> slice,
                                                          const Inspection& image)
{
    if (!image.dyld_info)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_fixups, image.slice_offset,
                                          "image has no dyld-info fixups"});
    }
    return Decoder(slice, image).run();
}

} // namespace logic_compat::macho::detail
