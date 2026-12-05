// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/mapping.hpp>

namespace logic_compat::macho
{

class BoundImage;

class MappedProvider
{
  public:
    MappedProvider(MappedProvider&&) noexcept = default;

  private:
    friend std::expected<MappedProvider, ParseError> map_provider(const std::vector<std::byte>&);
    friend std::expected<BoundImage, ParseError> bind_image(const std::vector<std::byte>&,
                                                            MappedProvider&&);
    MappedProvider(MappedImage mapping, Inspection inspection, std::vector<std::byte> trie);

    MappedImage mapping_;
    Inspection inspection_;
    std::vector<std::byte> trie_;
};

class BoundImage
{
  public:
    BoundImage(BoundImage&&) noexcept = default;
    BoundImage& operator=(BoundImage&&) noexcept = default;

    [[nodiscard]] const MappedImage& consumer() const noexcept
    {
        return consumer_;
    }
    [[nodiscard]] const MappedImage& provider() const noexcept
    {
        return provider_;
    }

  private:
    friend std::expected<BoundImage, ParseError> bind_image(const std::vector<std::byte>&,
                                                            MappedProvider&&);
    BoundImage(MappedImage provider, MappedImage consumer) noexcept;

    MappedImage provider_;
    MappedImage consumer_;
};

// Maps a dependency-free chained-fixup dylib with a modern export trie.
[[nodiscard]] std::expected<MappedProvider, ParseError>
map_provider(const std::vector<std::byte>& bytes);

// Stages a dylib with one explicit dependency. Takes ownership of the provider
// only on success. Never executes either image.
[[nodiscard]] std::expected<BoundImage, ParseError> bind_image(const std::vector<std::byte>& bytes,
                                                               MappedProvider&& provider);

} // namespace logic_compat::macho
