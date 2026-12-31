#pragma once

#include <ironfixer/ItemIdentity.hpp>
#include <ironfixer/NativeExecutionBoundary.hpp>

#include <vector>

namespace IronFixer {

/** One occupied logical slot occurrence. The part is not necessarily a separate live entity or
 * a visible mesh provider; exact child ItemIDs and repeated occurrences are preserved.
 */
struct InstalledPart {
    RED4ext::TweakDBID slot;
    RED4ext::ItemID item;

    [[nodiscard]] bool operator==(const InstalledPart& other) const noexcept
    {
        return slot == other.slot && ExactItemIDEqual(item, other.item);
    }
};

/** Complete bounded GetItemParts observation for an exact owner and root ItemID.
 * Empty parts is a successful observation, not an unavailable item.
 */
struct InstalledComposition {
    OwnedItemIdentity identity;
    std::vector<InstalledPart> parts;
};

enum class InstalledCompositionError : std::uint8_t {
    InvalidContext,
    EngineUnavailable,
    SystemUnavailable,
    SignatureMismatch,
    InvocationFailed,
    OwnerUnavailable,
    OwnerNotAttached,
    InvalidOwner,
    OwnerMismatch,
    InvalidItemIdentity,
    ItemUnavailable,
    ReturnedIdentityMismatch,
    InvalidPart,
    LimitExceeded,
    ChangedDuringRead,
    Cancelled,
    InvalidEquipmentSlot
};

struct InstalledCompositionFailure {
    InstalledCompositionError error;
    RED4ext::CName method;
    std::optional<std::uint32_t> occurrence;
    // Preserve the actual returned identity if the engine resolves a different item.
    std::optional<RED4ext::ItemID> returnedItem;
};

using InstalledCompositionRead = std::variant<InstalledComposition, InstalledCompositionFailure>;
using InstalledCompositionResult = NativeResult<InstalledCompositionRead>;
using InstalledCompositionRequest =
    std::function<bool(const LifecycleToken&, std::function<void(InstalledCompositionResult)>)>;

/** [VerifiedEngineContext] Read ordered installed parts for this exact owner and item.
 * Recheck identity and return values or a failure without loading or changing equipment. */
[[nodiscard]] InstalledCompositionRead ReadInstalledComposition(const OwnedItemIdentity& identity,
                                                                const LifecycleToken& token);

/** [WorkerThread] Read exact owner-scoped transaction item data and copy its ordered occupied
 * logical part list using checked RTTI getters. No equipped slot lookup, weapon entity,
 * resource loading, configured candidate traversal, selection, cache or mutation.
 * Fail on invalid/missing identity, signature, oversized or malformed data rather than
 * silently returning a partial list. The result is not an atomic engine transaction.
 */
[[nodiscard]] InstalledCompositionRequest
MakeInstalledCompositionRequest(PostNativeTask native, OwnedItemIdentity identity);

using OwnedItemLookupRead = std::variant<OwnedItemIdentity, InstalledCompositionFailure>;
/** [Temporary] [VerifiedEngineContext] Look up query on its own owner. Return the actual
 * identity or failure. Populate appearance only for an exact match and successful getter.
 * An engaged None is a valid observation. No mutations or resource requests. */
[[nodiscard]] OwnedItemLookupRead
ReadTransactionAppearance(const OwnedItemIdentity& query, const LifecycleToken& token,
                          std::optional<RED4ext::CName>& appearance);

using OwnedItemLookupResult = NativeResult<OwnedItemLookupRead>;
using OwnedItemLookupRequest =
    std::function<bool(const LifecycleToken&, std::function<void(OwnedItemLookupResult)>)>;

/** [WorkerThread] Resolve an owner-scoped item query through GetItemData/GetID.
 * Returns the authoritative returned identity without asserting equality to the query.
 * The caller must validate the returned identity against its intended observation.
 */
[[nodiscard]] OwnedItemLookupRequest MakeOwnedItemLookupRequest(PostNativeTask native,
                                                                OwnedItemIdentity query);

} // namespace IronFixer
