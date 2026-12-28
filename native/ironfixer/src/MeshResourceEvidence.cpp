#include <ironfixer/MeshResourceEvidence.hpp>

#include "MeshResourceAccess.hpp"

#include <RED4ext/Scripting/Natives/Generated/CMaterialInstance.hpp>
#include <RED4ext/Scripting/Natives/Generated/CMesh.hpp>
#include <RED4ext/Scripting/Natives/Generated/IRenderResourceBlob.hpp>
#include <RED4ext/Scripting/Natives/Generated/mesh/MeshAppearance.hpp>
#include <RED4ext/Scripting/Natives/Generated/mesh/MeshParameter.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace IronFixer {
namespace {

constexpr std::size_t maxInspectionNames = 4096;
constexpr std::size_t maxInspectionAppearances = 128;
constexpr std::size_t parallelFlights = 4;

bool CopyNames(const RED4ext::DynArray<RED4ext::CName>& names,
               std::vector<RED4ext::CName>& destination, std::size_t& remaining)
{
    if (names.Size() > remaining) {
        return false;
    }

    remaining -= names.Size();
    destination.reserve(names.Size());
    for (auto name : names) {
        destination.push_back(name);
    }

    return true;
}

} // namespace

std::optional<MeshResourceSnapshot> Detail::CaptureMeshResource(const RED4ext::CMesh& mesh)
{
    MeshResourceSnapshot result{};
    result.path = mesh.path;
    std::size_t remaining = maxInspectionNames;
    if (mesh.appearances.Size() > maxInspectionAppearances ||
        !CopyNames(mesh.boneNames, result.bones, remaining) ||
        !CopyNames(mesh.floatTrackNames, result.floatTracks, remaining) ||
        mesh.materialEntries.Size() > remaining) {
        return std::nullopt;
    }

    result.boneRigMatrixCount = mesh.boneRigMatrices.Size();
    remaining -= mesh.materialEntries.Size();
    result.materials.reserve(mesh.materialEntries.Size());
    for (const auto& entry : mesh.materialEntries) {
        result.materials.push_back({entry.name, entry.index, entry.isLocalInstance});
    }

    result.appearances.reserve(mesh.appearances.Size());
    for (const auto& entry : mesh.appearances) {
        if (!entry) {
            ++result.nullAppearances;
            continue;
        }

        MeshAppearanceInspection appearance{entry->name, {}, {}};
        if (!CopyNames(entry->chunkMaterials, appearance.chunkMaterials, remaining) ||
            !CopyNames(entry->tags, appearance.tags, remaining)) {
            return std::nullopt;
        }

        result.appearances.push_back(std::move(appearance));
    }

    const auto& box = mesh.boundingBox;
    const std::array bounds{box.Min.X, box.Min.Y, box.Min.Z, box.Max.X, box.Max.Y, box.Max.Z};
    if (box.IsValid() &&
        std::ranges::all_of(bounds, [](float value) { return std::isfinite(value); })) {
        result.bounds = bounds;
    }

    return result;
}

