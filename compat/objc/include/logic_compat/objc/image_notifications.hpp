// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>

namespace logic_compat::macho
{
class BoundGraph;
struct Inspection;
} // namespace logic_compat::macho

namespace logic_compat::objc::darwin
{
// Nested inside the exclusive guest launch and outside guest worker/pool teardown.
class ImageNotificationScope
{
  public:
    explicit ImageNotificationScope(const macho::BoundGraph& graph);
    ~ImageNotificationScope();
    ImageNotificationScope(const ImageNotificationScope&) = delete;
    ImageNotificationScope& operator=(const ImageNotificationScope&) = delete;
};

using LoadImageFunction = void (*)(const std::byte* header);
void add_load_image_function(LoadImageFunction function) noexcept;

[[nodiscard]] bool receives_image_notifications(const macho::Inspection& inspection);
// Requires an eligible, successfully committed image with a validated mapped header.
void notify_image_commit(const macho::BoundGraph& graph, std::size_t index);
} // namespace logic_compat::objc::darwin
