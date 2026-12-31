#pragma once

#include <ironfixer/AppearanceCatalogue.hpp>
#include <ironfixer/AppearancePackage.hpp>
#include <ironfixer/FactoryDiscovery.hpp>
#include <ironfixer/Pipeline.hpp>
#include <ironfixer/RecordDiscovery.hpp>

namespace IronFixer {

/** Discover candidates for one exact record in the caller's explicit appearance table scope.
 * Only WeaponAppearances and PartAppearances are accepted; no implicit global search.
 */
struct RecordAppearanceSource {
    RED4ext::TweakDBID recordID;
    std::vector<FactoryCatalogueScope> scopes;
};

/** Record or provider requests enumerate candidates; an exact key requests component extraction.
 * No inferred selection, live assembly lookup or mandatory discovery before extraction.
 */
using AppearanceResolutionRecipe =
    std::variant<RecordAppearanceSource, RED4ext::ResourcePath, AppearanceDefinitionKey>;

/** Operation-local knowledge preserved on failure/cancellation, including completed native reads.
 * No borrowed engine objects or native job backing. Discard temporary factory rows on success.
 */
struct AppearanceResolutionPayload {
    std::optional<ItemAppearanceRecord> record;
    std::vector<FactoryCatalogue> factories;
    std::optional<FactoryAliasResolution> alias;
    std::optional<RED4ext::ResourcePath> provider;
    std::optional<AppearanceCatalogue> catalogue;
    std::optional<AppearancePackage> package;
    bool inspectVisuals = false; // [Temporary] VCD catalogue request only.
};

/** Available authored candidates, with record and factory provenance only when discovered.
 * These are not a selected or currently instantiated appearance.
 */
struct ResolvedAppearanceCatalogue {
    AppearanceCatalogue catalogue;
    std::optional<ItemAppearanceRecord> record;
    std::optional<FactoryMatch> match;
};

/** [Temporary] ATS8 hypotheses for one authored catalogue. None leaves the name unresolved. */
enum class PredictionBasis : std::uint8_t { Unresolved, Explicit, Tags, RootName, Singleton };

/** [Temporary] Number of matches for the tested selector and its unique name, if any. */
struct DefinitionPrediction {
    RED4ext::CName name{};
    PredictionBasis basis{};
    std::size_t matches{};
};

/** [Temporary, ThreadSafe] Predict from copied record and catalogue metadata only.
 * Test the record name, its visual tags, a supplied root name, then a sole definition.
 * Never choose among tied matches or modify the input. */
[[nodiscard]] DefinitionPrediction PredictDefinition(const ResolvedAppearanceCatalogue& source,
                                                     RED4ext::CName rootName = {});

using AppearanceResolutionResult = std::variant<ResolvedAppearanceCatalogue, AppearancePackage>;

enum class AppearanceRecipeError : std::uint8_t {
    InvalidScope,
    InvalidProvider,
    InvalidDefinitionKey
};

using AppearanceResolutionFailure =
    std::variant<AppearanceRecipeError, RecordReadFailure, FactoryCatalogueFailure,
                 FactoryLookupStatus, AppearanceCatalogueError, AppearancePackageError,
                 ResourceReadError, NativeRequestError>;

using AppearanceResolutionPipeline =
    Pipeline<AppearanceResolutionRecipe, AppearanceResolutionPayload, AppearanceResolutionResult,
             AppearanceResolutionFailure>;

/** [ConsumerThread] Compose the confirmed adapters into a reusable value pipeline.
 * Start each invocation with an empty payload. Stages run on the supplied worker, native work
 * uses the verified poster and flight registry, and completed backing retires before delivery.
 * Only requested appearance tables are fetched. Known provider/key paths bypass discovery.
 * The caller owns lifecycle and selection policy; no persistent cache or game-state predicate.
 * Exact extraction requires the host's established dependent-job/callback lifetime protection.
 */
[[nodiscard]] AppearanceResolutionPipeline
MakeAppearanceResolutionPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                 const PostNativeTask& native);

} // namespace IronFixer
