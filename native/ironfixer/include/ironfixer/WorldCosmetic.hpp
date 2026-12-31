#pragma once

#include <ironfixer/InstalledCompositionDiscovery.hpp>
#include <ironfixer/LiveAssemblyDiscovery.hpp>

namespace IronFixer {

// [Temporary] W2d. No engine handles or cached transaction data.
/** Value evidence for one owned, drawn world weapon. */
struct WorldCosmetic {
    LiveAssemblySnapshot assembly;
    InstalledComposition composition;
    RED4ext::ItemID cosmetic;
    RED4ext::CName transaction;

    /** [ThreadSafe] Compare template, entity appearance and ordered component descriptors. */
    [[nodiscard]] bool SameGeometry(const WorldCosmetic& other) const;

    /** [ThreadSafe] Check a named finish on a stamped mesh. */
    [[nodiscard]] bool HasFinish(RED4ext::CName finish) const;

    /** [ThreadSafe] Require distinct finishes on a shared provider and template. */
    [[nodiscard]] bool SharesProvider(const WorldCosmetic& donor, RED4ext::CName finish,
                                      RED4ext::CName donorFinish) const;
};

/** [Temporary] Distinguish read failures from attempted and accepted dispatch. */
enum class CosmeticStatus {
    MissingWeapon,
    MissingSlot,
    MissingData,
    MissingParts,
    ChangedTarget,
    ChangedSource,
    SignatureMismatch,
    Cancelled,
    InvocationFailed,
    Dispatched
};

/** [VerifiedEngineContext] Read attached world weapon, slot and exact owned parts.
 * Return a failure on incomplete or changed identity. No mutation. */
[[nodiscard]] std::variant<WorldCosmetic, CosmeticStatus>
ReadWorldCosmetic(const LifecycleToken& token);

/** [VerifiedEngineContext] Revalidate expected target and source against current ownership.
 * Issue one reflected ChangeItemAppearanceByItemID unless cancelled or stale.
 * Dispatched carries no guarantee about the engine's resulting visual state. */
[[nodiscard]] CosmeticStatus RequestWorldCosmetic(const WorldCosmetic& expected,
                                                  const WorldCosmetic& source,
                                                  const LifecycleToken& target,
                                                  const LifecycleToken& command);

} // namespace IronFixer
