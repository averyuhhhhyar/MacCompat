// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "../ivar_ownership.h"

#include <logic_compat/objc/darwin.hpp>

#include <string>
#include <utility>
#include <vector>

namespace logic_compat::objc::darwin::detail
{

// The fields of a compiled protocol record the runtime reads or writes.
struct ProtocolPrefix
{
    Class isa;
    const char* name;
};

struct MethodRecord
{
    const char* selector;
    const char* types;
    Imp imp;
};

struct IvarRecord
{
    std::int32_t* offset;
    std::uint32_t alignment;
    std::uint32_t size;
    // Empty when the compiler emitted none.
    const char* name;
    const char* type;
    logic_ivar_ownership ownership = logic_ivar_unqualified;
};

struct StagedProtocol
{
    ProtocolPrefix* object;
    std::string_view name;
    std::vector<std::string_view> inherited;
};

struct StagedClass
{
    Class cls;
    Class meta;
    std::string_view name;
    std::uint32_t instance_start;
    std::uint32_t instance_size;
    std::vector<MethodRecord> instance_methods;
    std::vector<MethodRecord> class_methods;
    std::vector<IvarRecord> ivars;
    std::vector<std::string_view> protocols;
};

struct StagedCategory
{
    Class cls;
    std::vector<MethodRecord> instance_methods;
    std::vector<MethodRecord> class_methods;
    std::vector<std::string_view> protocols;
};

// Every pointer has been validated and stays valid for the process lifetime.
// Classes are ordered superclass first.
struct StagedImage
{
    std::vector<const char**> selector_references;
    std::vector<StagedProtocol> protocols;
    std::vector<std::pair<ProtocolPrefix**, std::string_view>> protocol_references;
    // Non-null __objc_classrefs and __objc_superrefs slots. Each names a class
    // or metaclass record of this image or an already known class.
    std::vector<Class*> class_references;
    std::vector<StagedClass> classes;
    std::vector<StagedCategory> categories;
};

using LoadCall = std::pair<Class, Imp>;

// Publishes the image atomically with respect to other runtime users and
// returns its +load implementations in calling order. Fails without changes
// on a duplicate class name or an unregistered superclass or category target.
// A backend whose class objects are not the compiled records rewrites the
// class references and returns its own class handles.
std::expected<std::vector<LoadCall>, std::string> commit_image(const StagedImage& image);

} // namespace logic_compat::objc::darwin::detail
