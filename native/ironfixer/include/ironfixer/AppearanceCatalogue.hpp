#pragma once

#include <ironfixer/AppearanceDefinitionKey.hpp>
#include <ironfixer/NativeFlightRegistry.hpp>
#include <ironfixer/ResourceFlight.hpp>

#include <optional>
#include <vector>

namespace IronFixer {

/** [Temporary] Owned appearanceAppearanceDefinition fields for the read-only VCD probe.
 * Dependency paths retain order and duplicates. No child references are followed.
 */
struct DefinitionVisuals {
    RED4ext::ResourcePath proxy;
    RED4ext::CName appearance;
    RED4ext::ResourcePath cooked;
    std::uint32_t masks, parts, overrides;
    std::uint8_t forcedLod;
    std::vector<RED4ext::ResourcePath> resolved, loose;
};

/** One authored definition header. Parent and inherited tags are data, not resolved inheritance
 * or eligibility/selection rules. No native handles, deferred buffers or component descriptors.
 */
struct AppearanceDefinitionHeader {
    RED4ext::CName name;
    RED4ext::CName parentAppearance;
    std::vector<RED4ext::CName> visualTags;
    std::vector<RED4ext::CName> inheritedVisualTags;
    std::optional<DefinitionVisuals> visuals{};
};

/** Complete bounded metadata snapshot of one provider, preserving definition order and duplicates.
 * Empty catalogues/tags and None metadata remain successful values.
 */
struct AppearanceCatalogue {
    RED4ext::ResourcePath provider;
    RED4ext::CName baseType;
    RED4ext::CName baseEntityType;
    RED4ext::CName partType;
    RED4ext::CName preset;
    std::vector<AppearanceDefinitionHeader> definitions;
};

enum class AppearanceCatalogueError : std::uint8_t {
    InvalidProvider,
    InvalidLayout,
    LimitExceeded,
    InvalidDefinition
};

using AppearanceCatalogueRead =
    std::variant<AppearanceCatalogue, AppearanceCatalogueError, ResourceReadError>;
using AppearanceCatalogueResult = NativeResult<AppearanceCatalogueRead>;
using AppearanceCatalogueRequest =
    std::function<bool(const LifecycleToken&, std::function<void(AppearanceCatalogueResult)>)>;

/** [WorkerThread] Request only the metadata of one exact .app provider using a registered
 * resource flight. Copy values on the verified context and retire backing before delivery.
 * No deferred copy, package extraction, child resource requests, variant choice or caching.
 * inspectVisuals opts into bounded proxy and dependency metadata for VCD only.
 * Invalid or oversized input fails rather than returning an incomplete catalogue.
 */
[[nodiscard]] AppearanceCatalogueRequest
MakeAppearanceCatalogueRequest(const NativeFlightRegistry::RequestFactory& factory,
                               PostNativeTask native, RED4ext::ResourcePath provider,
                               bool inspectVisuals = false);

enum class AppearanceDefinitionLookupError : std::uint8_t { InvalidKey, Missing, Ambiguous };

using AppearanceDefinitionLookup =
    std::variant<AppearanceDefinitionKey, AppearanceDefinitionLookupError>;

/** [WorkerThread] Check one explicitly requested name in the supplied catalogue. Unique exact
 * matches yield the provider/name key usable by the extraction adapter. This does not select
 * a variant or guarantee that the matched definition's package is supported.
 */
[[nodiscard]] AppearanceDefinitionLookup
FindAppearanceDefinition(const AppearanceCatalogue& catalogue, RED4ext::CName name);

} // namespace IronFixer
