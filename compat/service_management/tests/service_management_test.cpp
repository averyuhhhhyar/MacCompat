// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/service_management/image.hpp>

#include <algorithm>

#include <gtest/gtest.h>

namespace
{

TEST(ServiceManagementImage, ReportsUnavailableJobService)
{
    using logic_compat::macho::HostSymbol;
    using logic_compat::objc::gnu::message;
    const auto image = logic_compat::service_management::image();
    const auto symbol = std::ranges::find(image.symbols, "_SMJobSubmit", &HostSymbol::name);
    ASSERT_NE(symbol, image.symbols.end());
    ASSERT_NE(symbol->address, 0U);
    using Submit = unsigned char (*)(const void*, const void*, const void*, const void**);
    const auto submit = reinterpret_cast<Submit>(symbol->address);
    const void* error = nullptr;
    EXPECT_EQ(submit(nullptr, nullptr, nullptr, &error), 0);
    ASSERT_NE(error, nullptr);
    const auto object = static_cast<id>(const_cast<void*>(error));
    EXPECT_EQ(message<long>(object, "code"), 7);
    objc_release(object);
}

} // namespace
