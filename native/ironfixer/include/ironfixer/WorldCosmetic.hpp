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

/** [VerifiedEngineContext] Read the selected context’s mounted weapon, slot and exact owned parts.
 * Return a failure on incomplete or changed identity. No mutation.
 * [Temporary] If supplied, animations receives detached reference and binding data on success. */
[[nodiscard]] std::variant<WorldCosmetic, CosmeticStatus>
ReadMountedCosmetic(ItemOwnerContext context, const LifecycleToken& token,
                    std::vector<MountedAnimation>* animations = nullptr);

// [Temporary] W2k. Use only a naturally observed preview identity for the same puppet.
/** [VerifiedEngineContext] Convert an exact owned world item with CreatePreviewItemID.
 * Returns no ID on ownership, signature or dispatch failure. Does not grant an item. */
[[nodiscard]] std::optional<RED4ext::ItemID> ReadPreviewID(const OwnedItemIdentity& source,
                                                           const LifecycleToken& token);

/** [Temporary] W2k right-hand state after preview removal. */
enum class PreviewVacancy { Unknown, Occupied, ItemUnavailable, PartsChanged, Empty };

/** [VerifiedEngineContext] Check the original puppet, empty right slot and retained item
 * against the captured physical composition. No mutation. */
[[nodiscard]] PreviewVacancy CheckPreviewVacancy(const InstalledComposition& expected,
                                                 const LifecycleToken& inventory);

/** [Temporary] One right-hand operation. Only AddUncached passes dontCacheEquippedItem. */
enum class PreviewOperation { Remove, Add, AddUncached };

/** Separate a rejected preflight from a failed engine call. */
enum class PreviewStatus { Rejected, Failed, Accepted };

/** [Temporary] W2k [VerifiedEngineContext] Copy an owned world donor to the distinct
 * preview puppet only when its matching preview ID is absent. Accepted needs a later lookup. */
[[nodiscard]] PreviewStatus GivePreviewDonor(const OwnedItemIdentity& source,
                                             const OwnedItemIdentity& donor,
                                             const LifecycleToken& inventory,
                                             const LifecycleToken& command);

/** [VerifiedEngineContext] Issue exactly one preview operation after rechecking the
 * inventory lifetime and expected mounted or vacant slot. Adds use the physical item in
 * expected and the specified visual identity. Removal leaves the hand empty. */
[[nodiscard]] PreviewStatus ChangePreviewSlot(PreviewOperation operation,
                                              const WorldCosmetic& expected,
                                              const OwnedItemIdentity& appearance,
                                              const LifecycleToken& inventory,
                                              const LifecycleToken& command);

/** [VerifiedEngineContext] Revalidate expected target and source against current ownership.
 * Issue one reflected ChangeItemAppearanceByItemID unless cancelled or stale.
 * Dispatched carries no guarantee about the engine's resulting visual state. */
[[nodiscard]] CosmeticStatus RequestWorldCosmetic(const WorldCosmetic& expected,
                                                  const WorldCosmetic& source,
                                                  const LifecycleToken& target,
                                                  const LifecycleToken& command);

} // namespace IronFixer
