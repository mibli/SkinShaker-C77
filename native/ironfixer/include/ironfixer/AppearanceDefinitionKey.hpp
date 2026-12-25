#pragma once

#include <RED4ext/CName.hpp>
#include <RED4ext/ResourcePath.hpp>

namespace IronFixer {

/** Exact authored definition identity, independent of item/assembly identity. */
struct AppearanceDefinitionKey {
    RED4ext::ResourcePath provider;
    RED4ext::CName definition;

    bool operator==(const AppearanceDefinitionKey&) const noexcept = default;
};

} // namespace IronFixer
