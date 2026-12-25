#pragma once

#include <RED4ext/CName.hpp>
#include <RED4ext/ResourcePath.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace IronFixer {

/** Owned mesh reference and appearance; never a resolved resource handle. */
struct MeshDescriptor {
    RED4ext::ResourcePath mesh;
    RED4ext::CName appearance;
    std::uint64_t chunkMask = 0;
};

/** Binding identity, activation conditions and optional hard-binding slot. */
struct BindingDescriptor {
    RED4ext::CName type;
    RED4ext::CName name;
    bool enabled = false;
    std::optional<RED4ext::CName> slot;
    std::vector<RED4ext::CName> hardTags;
    std::vector<RED4ext::CName> softTags;
    std::vector<RED4ext::CName> excludedTags;
};

/** Local transform, with exact fixed-point position and quaternion (i,j,k,r). */
struct PlacementDescriptor {
    std::array<std::int32_t, 3> positionBits{};
    std::array<float, 4> rotation{};
    std::optional<BindingDescriptor> parent;
};

/** Value description of one checked authored or live component occurrence. Non-mesh
 * components are retained. This is not a native component handle or a transplant recipe. Source
 * stamps, when present, are copied as-is, not inferred from the package key.
 */
struct ComponentDescriptor {
    RED4ext::CName type;
    RED4ext::CName name;
    RED4ext::ResourcePath appearancePath;
    RED4ext::CName appearanceName;
    bool enabled = false;
    std::optional<MeshDescriptor> mesh;
    std::optional<PlacementDescriptor> placement;
    std::optional<BindingDescriptor> skinning;
};

} // namespace IronFixer
