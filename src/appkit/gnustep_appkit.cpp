// SPDX-License-Identifier: GPL-3.0-or-later
#include "gnustep_appkit.hpp"

#include "../objc/gnu/runtime_api.hpp"

#include <logic_compat/appkit/nib_archive.hpp>
#include <logic_compat/logging.hpp>
#include <logic_compat/runtime/bundle.hpp>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>

namespace logic_compat::appkit
{
namespace
{

using Object = ::id;

std::filesystem::path executable_path;

// A nib owns its top-level objects for the life of the process, including
// static destruction.
std::vector<Object>& nib_objects()
{
    static auto* const objects = new std::vector<Object>;
    return *objects;
}

using objc::gnu::message;

Object class_object(const char* name)
{
    return reinterpret_cast<Object>(objc::gnu::lookup_class(name));
}

bool responds(Object object, const char* name)
{
    return object && message<BOOL>(object, "respondsToSelector:", sel_registerName(name));
}

// Instantiates the custom objects of a compiled nib and connects their
// outlets. Interface objects (menus, windows, views) are not created; outlets
// and actions that involve one are left unconnected and counted.
class NibLoader
{
  public:
    NibLoader(const NibArchive& archive, Object owner) : objects_(archive.objects()), owner_(owner)
    {
    }

    // On failure the objects created so far are released again.
    bool load(std::string_view name)
    {
        const bool loaded = instantiate_and_connect(name);
        for (const auto& [index, created] : owned_)
        {
            if (loaded)
            {
                nib_objects().push_back(created);
            }
            else
            {
                message<void>(created, "release");
            }
        }
        return loaded;
    }

  private:
    bool instantiate_and_connect(std::string_view name)
    {
        const auto* const data = objects_.front().find("IB.objectdata");
        const auto* const root = data ? object(*data).find("NSRoot") : nullptr;
        const auto* const connections = data ? object(*data).find("NSConnections") : nullptr;
        if (!root || root->type != NibValue::Type::object)
        {
            log_error("nib {}: no NSIBObjectData root", name);
            return false;
        }
        root_ = static_cast<std::size_t>(root->integer);
        for (std::size_t index = 0; index < objects_.size(); ++index)
        {
            const auto class_name = objects_[index].class_name;
            if (class_name == "NSCustomObject" || class_name == "NSClassSwapper")
            {
                instantiate(index);
            }
            if (failed_)
            {
                return false;
            }
        }
        std::size_t connected = 0;
        std::size_t skipped = 0;
        for (const auto& element :
             connections ? object(*connections).values : std::span<const NibValue>{})
        {
            if (element.key != "UINibEncoderEmptyKey" || element.type != NibValue::Type::object)
            {
                continue;
            }
            const auto& connector = object(element);
            const auto outcome = connector.class_name == "NSNibOutletConnector"
                                     ? connect(connector)
                                     : std::optional<bool>{};
            if (outcome && !*outcome)
            {
                return false;
            }
            ++(outcome ? connected : skipped);
        }
        for (const auto& [index, created] : created_)
        {
            if (index != root_ && responds(created, "awakeFromNib"))
            {
                message<void>(created, "awakeFromNib");
            }
        }
        if (responds(owner_, "awakeFromNib"))
        {
            message<void>(owner_, "awakeFromNib");
        }
        std::map<std::string_view, std::size_t> ignored;
        for (const auto& candidate : objects_)
        {
            if (candidate.class_name.starts_with("NSMenu") ||
                candidate.class_name.starts_with("NSWindow") ||
                candidate.class_name.ends_with("View"))
            {
                ++ignored[candidate.class_name];
            }
        }
        std::string summary;
        for (const auto& [class_name, count] : ignored)
        {
            summary += " " + std::to_string(count) + " " + std::string(class_name);
        }
        log_info("nib {}: instantiated {} objects, connected {} outlets", name, created_.size(),
                 connected);
        if (skipped != 0 || !summary.empty())
        {
            log_warn("nib {}: interface objects are not implemented: skipped {} connections;"
                     " not created:{}",
                     name, skipped, summary);
        }
        return true;
    }

    [[nodiscard]] const NibObject& object(const NibValue& reference) const
    {
        return objects_[static_cast<std::size_t>(reference.integer)];
    }

    [[nodiscard]] std::optional<std::string> text(const NibObject& holder,
                                                  std::string_view key) const
    {
        const auto* const reference = holder.find(key);
        const auto* const bytes = reference && reference->type == NibValue::Type::object
                                      ? object(*reference).find("NS.bytes")
                                      : nullptr;
        if (!bytes || bytes->type != NibValue::Type::data)
        {
            return std::nullopt;
        }
        return std::string(reinterpret_cast<const char*>(bytes->data.data()), bytes->data.size());
    }

