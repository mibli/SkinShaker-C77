#pragma once

#include <ironfixer/AppearanceCatalogue.hpp>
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
};

struct EquippedWeaponAppearancePayload {
    std::optional<EquippedWeaponSlot> slot;
    std::optional<InstalledComposition> composition;
    std::vector<LogicalRecordEvidence> records;
    std::vector<FactoryCatalogue> factories;
    std::vector<EquippedProviderCatalogue> providers;
    std::vector<RED4ext::ResourcePath> pendingProviders;
};

enum class EquippedWeaponAppearanceError : std::uint8_t { SlotChanged, CompositionChanged };

using EquippedWeaponAppearanceFailure =
    std::variant<InstalledCompositionFailure, FactoryCatalogueFailure, ResourceReadError,
                 NativeRequestError, EquippedWeaponAppearanceError>;
using EquippedWeaponAppearancePipeline =
    Pipeline<std::int32_t, EquippedWeaponAppearancePayload, EquippedWeaponAppearance,
             EquippedWeaponAppearanceFailure>;

/** [ConsumerThread] Compose a one-shot logical equipment query without LA. Read only the
 * installed root/part records, two scoped factory tables and distinct joined provider headers.
 * Recheck exact equipment identity and composition before delivery. Record/provider misses
 * remain explicit evidence; no fallback scans, package extraction or persistent caches.
 */
[[nodiscard]] EquippedWeaponAppearancePipeline
MakeEquippedWeaponAppearancePipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native);

} // namespace IronFixer
