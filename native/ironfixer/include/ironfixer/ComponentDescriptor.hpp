#pragma once

#include <ironfixer/ComponentDescriptorValues.hpp>

#include <RED4ext/CName.hpp>
#include <RED4ext/ResourcePath.hpp>

namespace IronFixer {

// SDK value identifiers specialize the shared, engine-independent descriptor layout.
using MeshDescriptor = Detail::MeshDescriptorValues<RED4ext::CName, RED4ext::ResourcePath>;
using BindingDescriptor = Detail::BindingDescriptorValues<RED4ext::CName>;
using PlacementDescriptor = Detail::PlacementDescriptorValues<RED4ext::CName>;
using ComponentDescriptor =
    Detail::ComponentDescriptorValues<RED4ext::CName, RED4ext::ResourcePath>;

} // namespace IronFixer
