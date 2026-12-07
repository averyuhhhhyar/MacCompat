// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/image_notifications.hpp>

#include <logic_compat/macho/binding.hpp>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace logic_compat::objc::darwin
{
namespace
{
struct Notifications
{
    explicit Notifications(const macho::BoundGraph& bound)
        : graph(&bound), published(bound.graph().images.size())
    {
        headers.reserve(published.size());
    }

    // Serializes replay with later delivery on the calling thread. A nested registration
    // can replay the current header without taking the adapter or export lookup locks.
    std::recursive_mutex delivery;
    const macho::BoundGraph* graph;
    std::vector<bool> published;
    std::vector<const std::byte*> headers;
    std::vector<LoadImageFunction> functions;
};

std::atomic<std::shared_ptr<Notifications>> active;

bool objc_remembers(const macho::BoundGraph& graph, std::size_t index, const std::byte* header)
{
    // objc4's non-cache header list searches three named segments, whereas dyld
    // also tells existing observers about imageinfo in other __DATA* segments.
    for (const auto segment : {"__DATA", "__DATA_CONST", "__DATA_DIRTY"})
    {
        if (graph.section_data(header, segment, "__objc_imageinfo"))
        {
            return true;
        }
    }
    return std::ranges::contains(graph.inspections()[index].segments, "__OBJC",
                                 &macho::Segment::name);
}
} // namespace

ImageNotificationScope::ImageNotificationScope(const macho::BoundGraph& graph)
{
    std::shared_ptr<Notifications> empty;
    if (!active.compare_exchange_strong(empty, std::make_shared<Notifications>(graph)))
    {
        throw std::logic_error("another image notification scope is active");
    }
}

ImageNotificationScope::~ImageNotificationScope()
{
    const auto state = active.load();
    const std::scoped_lock lock(state->delivery);
    state->graph = nullptr; // Reject callers that acquired this state just before teardown.
    active.store(nullptr);
}

void add_load_image_function(LoadImageFunction function) noexcept
{
    const auto state = active.load();
    if (!state || !function)
    {
        return;
    }
    const std::scoped_lock lock(state->delivery);
    if (state->graph)
    {
        for (std::size_t i = 0; i < state->headers.size(); ++i)
        {
            function(state->headers[i]);
        }
        state->functions.push_back(function);
    }
}

bool receives_image_notifications(const macho::Inspection& inspection)
{
    for (const auto& segment : inspection.segments)
    {
        if (segment.name.starts_with("__DATA") &&
            std::ranges::contains(segment.sections, "__objc_imageinfo", &macho::Section::name))
        {
            return true;
        }
    }
    return false;
}

void notify_image_commit(const macho::BoundGraph& graph, std::size_t index)
{
    const auto state = active.load();
    if (!state)
    {
        return;
    }
    const std::scoped_lock lock(state->delivery);
    if (state->graph != &graph || state->published.at(index))
    {
        return;
    }
    const auto* header = graph.image_header(index);
    state->published[index] = true;
    if (objc_remembers(graph, index, header))
    {
        state->headers.push_back(header);
    }
    // A registration inside a callback replays the current remembered header itself.
    const auto count = state->functions.size();
    for (std::size_t i = 0; i < count; ++i)
    {
        state->functions[i](header);
    }
}
} // namespace logic_compat::objc::darwin