    // Nil without an error means the object is one this loader does not create.
    Object instantiate(std::size_t index)
    {
        if (const auto existing = created_.find(index); existing != created_.end())
        {
            return existing->second;
        }
        const auto& record = objects_[index];
        const bool swapper = record.class_name == "NSClassSwapper";
        if (!swapper && record.class_name != "NSCustomObject")
        {
            return nullptr;
        }
        const auto class_name = text(record, "NSClassName");
        const auto cls = class_name ? objc::gnu::lookup_class(class_name->c_str()) : nullptr;
        Object created = nullptr;
        if (index == root_)
        {
            created = owner_;
        }
        else if (class_name == "NSApplication")
        {
            created = message<Object>(class_object("NSApplication"), "sharedApplication");
        }
        else if (!cls)
        {
            // Proxies such as the first responder and font manager name
            // classes that do not exist here; they stay nil.
            log_warn("nib: class {} is not available; its object is nil",
                     class_name.value_or("(unnamed)"));
            return nullptr;
        }
        else if (swapper)
        {
            const auto* const plain = record.find("NSInitializeWithInit");
            const auto original = text(record, "NSOriginalClassName");
            const auto base = original ? objc::gnu::lookup_class(original->c_str()) : nullptr;
            auto ancestor = cls;
            while (ancestor && ancestor != base)
            {
                ancestor = class_getSuperclass(ancestor);
            }
            if (!plain || plain->integer != 1 || !base || !ancestor)
            {
                log_error("nib: cannot substitute {} for {}", *class_name,
                          original.value_or("(unnamed)"));
                failed_ = true;
                return nullptr;
            }
        }
        if (!created)
        {
            created =
                message<Object>(message<Object>(reinterpret_cast<Object>(cls), "alloc"), "init");
            owned_.emplace(index, created);
        }
        created_.emplace(index, created);
        return created;
    }

    // No value: the connection involves an object that is not created.
    std::optional<bool> connect(const NibObject& connector)
    {
        const auto* const source = connector.find("NSSource");
        const auto* const destination = connector.find("NSDestination");
        const auto label = text(connector, "NSLabel");
        if (!source || !destination || !label || label->empty() ||
            source->type != NibValue::Type::object || destination->type != NibValue::Type::object)
        {
            log_error("nib: malformed outlet connector");
            return false;
        }
        const Object from = instantiate(static_cast<std::size_t>(source->integer));
        const Object to = instantiate(static_cast<std::size_t>(destination->integer));
        if (!from || !to)
        {
            return std::nullopt;
        }
        std::string setter = "set" + *label + ":";
        setter[3] = static_cast<char>(std::toupper(static_cast<unsigned char>(setter[3])));
        if (!responds(from, setter.c_str()))
        {
            log_error("nib: {} has no {} for outlet {}", object_getClassName(from), setter, *label);
            return false;
        }
        message<void>(from, setter.c_str(), to);
        return true;
    }

    std::span<const NibObject> objects_;
    Object owner_;
    std::size_t root_ = 0;
    bool failed_ = false;
    std::map<std::size_t, Object> created_;
    // The subset this loader allocated, as opposed to the owner and NSApp.
    std::map<std::size_t, Object> owned_;
};

// A NIBArchive file is loaded here; any other nib format is GNUstep's to load.
bool load_main_nib(const BundleInfo& info, Object owner)
{
    const auto resources = info.bundle_path / "Contents" / "Resources";
    const auto file = *info.main_nib + ".nib";
    for (const auto& directory : {resources, resources / "Base.lproj", resources / "en.lproj"})
    {
        const auto path = directory / file;
        std::error_code status;
        std::ifstream input(path, std::ios::binary);
        if (std::filesystem::is_directory(path, status) || !input)
        {
            continue;
        }
        const std::vector<char> contents{std::istreambuf_iterator<char>(input), {}};
        if (!std::string_view(contents.data(), contents.size()).starts_with("NIBArchive"))
        {
            break;
        }
        const auto* const first = reinterpret_cast<const std::byte*>(contents.data());
        const auto archive = parse_nib_archive({first, first + contents.size()});
        if (!archive)
        {
            log_error("nib {}: {}", path.string(), archive.error());
            return false;
        }
        return NibLoader(*archive, owner).load(*info.main_nib);
    }
    const Object name =
        message<Object>(class_object("NSString"), "stringWithUTF8String:", info.main_nib->c_str());
    if (!message<BOOL>(class_object("NSBundle"), "loadNibNamed:owner:", name, owner))
    {
        log_error("nib {}: not found in the bundle, or not loadable", file);
        return false;
    }
    return true;
}

} // namespace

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
    const std::string principal = *info ? (*info)->principal_class : "NSApplication";
    const auto base = objc::gnu::lookup_class("NSApplication");
    const auto cls = objc::gnu::lookup_class(principal.c_str());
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
    const Object app = message<Object>(reinterpret_cast<Object>(cls), "sharedApplication");
    if (*info && (*info)->main_nib && !load_main_nib(**info, app))
    {
        return EXIT_FAILURE;
    }
    message<void>(app, "run");
    return EXIT_SUCCESS;
}

void set_application_executable(const std::filesystem::path& executable)
{
    executable_path = executable;
}

} // namespace logic_compat::appkit
