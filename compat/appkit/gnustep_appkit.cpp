// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/gnustep_appkit.hpp>

#include "gnustep/gnustep_support.h"

#include <logic_compat/appkit/nib_archive.hpp>
#include <logic_compat/logging.hpp>
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/platform/x11_input_idle.hpp>
#include <logic_compat/runtime/bundle.hpp>

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>

namespace logic_compat::appkit
{
namespace
{

using Object = ::id;

std::filesystem::path executable_path;

using objc::gnu::message;

static_assert(static_cast<int>(NibValue::Type::int8) == LogicCompatNibInt8 &&
              static_cast<int>(NibValue::Type::boolean_true) == LogicCompatNibTrue &&
              static_cast<int>(NibValue::Type::data) == LogicCompatNibData &&
              static_cast<int>(NibValue::Type::object) == LogicCompatNibObjectReference);

// A parsed archive in the plain C shape the Objective-C nib coder reads. The
// tables point into the archive, which owns a copy of the file.
struct ParsedNib
{
    NibArchive archive;
    std::vector<LogicCompatNibText> fallbacks;
    std::vector<LogicCompatNibValue> values;
    std::vector<LogicCompatNibObject> objects;
};

LogicCompatNibText text(std::string_view source)
{
    return {source.data(), source.size()};
}

bool parse_nib(const void* bytes, std::size_t size, LogicCompatNibArchive* result, char* error,
               std::size_t error_size) noexcept
try
{
    const auto* const first = static_cast<const std::byte*>(bytes);
    auto archive = parse_nib_archive({first, first + size});
    if (!archive)
    {
        std::snprintf(error, error_size, "%s", archive.error().c_str());
        return false;
    }
    auto parsed = std::make_unique<ParsedNib>(std::move(*archive));
    const auto values = parsed->archive.values();
    const auto fallbacks = parsed->archive.fallback_class_names();
    parsed->values.reserve(values.size());
    for (const auto& value : values)
    {
        parsed->values.push_back({text(value.key), std::to_underlying(value.type), value.integer,
                                  value.real, value.data.data(), value.data.size()});
    }
    parsed->fallbacks.reserve(fallbacks.size());
    for (const auto name : fallbacks)
    {
        parsed->fallbacks.push_back(text(name));
    }
    parsed->objects.reserve(parsed->archive.objects().size());
    for (const auto& object : parsed->archive.objects())
    {
        const auto* object_values =
            object.values.empty() ? nullptr
                                  : parsed->values.data() + (object.values.data() - values.data());
        const auto names = object.fallback_class_names;
        const auto* object_fallbacks =
            names.empty() ? nullptr : parsed->fallbacks.data() + (names.data() - fallbacks.data());
        parsed->objects.push_back({text(object.class_name), object_fallbacks, names.size(),
                                   object_values, object.values.size()});
    }
    result->objects = parsed->objects.data();
    result->object_count = parsed->objects.size();
    result->storage = parsed.release();
    return true;
}
catch (const std::bad_alloc&)
{
    std::snprintf(error, error_size, "could not allocate NIBArchive tables");
    return false;
}

void release_nib(LogicCompatNibArchive* archive)
{
    delete static_cast<ParsedNib*>(archive->storage);
    *archive = {};
}

// The main nib is looked up where ibtool and Xcode place it. GNUstep reads
// every nib format, including NIBArchive through the parser installed above.
bool load_main_nib(const BundleInfo& info, Object owner)
{
    const auto resources = info.bundle_path / "Contents" / "Resources";
    const auto file = *info.main_nib + ".nib";
    for (const auto& directory : {resources, resources / "Base.lproj", resources / "en.lproj"})
    {
        const auto path = directory / file;
        std::error_code status;
        if (!std::filesystem::exists(path, status))
        {
            continue;
        }
        if (!logic_compat_appkit_load_nib(path.c_str(), owner))
        {
            log_error("nib {}: could not be loaded", path.string());
            return false;
        }
        log_info("nib {}: loaded", *info.main_nib);
        return true;
    }
    log_error("nib {}: not found in the bundle", file);
    return false;
}

} // namespace

void prepare()
{
    platform::prepare_x11_input_idle();
    logic_compat_appkit_prepare();
    logic_compat_appkit_set_nib_parser(&parse_nib, &release_nib);
}

// NSApplicationMain: the principal class's shared application, the main nib,
// then the event loop. Returns when the application stops.
int application_main(int, const char**)
{
    const auto info = bundle_info(executable_path);
    if (!info)
    {
        log_error("NSApplicationMain: bundle metadata: {}", info.error());
        return EXIT_FAILURE;
    }
    const char* const principal = *info ? (*info)->principal_class.c_str() : "NSApplication";
    const auto base = objc::gnu::lookup_class("NSApplication");
    const auto cls = objc::gnu::lookup_class(principal);
    auto ancestor = cls;
    while (ancestor && ancestor != base)
    {
        ancestor = class_getSuperclass(ancestor);
    }
    if (!base || !ancestor)
    {
        log_error("NSApplicationMain: {} is not an NSApplication class", principal);
        return EXIT_FAILURE;
    }
    const Object app = message<Object>(objc::gnu::as_object(cls), "sharedApplication");
    if (*info && (*info)->main_nib && !load_main_nib(**info, app))
    {
        return EXIT_FAILURE;
    }
    if (*info && (*info)->main_storyboard)
    {
        const auto& storyboard = *(*info)->main_storyboard;
        if (!logic_compat_appkit_load_storyboard((*info)->bundle_path.c_str(), storyboard.c_str(),
                                                 app))
        {
            log_error("NSApplicationMain: could not load compiled storyboard {}", storyboard);
            return EXIT_FAILURE;
        }
        log_info("storyboard {}: loaded", storyboard);
    }
    message<void>(app, "run");
    return EXIT_SUCCESS;
}

void set_application_executable(const std::filesystem::path& executable)
{
    executable_path = executable;
    // Only canonical .app/Contents/MacOS executables have a registered icon bundle.
    const auto contents = bundle_contents(executable);
    logic_compat_appkit_set_icon_bundle(contents ? contents->parent_path().c_str() : nullptr);
}

double seconds_since_last_input(std::int32_t state, std::uint32_t event) noexcept
{
    constexpr std::int32_t hid_system_state = 1;
    constexpr std::uint32_t any_input_event = 0xFFFFFFFFU;
    if (state != hid_system_state || event != any_input_event)
    {
        return 0;
    }
    return platform::x11_input_idle_seconds();
}

} // namespace logic_compat::appkit
