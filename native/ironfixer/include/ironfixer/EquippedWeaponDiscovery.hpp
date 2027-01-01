#pragma once

#include <ironfixer/AppearanceCatalogue.hpp>
#include <ironfixer/AppearancePackage.hpp>
#include <ironfixer/InstalledCompositionDiscovery.hpp>
#include <ironfixer/LogicalAppearanceEvidence.hpp>
#include <ironfixer/Pipeline.hpp>

namespace IronFixer {

/** An equipment-area slot observation, independent of any mounted weapon entity.
 * Empty is a successful slot read. The identity is canonical transaction data, not the
 * raw equipment query. Slot indices are zero-based, matching the engine.
 */
struct EquippedWeaponSlot {
    std::int32_t index;
    RED4ext::ent::EntityID owner;
    std::optional<OwnedItemIdentity> item;
};

using EquippedWeaponRead = std::variant<EquippedWeaponSlot, InstalledCompositionFailure>;
using EquippedWeaponResult = NativeResult<EquippedWeaponRead>;
using EquippedWeaponRequest =
    std::function<bool(const LifecycleToken&, std::function<void(EquippedWeaponResult)>)>;

/** [VerifiedEngineContext] Read one player equipment Weapon slot and resolve its
 * ItemID via transaction data. No entity spawn, world attachment-slot dependency or writes.
 */
[[nodiscard]] EquippedWeaponRead ReadEquippedWeapon(std::int32_t index,
                                                    const LifecycleToken& token);

/** [WorkerThread] Schedule the same checked value-only equipment read. */
[[nodiscard]] EquippedWeaponRequest MakeEquippedWeaponRequest(PostNativeTask native,
                                                              std::int32_t index);

/** The provider's authored headers or its explicit read failure, shared across occurrences. */
struct EquippedProviderCatalogue {
    RED4ext::ResourcePath provider;
    AppearanceCatalogueRead read;
    bool reused = false;
};

/** [Temporary] GUI4. A body candidate has a readable standalone package with mesh
 * geometry. A separate review is required for authored parts and overrides.
 * A candidate still needs attachment and extraction validation before application. */
enum class FinishStatus : std::uint8_t { BodyCandidate, PartReview, NoGeometry, Unavailable };

/** [Temporary] GUI4. One result per root definition in authored order. Rejected
 * inherited or ambiguous names carry their reason without submitting a package load. */
struct FinishInspection {
    AppearanceDefinitionKey key;
    AppearancePackageRead read;
    FinishStatus status;
};

/** Complete logical slot query, including original part identities, distinct record evidence,
 * and one authored catalogue per uniquely joined provider. Empty slots have no composition.
 * These are candidate names, not selected appearances or a compatibility guarantee.
 */
struct EquippedWeaponAppearance {
    EquippedWeaponSlot slot;
    std::optional<InstalledComposition> composition;
    std::vector<LogicalRecordEvidence> records;
    std::vector<EquippedProviderCatalogue> providers;
    std::vector<FinishInspection> finishes;
};

/** [ConsumerThread] Supply the zero-based slot and the gameplay lifetime shared by
 * requests in this session. A stopped or absent session disables snapshot reuse. */
struct EquippedWeaponQuery {
    std::int32_t index;
    LifecycleToken session;
};

struct EquippedWeaponAppearancePayload {
    std::optional<EquippedWeaponSlot> slot;
    std::optional<InstalledComposition> composition;
    std::vector<LogicalRecordEvidence> records;
    std::vector<FactoryCatalogue> factories;
    std::vector<EquippedProviderCatalogue> providers;
    std::vector<FinishInspection> finishes;
    std::vector<RED4ext::ResourcePath> pendingProviders;
};

enum class EquippedWeaponAppearanceError : std::uint8_t { SlotChanged, CompositionChanged };

using EquippedWeaponAppearanceFailure =
    std::variant<InstalledCompositionFailure, FactoryCatalogueFailure, ResourceReadError,
                 NativeRequestError, EquippedWeaponAppearanceError>;
using EquippedWeaponAppearancePipeline =
    Pipeline<EquippedWeaponQuery, EquippedWeaponAppearancePayload, EquippedWeaponAppearance,
             EquippedWeaponAppearanceFailure>;

/** [ConsumerThread] Compose a one-shot logical equipment query without LA. Read only the
 * installed root/part records, two scoped factory tables and distinct joined provider headers.
 * Recheck exact equipment identity and composition before delivery. Record/provider misses
 * remain explicit evidence. The optional GUI4 inspection reads standalone root packages
 * sequentially before the final slot and composition checks. [WorkerThread] Run all
 * invocations on the same single-consumer worker. Successful body catalogues and
 * inspections are reusable by provider within one session. Slots, records and parts
 * are always read anew. No live assembly writes.
 */
[[nodiscard]] EquippedWeaponAppearancePipeline
MakeEquippedWeaponAppearancePipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native, bool inspectFinishes = false);

} // namespace IronFixer
