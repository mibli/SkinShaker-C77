#include "LifecycleCoordinator.hpp"

namespace SkinShaker {

LifecycleCoordinator::~LifecycleCoordinator()
{
    Close();
}

void LifecycleCoordinator::ResetSelection(Owner& owner) noexcept
{
    if (owner.selection) {
        owner.selection->scope.request_stop();
        owner.selection.reset();
    }
}

void LifecycleCoordinator::Close() noexcept
{
    if (session) {
        session->request_stop();
        session.reset();
    }

    for (auto& owner : owners) {
        ResetSelection(owner);
        owner = {};
    }

    playerAttached = false;
    sessionReady = false;
    if (previewDemand) {
        previewDemand->request_stop();
        previewDemand.reset();
    }
}

std::optional<std::stop_token> LifecycleCoordinator::SessionToken() const noexcept
{
    if (session) {
        return session->get_token();
    }

    return std::nullopt;
}

std::optional<std::stop_token> LifecycleCoordinator::PreviewDemandToken() const noexcept
{
    if (previewDemand) {
        return previewDemand->get_token();
    }

    return std::nullopt;
}

std::optional<TargetSelection> LifecycleCoordinator::Target(TargetContext context) const noexcept
{
    const auto& owner = owners[static_cast<std::size_t>(context)];

    if (owner.selection) {
        const auto& selection = *owner.selection;
        return TargetSelection{owner.id, selection.item, selection.visual,
                               selection.scope.get_token(), !owner.slotObserved};
    }

    return std::nullopt;
}

bool LifecycleCoordinator::Apply(const EngineNotification& event)
{
    using enum NotificationKind;

    if (event.kind == SessionBegin || event.kind == Pregame) {
        if (event.epoch <= epoch) {
            return false;
        }

        Close();
        epoch = event.epoch;

        if (event.kind == SessionBegin) {
            session.emplace();
        }

        return true;
    }

    if (!session || event.epoch != epoch) {
        return false;
    }

    switch (event.kind) {
    case SessionEnd:
        Close();
        return true;
    case PlayerAttached:
        if (playerAttached) {
            return false;
        }

        playerAttached = true;
        return true;
    case SessionReady:
        if (sessionReady) {
            return false;
        }

        sessionReady = true;
        return true;
    case PreviewOpened:
        if (previewDemand) {
            return false;
        }

        previewDemand.emplace();
        return true;
    case PreviewClosed:
        if (!previewDemand) {
            return false;
        }

        previewDemand->request_stop();
        previewDemand.reset();
        return true;
    case PreviewBindingOpportunity:
        return previewDemand.has_value() &&
               owners[static_cast<std::size_t>(TargetContext::Preview)].id == 0;
    default:
        return ApplyTarget(owners[static_cast<std::size_t>(event.context)], event);
    }
}

bool LifecycleCoordinator::ApplyTarget(Owner& owner, const EngineNotification& event)
{
    using enum NotificationKind;

    if (event.kind == OwnerBound) {
        if (event.binding <= owner.binding || event.owner == 0) {
            return false;
        }

        ResetSelection(owner);
        owner = Owner{event.owner, event.binding, false, {}};
        return true;
    }

    if (owner.id == 0 || event.owner != owner.id || event.binding != owner.binding) {
        return false;
    }

    if (event.kind == OwnerUnbound) {
        ResetSelection(owner);
        owner.id = 0;
        owner.slotObserved = false;
        owner.rightHandUnequipped = false;
        // Keep the last binding ID so a delayed bound notification cannot revive it.
        return true;
    }

    if (event.kind == RightHandUnequipped) {
        if (event.context != TargetContext::World || owner.rightHandUnequipped) {
            return false;
        }

        owner.rightHandUnequipped = true;
        return true;
    }

    if (event.item.record == 0) {
        return false;
    }

    const bool matches = owner.selection && owner.selection->item == event.item;

    switch (event.kind) {
    case SlotSeeded:
        if (owner.slotObserved || owner.selection) {
            return false;
        }

        owner.rightHandUnequipped = false;
        owner.selection.emplace(Selection{event.item, false, {}});
        return true;
    case SlotEquipped: {
        const bool seeded = !owner.slotObserved;
        owner.rightHandUnequipped = false;
        owner.slotObserved = true;

        if (matches && !owner.selection->visual) {
            return seeded;
        }

        ResetSelection(owner);
        owner.selection.emplace(Selection{event.item, false, {}});
        return true;
    }
    case SlotVisual:
        // A visual callback can establish the first observed selection. Once a slot
        // change was observed, never let a late visual callback resurrect an old item.
        if (!owner.selection && !owner.slotObserved) {
            owner.rightHandUnequipped = false;
            owner.selection.emplace(Selection{event.item, true, {}});
            owner.slotObserved = true;
            return true;
        }

        if (!matches || owner.selection->visual) {
            return false;
        }

        owner.rightHandUnequipped = false;
        owner.selection->visual = true;
        owner.slotObserved = true;
        return true;
    case SlotUnequipped:
        owner.slotObserved = true;

        if (!matches) {
            return false;
        }

        ResetSelection(owner);
        return true;
    case PartAdded:
    case PartRemoved:
        if (event.part.record == 0) {
            return false;
        }

        if (matches) {
            ResetSelection(owner);
            owner.selection.emplace(Selection{event.item, false, {}});
        }

        // Even an unmounted item's composition changed. Do not equate it with a
        // preview item or unrelated target; future consumer policy owns that relation.
        return true;
    default:
        return false;
    }
}

} // namespace SkinShaker
