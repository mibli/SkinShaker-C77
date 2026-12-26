#pragma once

#include <ironfixer/AppearanceDefinitionKey.hpp>
#include <ironfixer/FactoryDiscovery.hpp>
#include <ironfixer/InstalledCompositionDiscovery.hpp>
#include <ironfixer/LiveAssemblyDiscovery.hpp>
#include <ironfixer/Pipeline.hpp>
#include <ironfixer/RecordDiscovery.hpp>

namespace IronFixer {

/** Choose the required knowledge. ObservedOnly never requests records, tables or item data. */
enum class LiveAppearanceDetail : std::uint8_t { ObservedOnly, LogicalAssociations };

/** A lookup request, not an asserted exact identity. Only the engine's returned ItemID
 * can authorize a different mounted representation; no fields are ignored.
 */
struct OwnedItemQuery {
    OwnedItemIdentity identity;
};

/** Read an explicitly selected owner context. A request may guard the exact owned item
 * known from a notification, or the full identity of an already observed assembly.
 * Neither identity is normalized across contexts.
 */
struct LiveAppearanceRecipe {
    ItemOwnerContext context;
    LiveAppearanceDetail detail = LiveAppearanceDetail::LogicalAssociations;
    std::optional<std::variant<OwnedItemIdentity, LiveAssemblyIdentity, OwnedItemQuery>> expected;
};

/** One observed provider/name pair, including incomplete or zero stamps. Indices refer to
 * occurrences in the assembly and logical lists, respectively; no deduplication by CRUID/mesh.
 * Logical candidates indicate provider-path correspondence only, not ownership or selection.
 */
struct ObservedAppearanceGroup {
    RED4ext::ResourcePath provider;
    RED4ext::CName definition;
    std::vector<std::size_t> componentIndices;
    std::vector<std::size_t> logicalCandidates;

    /** An explicit key is available only for a complete native stamp. */
    [[nodiscard]] std::optional<AppearanceDefinitionKey> ExactKey() const noexcept
    {
        if (provider.IsEmpty() || definition.IsNone()) {
            return std::nullopt;
        }

        return AppearanceDefinitionKey{provider, definition};
    }
};

/** One read per distinct record in this invocation. Read/lookup outcomes remain separate:
 * an unavailable record, None alias, scoped miss or ambiguous match is not a missing appearance.
 */
struct LogicalRecordEvidence {
    RED4ext::TweakDBID recordID;
    std::optional<RecordReadResult<ItemAppearanceRecord>> read;
    std::optional<FactoryAliasResolution> alias;
};

/** One logical item occurrence (root if partIndex is absent; otherwise the installed-list index).
 * Multiple occurrences may share a record and one or more may correspond to the same group.
 */
struct LogicalAppearanceOccurrence {
    std::optional<std::size_t> partIndex;
    std::size_t recordIndex;
};

/** Completed value-only observation and optional logical association evidence.
 * Each native read is individually checked; the joined result is not an atomic snapshot,
 * readiness assertion, component-ownership map, or application plan.
 * Empty candidate sets are retained, and exact observed stamps remain valid evidence even
 * when their provider could not be associated with an authored alias.
 */
struct ResolvedLiveAppearance {
    LiveAssemblySnapshot assembly;
    std::optional<InstalledComposition> composition;
    std::vector<ObservedAppearanceGroup> groups;
    std::vector<LogicalAppearanceOccurrence> logical;
    std::vector<LogicalRecordEvidence> records;
    std::vector<FactoryCatalogueScope> catalogueScopes;
    // Provenance of an engine-resolved query that differed from the mounted identity.
    std::optional<OwnedItemIdentity> resolvedQuery;
};

/** Operation-local knowledge retained on failure or cancellation. Complete table rows are
 * transient; successful delivery keeps only scoped matches and the list of visited scopes.
 */
struct LiveAppearancePayload {
    std::optional<LiveAssemblySnapshot> assembly;
    std::optional<InstalledComposition> composition;
    std::vector<ObservedAppearanceGroup> groups;
    std::vector<LogicalAppearanceOccurrence> logical;
    std::vector<LogicalRecordEvidence> records;
    std::vector<FactoryCatalogue> factories;
    std::optional<OwnedItemIdentity> resolvedQuery;
};

enum class LiveAppearanceError : std::uint8_t {
    InvalidRecipe,
    AssemblyIdentityMismatch,
    CompositionIdentityMismatch,
    CompositionChanged
};

using LiveAppearanceFailure =
    std::variant<LiveAppearanceError, LiveAssemblyFailure, InstalledCompositionFailure,
                 FactoryCatalogueFailure, ResourceReadError, NativeRequestError>;

using LiveAppearanceResolutionPipeline = Pipeline<LiveAppearanceRecipe, LiveAppearancePayload,
                                                  ResolvedLiveAppearance, LiveAppearanceFailure>;

/** [ConsumerThread] Compose verified live/installed reads and optional scoped record/factory
 * joins. Start with an empty payload. ObservedOnly takes one LA read. LogicalAssociations reads IC
 * and distinct records, fetches the two appearance tables only if a non-None alias was observed,
 * then rechecks IC's exact part multiset and LA's exact identity, using the last assembly snapshot.
 * Missing record/alias associations remain evidence rather than inferred variants. Failed
 * native/table work or changed identity/membership terminates with the owned partial payload.
 * An expected identity is checked on the first LA read, before IC or table requests.
 * An explicit OwnedItemQuery may resolve via transaction data on mismatch, then requires
 * exact equality with the observed mounted identity; subsequent reads remain exact.
 * No .app extraction, catalogue of definitions, entity spawn, mutation or persistent cache;
 * exact observed keys may be passed separately to authored resolution when needed.
 * Host must continue pumping registered CSV flights through terminal retirement.
 */
[[nodiscard]] LiveAppearanceResolutionPipeline
MakeLiveAppearanceResolutionPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native);

} // namespace IronFixer
