// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/binding.hpp>

#include <algorithm>

namespace logic_compat::macho
{

std::string text_stub(const HostImage& image)
{
    constexpr std::string_view class_prefix = "_OBJC_CLASS_$_";
    constexpr std::string_view metaclass_prefix = "_OBJC_METACLASS_$_";
    const auto exports = [&](std::string_view name)
    {
        return std::ranges::find(image.symbols, name, &HostSymbol::name) != image.symbols.end();
    };
    std::string symbols;
    std::string classes;
    const auto append = [](std::string& list, std::string_view name)
    {
        list += list.empty() ? " '" : ", '";
        list += name;
        list += '\'';
    };
    for (const auto& symbol : image.symbols)
    {
        const auto name = symbol.name;
        // An objc-classes entry stands for both the class and metaclass symbols.
        if (name.starts_with(class_prefix) &&
            exports(std::string(metaclass_prefix) + std::string(name.substr(class_prefix.size()))))
        {
            append(classes, name.substr(class_prefix.size()));
        }
        else if (!name.starts_with(metaclass_prefix) ||
                 !exports(std::string(class_prefix) +
                          std::string(name.substr(metaclass_prefix.size()))))
        {
            append(symbols, name);
        }
    }
    std::string stub = "--- !tapi-tbd\ntbd-version: 4\ntargets: [ x86_64-macos ]\ninstall-name: '";
    stub += image.install_name;
    stub += "'\nexports:\n  - targets: [ x86_64-macos ]\n";
    if (!symbols.empty())
    {
        stub += "    symbols: [" + symbols + " ]\n";
    }
    if (!classes.empty())
    {
        stub += "    objc-classes: [" + classes + " ]\n";
    }
    return stub + "...\n";
}

} // namespace logic_compat::macho
