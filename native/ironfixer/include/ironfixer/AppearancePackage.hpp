#pragma once

#include <ironfixer/AppearanceDefinitionKey.hpp>
#include <ironfixer/ComponentDescriptor.hpp>
#include <ironfixer/NativeFlightRegistry.hpp>
#include <ironfixer/ResourceFlight.hpp>

#include <RED4ext/CName.hpp>
#include <RED4ext/ResourcePath.hpp>

#include <cstdint>
#include <variant>
#include <vector>

namespace IronFixer {

/** Ordered authored component occurrences for one exact definition; preserve duplicates. */
struct AppearancePackage {
    AppearanceDefinitionKey key;
    std::vector<ComponentDescriptor> components;
    // [Temporary] RWC provider and definition metadata from the same checked resource.
    RED4ext::CName partType{};
    RED4ext::ResourcePath proxyMesh{};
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
