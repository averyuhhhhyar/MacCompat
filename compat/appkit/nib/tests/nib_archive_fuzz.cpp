// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/nib_archive.hpp>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const auto* const first = reinterpret_cast<const std::byte*>(data);
    const auto archive = logic_compat::appkit::parse_nib_archive({first, first + size});
    if (archive)
    {
        // Touch every view the parser handed out.
        std::size_t total = 0;
        for (const auto& object : archive->objects())
        {
            total += object.class_name.size();
            for (const auto& value : object.values)
            {
                total += value.key.size() + value.data.size();
            }
        }
        static_cast<void>(total);
    }
    return 0;
}
