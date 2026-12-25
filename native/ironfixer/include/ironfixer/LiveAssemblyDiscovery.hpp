#pragma once

#include <ironfixer/ComponentDescriptor.hpp>
#include <ironfixer/NativeExecutionBoundary.hpp>

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/EntityID.hpp>

namespace IronFixer {

/** Explicit owner/slot source. A retained preview puppet is not proof of an open inventory. */
enum class LiveAssemblyContext : std::uint8_t { World, InventoryPreview };

/** Observed identity, scoped to this running session. Neither ItemID nor entity ID alone
 * identifies the assembly across owners, replacements or later sessions.
 */
struct LiveAssemblyIdentity {
    LiveAssemblyContext context;
    RED4ext::ent::EntityID owner;
    RED4ext::ent::EntityID weapon;
    RED4ext::ItemID item;

    [[nodiscard]] bool operator==(const LiveAssemblyIdentity& other) const noexcept
    {
        return context == other.context && owner == other.owner && weapon == other.weapon &&
               item.tdbid == other.item.tdbid && item.rngSeed == other.item.rngSeed &&
               item.uniqueCounter == other.item.uniqueCounter &&
               item.structure == other.item.structure && item.flags == other.item.flags;
    }
};

enum class ComponentOwnership : std::uint8_t { Assembly, None, Other };

/** One component occurrence. CRUID and ordinal are observations, not stable standalone keys.
 * Ownership is compared while the assembly is retained; no pointer escapes.
 */
struct LiveComponentOccurrence {
    std::uint32_t ordinal;
    RED4ext::CRUID id;
    ComponentOwnership ownership;
    ComponentDescriptor descriptor;
};

/** A complete bounded snapshot of observed attached slot contents, not a readiness assertion.
 * Retains non-mesh and zero-stamped occurrences, duplicates and observed ownership.
 */
struct LiveAssemblySnapshot {
    LiveAssemblyIdentity identity;
    RED4ext::ResourcePath entityTemplate;
    RED4ext::CName entityAppearance;
    std::vector<LiveComponentOccurrence> components;
};

enum class LiveAssemblyError : std::uint8_t {
    InvalidContext,
    EngineUnavailable,
    SystemUnavailable,
    SignatureMismatch,
    InvocationFailed,
    OwnerUnavailable,
    OwnerNotAttached,
    InvalidOwner,
    SlotEmpty,
    WrongWeaponType,
    WeaponNotAttached,
    InvalidItemIdentity,
    InvalidComponent,
    LimitExceeded,
    ChangedDuringRead,
    Cancelled
};

struct LiveAssemblyFailure {
    LiveAssemblyError error;
    RED4ext::CName method;
    std::optional<std::uint32_t> occurrence;
};

using LiveAssemblyRead = std::variant<LiveAssemblySnapshot, LiveAssemblyFailure>;
using LiveAssemblyResult = NativeResult<LiveAssemblyRead>;
using LiveAssemblyRequest =
    std::function<bool(const LifecycleToken&, std::function<void(LiveAssemblyResult)>)>;

/** [WorkerThread] Read the requested naturally attached owner's right weapon slot through the
 * verified context. Copy checked value descriptors and recheck slot/identity before delivery.
 * No global game-state/menu predicate, spawning, installed-part walk, resource loads, caching
 * or mutation. Missing owner/slot and incompatible data are explicit outcomes. A retained
 * preview is not necessarily visible. The snapshot is not an atomic engine transaction.
 */
[[nodiscard]] LiveAssemblyRequest MakeLiveAssemblyRequest(PostNativeTask native,
                                                          LiveAssemblyContext context);

} // namespace IronFixer
