#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace IronFixer {

enum class ComponentOwnership : std::uint8_t { Assembly, None, Other };

namespace Detail {

/** Owned mesh reference and appearance; never a resolved resource handle. */
template <class Name, class Path> struct MeshDescriptorValues {
    Path mesh;
    Name appearance;
    std::uint64_t chunkMask = 0;

    bool operator==(const MeshDescriptorValues&) const noexcept = default;
};

/** Binding identity, activation conditions and optional hard-binding slot. */
template <class Name> struct BindingDescriptorValues {
    Name type;
    Name name;
    bool enabled = false;
    std::optional<Name> slot;
    std::vector<Name> hardTags;
    std::vector<Name> softTags;
    std::vector<Name> excludedTags;

    bool operator==(const BindingDescriptorValues&) const noexcept = default;
};

/** Local transform, with exact fixed-point position and quaternion (i,j,k,r). */
template <class Name> struct PlacementDescriptorValues {
    std::array<std::int32_t, 3> positionBits{};
    std::array<float, 4> rotation{};
    std::optional<BindingDescriptorValues<Name>> parent;

    // [Temporary] SDK MeshComponent::visualScale is not part of WorldTransform.
    // Diagnostic only: do not expand the established descriptor comparison contract.
    std::optional<std::array<float, 3>> diagnosticVisualScale{};

    bool operator==(const PlacementDescriptorValues& other) const noexcept
    {
        return positionBits == other.positionBits && rotation == other.rotation &&
               parent == other.parent;
    }
};

/** Value description of one checked authored or live component occurrence. Non-mesh
 * components are retained. This is not a native component handle or a transplant recipe. Source
 * stamps, when present, are copied as-is, not inferred from the package key.
 */
template <class Name, class Path> struct ComponentDescriptorValues {
    Name type;
    Name name;
    Path appearancePath;
    Name appearanceName;
    bool enabled = false;
    std::optional<MeshDescriptorValues<Name, Path>> mesh;
    std::optional<PlacementDescriptorValues<Name>> placement;
    std::optional<BindingDescriptorValues<Name>> skinning;

    bool operator==(const ComponentDescriptorValues&) const noexcept = default;
};

} // namespace Detail
} // namespace IronFixer
