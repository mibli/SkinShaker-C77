#include "LifecycleCoordinator.hpp"

#include <gtest/gtest.h>

namespace SkinShaker {
namespace {

using enum NotificationKind;
using enum TargetContext;

constexpr ItemIdentifier military{123, 1234, 1, 0, 0};
constexpr ItemIdentifier neon{123, 4321, 2, 0, 0};
constexpr ItemIdentifier previewMilitary{123, 1234, 1, 0, 1};
constexpr ItemIdentifier scope{321, 9876, 3, 0, 0};

EngineNotification Event(NotificationKind kind, std::int32_t epoch = 1,
                         TargetContext context = World, std::int32_t binding = 1,
                         std::uint64_t owner = 42, ItemIdentifier item = military,
                         ItemIdentifier part = {})
{
    return {kind, epoch, context, binding, owner, item, part};
}

std::stop_token Session(const LifecycleCoordinator& coordinator)
{
    const auto session = coordinator.SessionToken();
    EXPECT_TRUE(session.has_value());
    return session.value_or(std::stop_token{});
}

TargetSelection Selected(const LifecycleCoordinator& coordinator, TargetContext context)
{
    const auto selection = coordinator.Target(context);
    EXPECT_TRUE(selection.has_value());
    return selection.value_or(TargetSelection{0, {}, false, {}});
}

TEST(LifecycleCoordinatorTest, PregameDoesNotEnableGameplayAndNewEpochCancelsOldScopes)
{
    LifecycleCoordinator coordinator;
    EXPECT_TRUE(coordinator.Apply(Event(Pregame)));
    EXPECT_FALSE(coordinator.SessionToken());
    EXPECT_FALSE(coordinator.Apply(Event(PlayerAttached)));
    EXPECT_FALSE(coordinator.Apply(Event(OwnerBound)));

    EXPECT_TRUE(coordinator.Apply(Event(SessionBegin, 2)));
    ASSERT_TRUE(coordinator.SessionToken());
    const auto session = Session(coordinator);
    EXPECT_TRUE(coordinator.Apply(Event(OwnerBound, 2)));
    EXPECT_TRUE(coordinator.Apply(Event(SlotEquipped, 2)));
    ASSERT_TRUE(coordinator.Target(World));
    const auto target = Selected(coordinator, World).token;

    EXPECT_TRUE(coordinator.Apply(Event(SessionBegin, 3)));
    EXPECT_TRUE(session.stop_requested());
    EXPECT_TRUE(target.stop_requested());
    EXPECT_FALSE(coordinator.Apply(Event(SessionEnd, 2)));
    EXPECT_FALSE(coordinator.Apply(Event(OwnerBound, 2)));
    EXPECT_FALSE(coordinator.Apply(Event(SessionBegin, 2)));
    ASSERT_TRUE(coordinator.SessionToken());
    EXPECT_FALSE(Session(coordinator).stop_requested());
    EXPECT_TRUE(coordinator.Apply(Event(OwnerBound, 3)));
    EXPECT_TRUE(coordinator.Apply(Event(SlotEquipped, 3)));
    EXPECT_FALSE(Selected(coordinator, World).token.stop_requested());
}

TEST(LifecycleCoordinatorTest, AttachAndReadyAreIndependentOneShotSignals)
{
    LifecycleCoordinator coordinator;
    ASSERT_TRUE(coordinator.Apply(Event(SessionBegin)));
    EXPECT_TRUE(coordinator.Apply(Event(PlayerAttached)));
    EXPECT_TRUE(coordinator.PlayerAttached());
    EXPECT_FALSE(coordinator.SessionReady());
    EXPECT_FALSE(coordinator.Apply(Event(PlayerAttached)));
    EXPECT_TRUE(coordinator.Apply(Event(SessionReady)));
    EXPECT_TRUE(coordinator.SessionReady());
    EXPECT_FALSE(coordinator.Apply(Event(SessionReady)));
    EXPECT_TRUE(coordinator.Apply(Event(SessionEnd)));
    EXPECT_FALSE(coordinator.PlayerAttached());
    EXPECT_FALSE(coordinator.SessionReady());
    EXPECT_FALSE(coordinator.Apply(Event(SessionReady)));
}

TEST(LifecycleCoordinatorTest, ExactReplacementRejectsOldVisualAndUnequip)
{
    LifecycleCoordinator coordinator;
    ASSERT_TRUE(coordinator.Apply(Event(SessionBegin)));
    const auto session = Session(coordinator);
    ASSERT_TRUE(coordinator.Apply(Event(OwnerBound)));
    ASSERT_TRUE(coordinator.Apply(Event(SlotEquipped)));
    const auto old = Selected(coordinator, World).token;
    EXPECT_TRUE(coordinator.Apply(Event(SlotVisual)));
    EXPECT_TRUE(Selected(coordinator, World).visual);
    EXPECT_FALSE(coordinator.Apply(Event(SlotVisual)));
    EXPECT_TRUE(coordinator.Apply(Event(SlotEquipped, 1, World, 1, 42, neon)));
    EXPECT_TRUE(old.stop_requested());
    EXPECT_FALSE(coordinator.Apply(Event(SlotVisual)));
    EXPECT_FALSE(coordinator.Apply(Event(SlotUnequipped)));
    ASSERT_TRUE(coordinator.Target(World));
    EXPECT_EQ(Selected(coordinator, World).item, neon);
    EXPECT_FALSE(Selected(coordinator, World).visual);
    EXPECT_TRUE(coordinator.Apply(Event(SlotVisual, 1, World, 1, 42, neon)));

    const auto token = Selected(coordinator, World).token;
    EXPECT_TRUE(coordinator.Apply(Event(SlotUnequipped, 1, World, 1, 42, neon)));
    EXPECT_TRUE(token.stop_requested());
    EXPECT_FALSE(coordinator.Target(World));
    EXPECT_FALSE(coordinator.Apply(Event(SlotVisual, 1, World, 1, 42, neon)));
    EXPECT_EQ(Session(coordinator), session);
    EXPECT_FALSE(session.stop_requested());

    EXPECT_TRUE(coordinator.Apply(Event(SlotEquipped, 1, World, 1, 42, neon)));
    EXPECT_NE(Selected(coordinator, World).token, token);
    EXPECT_EQ(Session(coordinator), session);
    EXPECT_FALSE(session.stop_requested());
}

TEST(LifecycleCoordinatorTest, ReequipSameItemAfterVisualRenewsToken)
{
    LifecycleCoordinator coordinator;
    ASSERT_TRUE(coordinator.Apply(Event(SessionBegin)));
    ASSERT_TRUE(coordinator.Apply(Event(OwnerBound)));
    ASSERT_TRUE(coordinator.Apply(Event(SlotEquipped)));
    const auto initial = Selected(coordinator, World).token;
    EXPECT_FALSE(coordinator.Apply(Event(SlotEquipped)));
    EXPECT_FALSE(initial.stop_requested());
    EXPECT_TRUE(coordinator.Apply(Event(SlotVisual)));
    EXPECT_TRUE(coordinator.Apply(Event(SlotEquipped)));
    EXPECT_TRUE(initial.stop_requested());
    EXPECT_FALSE(Selected(coordinator, World).visual);
}

TEST(LifecycleCoordinatorTest, PreviewVisibilityDoesNotInvalidateRetainedAssemblySelection)
{
    LifecycleCoordinator coordinator;
    ASSERT_TRUE(coordinator.Apply(Event(SessionBegin)));
    ASSERT_TRUE(coordinator.Apply(Event(OwnerBound)));
    ASSERT_TRUE(coordinator.Apply(Event(SlotVisual)));
    ASSERT_TRUE(coordinator.Apply(Event(PreviewOpened)));
    const auto demandScope = coordinator.PreviewDemandToken();
    ASSERT_TRUE(demandScope);
    const auto demand = demandScope.value_or(std::stop_token{});
    EXPECT_TRUE(coordinator.Apply(Event(PreviewBindingOpportunity)));
    ASSERT_TRUE(coordinator.Apply(Event(OwnerBound, 1, Preview, 2, 43)));
    EXPECT_FALSE(coordinator.Apply(Event(PreviewBindingOpportunity)));
    ASSERT_TRUE(coordinator.Apply(Event(SlotSeeded, 1, Preview, 2, 43, previewMilitary)));
    const auto preview = Selected(coordinator, Preview).token;
    EXPECT_TRUE(Selected(coordinator, Preview).seeded);
    const auto world = Selected(coordinator, World).token;

    EXPECT_TRUE(coordinator.Apply(Event(PreviewClosed)));
    EXPECT_FALSE(coordinator.PreviewOpen());
    EXPECT_TRUE(demand.stop_requested());
    EXPECT_FALSE(coordinator.PreviewDemandToken());
    EXPECT_FALSE(preview.stop_requested());
    EXPECT_FALSE(world.stop_requested());
    EXPECT_TRUE(coordinator.Apply(Event(PreviewOpened)));
    const auto reopenedScope = coordinator.PreviewDemandToken();
    ASSERT_TRUE(reopenedScope);
    const auto reopened = reopenedScope.value_or(std::stop_token{});
    EXPECT_FALSE(reopened.stop_requested());
    EXPECT_NE(reopened, demand);
    EXPECT_EQ(Selected(coordinator, Preview).item, previewMilitary);
    EXPECT_FALSE(Selected(coordinator, Preview).visual);
    EXPECT_TRUE(coordinator.Apply(Event(SlotVisual, 1, Preview, 2, 43, previewMilitary)));
    EXPECT_FALSE(Selected(coordinator, Preview).seeded);
    EXPECT_FALSE(coordinator.Apply(Event(SlotUnequipped, 1, Preview, 2, 43, military)));
    EXPECT_FALSE(preview.stop_requested());
}

TEST(LifecycleCoordinatorTest, BindingIdentityRejectsLateCallbackForReusedOwner)
{
    LifecycleCoordinator coordinator;
    ASSERT_TRUE(coordinator.Apply(Event(SessionBegin)));
    ASSERT_TRUE(coordinator.Apply(Event(OwnerBound)));
    ASSERT_TRUE(coordinator.Apply(Event(SlotSeeded)));
    const auto old = Selected(coordinator, World).token;
    EXPECT_TRUE(coordinator.Apply(Event(OwnerBound, 1, World, 2)));
    EXPECT_TRUE(old.stop_requested());
    EXPECT_FALSE(coordinator.Apply(Event(OwnerUnbound)));
    EXPECT_FALSE(coordinator.Apply(Event(SlotEquipped)));
    EXPECT_TRUE(coordinator.Apply(Event(SlotEquipped, 1, World, 2)));
    const auto replacement = Selected(coordinator, World).token;
    EXPECT_TRUE(coordinator.Apply(Event(OwnerUnbound, 1, World, 2)));
    EXPECT_TRUE(replacement.stop_requested());
    EXPECT_FALSE(coordinator.Apply(Event(OwnerBound, 1, World, 2)));
    EXPECT_FALSE(coordinator.Target(World));
}

TEST(LifecycleCoordinatorTest, PartChangeCancelsOnlyMatchingTargetScope)
{
    LifecycleCoordinator coordinator;
    ASSERT_TRUE(coordinator.Apply(Event(SessionBegin)));
    ASSERT_TRUE(coordinator.Apply(Event(OwnerBound)));
    ASSERT_TRUE(coordinator.Apply(Event(SlotVisual)));
    ASSERT_TRUE(coordinator.Apply(Event(OwnerBound, 1, Preview, 2, 43)));
    ASSERT_TRUE(coordinator.Apply(Event(SlotSeeded, 1, Preview, 2, 43, previewMilitary)));
    const auto world = Selected(coordinator, World).token;
    const auto preview = Selected(coordinator, Preview).token;
    EXPECT_TRUE(coordinator.Apply(Event(PartRemoved, 1, World, 1, 42, neon, scope)));
    EXPECT_FALSE(world.stop_requested());
    EXPECT_TRUE(coordinator.Apply(Event(PartAdded, 1, World, 1, 42, military, scope)));
    EXPECT_TRUE(world.stop_requested());
    EXPECT_FALSE(preview.stop_requested());
    EXPECT_FALSE(Selected(coordinator, World).visual);
    EXPECT_FALSE(Selected(coordinator, World).token.stop_requested());
}

TEST(LifecycleCoordinatorTest, SeedNeverOverridesAnObservedSelectionOrResurrectsAnUnequippedItem)
{
    LifecycleCoordinator coordinator;
    ASSERT_TRUE(coordinator.Apply(Event(SessionBegin)));
    ASSERT_TRUE(coordinator.Apply(Event(OwnerBound)));
    EXPECT_TRUE(coordinator.Apply(Event(SlotEquipped, 1, World, 1, 42, neon)));
    EXPECT_FALSE(coordinator.Apply(Event(SlotSeeded)));
    EXPECT_EQ(Selected(coordinator, World).item, neon);
    EXPECT_TRUE(coordinator.Apply(Event(SlotUnequipped, 1, World, 1, 42, neon)));
    EXPECT_FALSE(coordinator.Apply(Event(SlotSeeded, 1, World, 1, 42, neon)));
}

TEST(LifecycleCoordinatorTest, CloseInvalidatesAllScopesAndDestructionIsSafe)
{
    std::stop_token session;
    std::stop_token world;
    std::stop_token preview;
    {
        LifecycleCoordinator coordinator;
        ASSERT_TRUE(coordinator.Apply(Event(SessionBegin)));
        ASSERT_TRUE(coordinator.Apply(Event(OwnerBound)));
        ASSERT_TRUE(coordinator.Apply(Event(SlotEquipped)));
        ASSERT_TRUE(coordinator.Apply(Event(OwnerBound, 1, Preview, 2, 43)));
        ASSERT_TRUE(coordinator.Apply(Event(SlotSeeded, 1, Preview, 2, 43, previewMilitary)));
        session = Session(coordinator);
        world = Selected(coordinator, World).token;
        preview = Selected(coordinator, Preview).token;
        coordinator.Close();
        EXPECT_TRUE(session.stop_requested());
        EXPECT_TRUE(world.stop_requested());
        EXPECT_TRUE(preview.stop_requested());
        EXPECT_FALSE(coordinator.SessionToken());
        coordinator.Close();
        EXPECT_FALSE(coordinator.Apply(Event(SlotEquipped)));

        ASSERT_TRUE(coordinator.Apply(Event(SessionBegin, 2)));
        ASSERT_TRUE(coordinator.Apply(Event(OwnerBound, 2)));
        ASSERT_TRUE(coordinator.Apply(Event(SlotEquipped, 2)));
        session = Session(coordinator);
        world = Selected(coordinator, World).token;
        EXPECT_FALSE(session.stop_requested());
        EXPECT_FALSE(world.stop_requested());
    }
    EXPECT_TRUE(session.stop_requested());
    EXPECT_TRUE(world.stop_requested());
    EXPECT_TRUE(preview.stop_requested());
}

} // namespace
} // namespace SkinShaker
