// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/gnu/foundation_objects.hpp>
#include <logic_compat/service_management/image.hpp>

#include <array>

namespace logic_compat::service_management
{
namespace
{

using objc::gnu::retained_error;
using objc::gnu::retained_string;

unsigned char job_service_unavailable(const void** error)
{
    if (error)
    {
        constexpr long service_unavailable = 7; // kSMErrorServiceUnavailable
        static const ::id domain = retained_string("CFErrorDomainLaunchd");
        *error = retained_error(domain, service_unavailable);
    }
    return 0;
}

unsigned char submit_job(const void*, const void*, const void*, const void** error)
{
    return job_service_unavailable(error);
}

unsigned char remove_job(const void*, const void*, const void*, unsigned char, const void** error)
{
    return job_service_unavailable(error);
}

} // namespace

auto image() -> macho::HostImage
{
    static const ::id system = retained_string("kSMDomainSystemLaunchd");
    static const ::id user = retained_string("kSMDomainUserLaunchd");
    static const std::array exports{
        macho::host_function("_SMJobSubmit", &submit_job),
        macho::host_function("_SMJobRemove", &remove_job),
        macho::HostSymbol{"_kSMDomainSystemLaunchd", reinterpret_cast<std::uintptr_t>(&system),
                          sizeof(system)},
        macho::HostSymbol{"_kSMDomainUserLaunchd", reinterpret_cast<std::uintptr_t>(&user),
                          sizeof(user)},
    };
    return {"/System/Library/Frameworks/ServiceManagement.framework/Versions/A/ServiceManagement",
            exports};
}

} // namespace logic_compat::service_management
