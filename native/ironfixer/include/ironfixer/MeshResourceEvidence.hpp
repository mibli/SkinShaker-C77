#pragma once

#include <ironfixer/NativeFlightRegistry.hpp>
#include <ironfixer/ResourceFlight.hpp>

#include <array>
#include <span>
#include <vector>

namespace IronFixer {

/** [Temporary] Authored appearance metadata; chunk material names are not evaluated visibility. */
struct MeshAppearanceInspection {
    RED4ext::CName name;
    std::vector<RED4ext::CName> chunkMaterials;
    std::vector<RED4ext::CName> tags;
};

struct MeshMaterialInspection {
    RED4ext::CName name;
    std::uint16_t index;
    bool local;
    bool operator==(const MeshMaterialInspection&) const = default;
};

/** [Temporary] Owned resource values, with no native handles or render blob access. */
struct MeshResourceSnapshot {
    RED4ext::ResourcePath path;
    std::vector<RED4ext::CName> bones;
    std::size_t boneRigMatrixCount{};
    std::vector<RED4ext::CName> floatTracks;
    std::vector<MeshMaterialInspection> materials;
    std::vector<MeshAppearanceInspection> appearances;
    std::size_t nullAppearances{};
    // Resource-local min XYZ, max XYZ; absent for invalid/non-finite bounds.
    std::optional<std::array<float, 6>> bounds;
};

enum class MeshResourceInspectionError : std::uint8_t { LimitExceeded };
using MeshResourceRead =
    std::variant<MeshResourceSnapshot, ResourceReadError, MeshResourceInspectionError>;

struct MeshResourceObservation {
    RED4ext::ResourcePath path;
    MeshResourceRead read;
};

using MeshResourcesRead = std::vector<MeshResourceObservation>;
using MeshResourcesResult = NativeResult<MeshResourcesRead>;
using MeshResourcesRequest =
    std::function<bool(const LifecycleToken&, std::function<void(MeshResourcesResult)>)>;

/** [Temporary, WorkerThread] Maximum distinct paths per diagnostic operation. */
inline constexpr std::size_t meshResourceInspectionLimit = 64;

/** [Temporary, WorkerThread] Read each distinct, nonempty path once (up to the limit), with
 * bounded async submissions and normal registry cancellation/retirement. Partial resource
 * failures are explicit per path; no component access, editing, or retained native handles.
 * Caller must provide unique nonempty paths within the limit. */
[[nodiscard]] MeshResourcesRequest
MakeMeshResourcesRequest(const NativeFlightRegistry::RequestFactory& factory, PostNativeTask native,
                         std::vector<RED4ext::ResourcePath> paths);

/** [Temporary] Unique name overlap counts; empty sets are not positive evidence. */
struct MeshNameOverlap {
    std::size_t current;
    std::size_t desired;
    std::size_t shared;
};

/** [Temporary] Resource-local AABB evidence, not mesh topology or evaluated visibility. */
struct MeshBoundsShapeEvidence {
    double centerDistanceSquared;
    double extentDistanceSquared;
    // Absent if the union volume is zero (degenerate boxes).
    std::optional<double> intersectionOverUnion;
};

struct MeshResourceComparison {
    MeshNameOverlap bones;
    MeshNameOverlap floatTracks;
    MeshNameOverlap materials;
    MeshNameOverlap appearances;
    bool sameOrderedBones;
    bool sameOrderedFloatTracks;
    bool sameMaterialEntries;
    bool sameRigMatrixCount;
    bool currentAppearanceOnDesired;
    bool desiredAppearanceOnCurrent;
    std::optional<MeshNameOverlap> selectedChunkMaterials;
    std::optional<bool> sameOrderedSelectedChunkMaterials;
    std::optional<bool> sameBounds;
    // Squared Euclidean distance of the six resource-local bound coordinates.
    std::optional<double> boundsDistanceSquared;
    std::optional<MeshBoundsShapeEvidence> boundsShape;
    // Equality of nonempty selected chunk material repetition patterns, independent of names.
    std::optional<bool> sameSelectedChunkPattern;
};

/** [Temporary, WorkerThread] Compare complete snapshots and the explicitly selected appearance
 * names. Chunk evidence is present only for unique selected catalogue entries on both sides.
 * Does not rank, reject, or authorize any correspondence. */
[[nodiscard]] MeshResourceComparison CompareMeshResources(const MeshResourceSnapshot& current,
                                                          RED4ext::CName currentAppearance,
                                                          const MeshResourceSnapshot& desired,
                                                          RED4ext::CName desiredAppearance);

} // namespace IronFixer
