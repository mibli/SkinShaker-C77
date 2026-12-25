#pragma once

#include <ironfixer/NativeFlightRegistry.hpp>
#include <ironfixer/ResourceFlight.hpp>

#include <RED4ext/CName.hpp>
#include <RED4ext/ResourcePath.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace IronFixer {

/** Exact authored definition identity, independent of item/assembly identity. */
struct AppearanceDefinitionKey {
    RED4ext::ResourcePath provider;
    RED4ext::CName definition;

    bool operator==(const AppearanceDefinitionKey&) const noexcept = default;
};

/** Owned authored mesh reference and appearance; never a resolved resource handle. */
struct MeshDescriptor {
    RED4ext::ResourcePath mesh;
    RED4ext::CName appearance;
    std::uint64_t chunkMask = 0;
};

/** Authored binding identity, activation conditions and optional hard-binding slot. */
struct BindingDescriptor {
    RED4ext::CName type;
    RED4ext::CName name;
    bool enabled = false;
    std::optional<RED4ext::CName> slot;
    std::vector<RED4ext::CName> hardTags;
    std::vector<RED4ext::CName> softTags;
    std::vector<RED4ext::CName> excludedTags;
};

/** Authored local transform, with exact fixed-point position and quaternion (i,j,k,r). */
struct PlacementDescriptor {
    std::array<std::int32_t, 3> positionBits{};
    std::array<float, 4> rotation{};
    std::optional<BindingDescriptor> parent;
};

/** One checked component occurrence in a passive package. Non-mesh components are retained
 * as well. This describes authored data, not a fully initialized component or a transplant
 * recipe. Source stamps, when present, are copied as-is, not inferred from the package key.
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

/** Ordered authored component occurrences for one exact definition; preserve duplicates. */
struct AppearancePackage {
    AppearanceDefinitionKey key;
    std::vector<ComponentDescriptor> components;
};

enum class AppearancePackageError : std::uint8_t {
    InvalidKey,
    DefinitionMissing,
    DefinitionAmbiguous,
    DefinitionInvalid,
    InheritedDefinition,
    SourceBusy,
    LayoutInvalid,
    LoaderUnavailable,
    ResultsInvalid,
    NativeException,
    ObservationTimeout
};

using AppearancePackageRead =
    std::variant<AppearancePackage, AppearancePackageError, ResourceReadError>;
using AppearancePackageResult = NativeResult<AppearancePackageRead>;
using AppearancePackageRequest =
    std::function<bool(const LifecycleToken&, std::function<void(AppearancePackageResult)>)>;

/** [WorkerThread] Build a one-shot request for passive extraction of a known exact definition.
 * Compatible with StageContext::Await. No catalogue lookup, selection, spawning, import loads,
 * caching or ownership of engine state on the worker. Unsupported/inherited layouts fail
 * rather than yielding a partial success. Host must supply a verified native poster and registry,
 * keep pumping admitted flights to real completion, and keep SDK callback code mapped until
 * engine jobs and their callbacks have finished. Neither cancellation nor registry drainage
 * alone is a DLL unload fence. Native submission may itself block in unverified contexts.
 */
[[nodiscard]] AppearancePackageRequest
MakeAppearancePackageRequest(const NativeFlightRegistry::RequestFactory& factory,
                             PostNativeTask native, AppearanceDefinitionKey key);

} // namespace IronFixer
