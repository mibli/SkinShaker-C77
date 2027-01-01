#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <stop_token>

namespace SkinShaker {

/** Exact value identity copied from ItemID at ingress, including context-specific flags. */
struct ItemIdentifier {
    std::uint64_t record = 0;
    std::uint32_t seed = 0;
    std::uint16_t counter = 0;
    std::uint8_t structure = 0;
    std::uint8_t flags = 0;

    bool operator==(const ItemIdentifier&) const = default;
};

enum class TargetContext : std::uint8_t { World, Preview };

/** Minimal notification contract; no native handles or claims of assembly readiness. */
enum class NotificationKind : std::uint8_t {
    Pregame,
    SessionBegin,
    SessionReady,
    SessionEnd,
    PlayerAttached,
    PreviewOpened,
    PreviewClosed,
    PreviewBindingOpportunity,
    OwnerBound,
    OwnerUnbound,
    SlotSeeded,
    SlotEquipped,
    SlotVisual,
    SlotUnequipped,
    RightHandUnequipped,
    PartAdded,
    PartRemoved
};

struct EngineNotification {
    NotificationKind kind;
    std::int32_t epoch = 0;
    TargetContext context = TargetContext::World;
    std::int32_t binding = 0;
    std::uint64_t owner = 0;
    ItemIdentifier item;
    ItemIdentifier part;
};

/** Logical target selection, not an observed entity or validated live assembly.
 * The token becomes stopped when this observation is superseded or its session ends.
 */
struct TargetSelection {
    std::uint64_t owner;
    ItemIdentifier item;
    bool visual;
    std::stop_token token;
    bool seeded = false;
};

/** Serialized consumer lifecycle. No SDK access, scheduling or engine state observation.
 * The owner forwards notifications in receipt order. Subsequent engine work must still
 * validate actual identities; a visual notification is not a renderer fence.
 */
class LifecycleCoordinator {
  public:
    LifecycleCoordinator() = default;
    LifecycleCoordinator(const LifecycleCoordinator&) = delete;
    LifecycleCoordinator& operator=(const LifecycleCoordinator&) = delete;
    ~LifecycleCoordinator();

    /** [VerifiedEngineContext] Apply one notification. False means irrelevant/duplicate. */
    [[nodiscard]] bool Apply(const EngineNotification& event);

    /** [SerializedContextOwner] Invalidate session and target tokens; idempotent. */
    void Close() noexcept;

    /** [VerifiedEngineContext] Current ingress epoch; even pregame has an epoch. */
    [[nodiscard]] std::int32_t Epoch() const noexcept
    {
        return epoch;
    }

    /** [VerifiedEngineContext] Token of the current gameplay session, if any. */
    [[nodiscard]] std::optional<std::stop_token> SessionToken() const noexcept;

    /** [VerifiedEngineContext] Player attach notification received for this gameplay session. */
    [[nodiscard]] bool PlayerAttached() const noexcept
    {
        return playerAttached;
    }

    /** [VerifiedEngineContext] Gameplay Ready notification received. */
    [[nodiscard]] bool SessionReady() const noexcept
    {
        return sessionReady;
    }

    /** [VerifiedEngineContext] Inventory UI demand, independent of preview target lifetime. */
    [[nodiscard]] bool PreviewOpen() const noexcept
    {
        return previewDemand.has_value();
    }

    /** [VerifiedEngineContext] Separate relevance of open inventory demand. */
    [[nodiscard]] std::optional<std::stop_token> PreviewDemandToken() const noexcept;

    /** [VerifiedEngineContext] Current exact logical selection and its relevance token. */
    [[nodiscard]] std::optional<TargetSelection> Target(TargetContext context) const noexcept;

    /** [VerifiedEngineContext] True once the world EquipmentRight transition and
     * the empty right-hand slot agree, in either notification order. */
    [[nodiscard]] bool RightHandClear() const noexcept
    {
        const auto& world = owners[static_cast<std::size_t>(TargetContext::World)];
        return world.rightHandUnequipped && !world.selection;
    }

  private:
    struct Selection {
        ItemIdentifier item;
        bool visual = false;
        std::stop_source scope;
    };

    struct Owner {
        std::uint64_t id = 0;
        std::int32_t binding = 0;
        bool slotObserved = false;
        std::optional<Selection> selection;
        bool rightHandUnequipped = false;
    };

    void ResetSelection(Owner& owner) noexcept;
    [[nodiscard]] bool ApplyTarget(Owner& owner, const EngineNotification& event);

    std::int32_t epoch = 0;
    std::optional<std::stop_source> session;
    bool playerAttached = false;
    bool sessionReady = false;
    std::optional<std::stop_source> previewDemand;
    std::array<Owner, 2> owners{};
};

} // namespace SkinShaker