namespace {

MeshResourceRead CaptureMesh(const ResourceFlight& flight)
{
    const auto read = flight.Read(RED4ext::CMesh::NAME);
    if (const auto* error = std::get_if<ResourceReadError>(&read)) {
        return *error;
    }

    const auto& mesh =
        *static_cast<const RED4ext::CMesh*>(std::get<const RED4ext::CResource*>(read));
    auto snapshot = Detail::CaptureMeshResource(mesh);
    if (!snapshot) {
        return MeshResourceInspectionError::LimitExceeded;
    }

    return std::move(*snapshot);
}

// Native backing remains registered until all submitted SDK tokens genuinely finish.
// A cancelled batch never submits the remaining paths.
struct MeshFlights {
    std::array<ResourceFlight, meshResourceInspectionLimit> flights;
    std::size_t submitted = 0;
    std::size_t finished = 0;
};

void SubmitWindow(MeshFlights& batch, std::span<const RED4ext::ResourcePath> paths,
                  const LifecycleToken& token) noexcept
{
    while (batch.submitted < paths.size() && batch.submitted - batch.finished < parallelFlights &&
           !token.stop_requested()) {
        batch.flights[batch.submitted].Submit(paths[batch.submitted]);
        ++batch.submitted;
    }
}

template <class Range, class Projection = std::identity>
std::vector<RED4ext::CName> UniqueNames(const Range& range, Projection projection = {})
{
    std::vector<RED4ext::CName> result;
    for (const auto& entry : range) {
        const auto name = std::invoke(projection, entry);
        if (!name.IsNone()) {
            result.push_back(name);
        }
    }

    std::ranges::sort(result, {}, &RED4ext::CName::hash);
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

MeshNameOverlap Overlap(const std::vector<RED4ext::CName>& current,
                        const std::vector<RED4ext::CName>& desired)
{
    std::size_t shared = 0;
    auto left = current.begin();
    auto right = desired.begin();
    while (left != current.end() && right != desired.end()) {
        if (left->hash < right->hash) {
            ++left;
        } else if (right->hash < left->hash) {
            ++right;
        } else {
            ++shared;
            ++left;
            ++right;
        }
    }

    return {current.size(), desired.size(), shared};
}

const MeshAppearanceInspection* FindUniqueAppearance(const MeshResourceSnapshot& mesh,
                                                     RED4ext::CName name)
{
    if (name.IsNone()) {
        return nullptr;
    }

    const MeshAppearanceInspection* found = nullptr;
    for (const auto& entry : mesh.appearances) {
        if (entry.name == name) {
            if (found) {
                return nullptr;
            }

            found = &entry;
        }
    }

    return found;
}

// Canonicalize first material occurrences: A,A,B and X,X,Y have the same pattern.
// No lexical material roles or names are inferred, and empty/unnamed lists are unknown.
std::optional<std::vector<std::size_t>> ChunkPattern(std::span<const RED4ext::CName> materials)
{
    if (materials.empty()) {
        return std::nullopt;
    }

    std::unordered_map<std::uint64_t, std::size_t> labels;
    std::vector<std::size_t> pattern;
    pattern.reserve(materials.size());
    for (auto material : materials) {
        if (material.IsNone()) {
            return std::nullopt;
        }

        const auto label = labels.try_emplace(material.hash, labels.size()).first->second;
        pattern.push_back(label);
    }

    return pattern;
}

} // namespace

MeshResourcesRequest MakeMeshResourcesRequest(const NativeFlightRegistry::RequestFactory& factory,
                                              PostNativeTask native,
                                              std::vector<RED4ext::ResourcePath> paths)
{
    if (paths.size() > meshResourceInspectionLimit ||
        std::ranges::any_of(paths, [](auto path) { return path.IsEmpty(); })) {
        throw std::invalid_argument("Invalid mesh resource inspection paths");
    }

    return factory.MakeFlightRequest<MeshFlights>(
        std::move(native),
        [paths](MeshFlights& batch, const LifecycleToken& token) noexcept {
            SubmitWindow(batch, paths, token);
        },
        [paths](MeshFlights& batch, const LifecycleToken& token, bool maySubmit) noexcept {
            while (batch.finished < batch.submitted && batch.flights[batch.finished].IsFinished()) {
                ++batch.finished;
            }

            if (maySubmit) {
                SubmitWindow(batch, paths, token);
            }

            return batch.finished == batch.submitted &&
                   (!maySubmit || token.stop_requested() || batch.submitted == paths.size());
        },
        [paths](MeshFlights& batch) {
            MeshResourcesRead result;
            result.reserve(paths.size());
            for (std::size_t index = 0; index < paths.size(); ++index) {
                result.push_back({paths[index], CaptureMesh(batch.flights[index])});
            }

            return result;
        });
}

MeshResourceComparison CompareMeshResources(const MeshResourceSnapshot& current,
                                            RED4ext::CName currentAppearance,
                                            const MeshResourceSnapshot& desired,
                                            RED4ext::CName desiredAppearance)
{
    MeshResourceComparison result{};
    result.bones = Overlap(UniqueNames(current.bones), UniqueNames(desired.bones));
    result.floatTracks =
        Overlap(UniqueNames(current.floatTracks), UniqueNames(desired.floatTracks));
    result.materials = Overlap(UniqueNames(current.materials, &MeshMaterialInspection::name),
                               UniqueNames(desired.materials, &MeshMaterialInspection::name));
    result.appearances = Overlap(UniqueNames(current.appearances, &MeshAppearanceInspection::name),
                                 UniqueNames(desired.appearances, &MeshAppearanceInspection::name));
    result.sameOrderedBones = current.bones == desired.bones;
    result.sameOrderedFloatTracks = current.floatTracks == desired.floatTracks;
    result.sameMaterialEntries = current.materials == desired.materials;
    result.sameRigMatrixCount = current.boneRigMatrixCount == desired.boneRigMatrixCount;
    result.currentAppearanceOnDesired = FindUniqueAppearance(desired, currentAppearance) != nullptr;
    result.desiredAppearanceOnCurrent = FindUniqueAppearance(current, desiredAppearance) != nullptr;
    const auto* left = FindUniqueAppearance(current, currentAppearance);
    const auto* right = FindUniqueAppearance(desired, desiredAppearance);
    if (left && right) {
        result.selectedChunkMaterials =
            Overlap(UniqueNames(left->chunkMaterials), UniqueNames(right->chunkMaterials));
        result.sameOrderedSelectedChunkMaterials = left->chunkMaterials == right->chunkMaterials;
        const auto currentPattern = ChunkPattern(left->chunkMaterials);
        const auto desiredPattern = ChunkPattern(right->chunkMaterials);
        if (currentPattern && desiredPattern) {
            result.sameSelectedChunkPattern = *currentPattern == *desiredPattern;
        }
    }

    if (current.bounds && desired.bounds) {
        result.sameBounds = *current.bounds == *desired.bounds;
        double distance = 0.0;
        for (std::size_t index = 0; index < current.bounds->size(); ++index) {
            const double delta = static_cast<double>((*current.bounds)[index]) -
                                 static_cast<double>((*desired.bounds)[index]);
            distance += delta * delta;
        }

        result.boundsDistanceSquared = distance;

        MeshBoundsShapeEvidence shape{};
        double leftVolume = 1.0;
        double rightVolume = 1.0;
        double intersection = 1.0;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const double leftMin = (*current.bounds)[axis];
            const double leftMax = (*current.bounds)[axis + 3];
            const double rightMin = (*desired.bounds)[axis];
            const double rightMax = (*desired.bounds)[axis + 3];
            const double leftExtent = leftMax - leftMin;
            const double rightExtent = rightMax - rightMin;
            const double centerDelta = (leftMin + leftMax - rightMin - rightMax) / 2.0;
            const double extentDelta = leftExtent - rightExtent;
            shape.centerDistanceSquared += centerDelta * centerDelta;
            shape.extentDistanceSquared += extentDelta * extentDelta;
            leftVolume *= leftExtent;
            rightVolume *= rightExtent;
            intersection *=
                std::max(0.0, std::min(leftMax, rightMax) - std::max(leftMin, rightMin));
        }

        const double unionVolume = leftVolume + rightVolume - intersection;
        if (unionVolume > 0.0) {
            shape.intersectionOverUnion = intersection / unionVolume;
        }

        result.boundsShape = shape;
    }

    return result;
}

} // namespace IronFixer
