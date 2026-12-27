#include "../src/AppearanceReconciliationModel.hpp"

#include <gtest/gtest.h>

#include <array>

namespace IronFixer {
namespace {

// Host tests use the shared descriptor layout with opaque value IDs, not SDK/engine mocks.
using Descriptor = Detail::ComponentDescriptorValues<std::uint64_t, std::uint64_t>;
using Mesh = Detail::MeshDescriptorValues<std::uint64_t, std::uint64_t>;
using Binding = Detail::BindingDescriptorValues<std::uint64_t>;
using Placement = Detail::PlacementDescriptorValues<std::uint64_t>;
using Status = ReconciliationGroupStatus;
using Difference = ComponentDifference;

struct Key {
    std::uint64_t provider;
    std::uint64_t definition;
    bool operator==(const Key&) const = default;
};

struct Occurrence {
    ComponentOwnership ownership;
    Descriptor descriptor;
};

struct Group {
    std::uint64_t provider;
    std::uint64_t definition;
    std::vector<std::size_t> componentIndices;
};

struct Target {
    Key current;
    Key desired;
    std::optional<std::vector<Descriptor>> components;
    bool allowMeshResourceReplacement = false;
};

Descriptor MakeComponent(Key key, std::uint64_t name)
{
    return {1,    name,          key.provider, key.definition,
            true, Mesh{5, 6, 7}, Placement{},  Binding{2, 3, true, {}, {}, {}, {}}};
}

class AppearanceReconciliationTest : public testing::Test {
  protected:
    const Key source{1, 2};
    const Key desired{1, 3};
    const Key unrelated{4, 2};
    const Key unstamped{0, 0};

    std::vector<Occurrence> components{{ComponentOwnership::Assembly, MakeComponent(source, 1)},
                                       {ComponentOwnership::Assembly, MakeComponent(source, 2)},
                                       {ComponentOwnership::Assembly, MakeComponent(unrelated, 1)},
                                       {ComponentOwnership::Assembly, MakeComponent(unstamped, 1)}};
    std::vector<Group> groups{{1, 2, {0, 1}}, {4, 2, {2}}, {0, 0, {3}}};
    Target target{source, desired,
                  std::vector<Descriptor>{components[0].descriptor, components[1].descriptor}};

    auto Compare(std::span<const Target> targets) const
    {
        return Detail::CompareAppearanceGroups(std::span<const Occurrence>(components),
                                               std::span<const Group>(groups), targets);
    }

    auto CompareOne() const
    {
        return Compare(std::span<const Target>(&target, 1));
    }
};

TEST_F(AppearanceReconciliationTest, NoTargetsPreservesAllOccurrences)
{
    const auto result = Compare({});
    EXPECT_TRUE(result.comparisons.empty());
    EXPECT_TRUE(result.neededDefinitions.empty());
    EXPECT_EQ(result.preservedCurrent, (std::vector<std::size_t>{0, 1, 2, 3}));
}

TEST_F(AppearanceReconciliationTest, ExplicitGroupPairsByValuesNotOrderOrSourceStamp)
{
    std::vector<Descriptor> values{components[0].descriptor, components[1].descriptor};
    std::swap(values[0], values[1]);
    values[0].appearanceName = desired.definition;
    values[1].appearanceName = 0;
    target.components = values;
    const auto result = CompareOne();
    ASSERT_EQ(result.comparisons.size(), 1U);
    const auto& group = result.comparisons.front();
    EXPECT_EQ(group.status, Status::Compared);
    EXPECT_EQ(group.observedGroupIndex, 0U);
    ASSERT_EQ(group.pairs.size(), 2U);
    EXPECT_EQ(group.pairs[0].currentIndex, 0U);
    EXPECT_EQ(group.pairs[0].desiredIndex, 1U);
    EXPECT_EQ(group.pairs[1].currentIndex, 1U);
    EXPECT_EQ(group.pairs[1].desiredIndex, 0U);
    EXPECT_EQ(group.pairs[0].difference, Difference::EqualValues);
    EXPECT_EQ(group.pairs[1].difference, Difference::EqualValues);
    EXPECT_EQ(result.preservedCurrent, (std::vector<std::size_t>{2, 3}));
}

TEST_F(AppearanceReconciliationTest, MaterialOnlyDifferenceRequiresEqualOtherCapturedFields)
{
    std::vector<Descriptor> values{components[0].descriptor, components[1].descriptor};
    values[0].mesh = Mesh{5, 42, 7};
    target.components = values;
    const auto material = CompareOne();
    ASSERT_EQ(material.comparisons[0].pairs.size(), 2U);
    EXPECT_EQ(material.comparisons[0].pairs[0].difference, Difference::MeshAppearanceOnly);
    EXPECT_EQ(material.comparisons[0].pairs[1].difference, Difference::EqualValues);

    values[0].mesh = Mesh{5, 42, 6};
    target.components = values;
    const auto combined = CompareOne();
    EXPECT_EQ(combined.comparisons[0].pairs[0].difference, Difference::CombinedVisualFields);

    values[0].enabled = false;
    target.components = values;
    const auto allThree = CompareOne();
    EXPECT_EQ(allThree.comparisons[0].pairs[0].difference, Difference::CombinedVisualFields);
    Placement shifted{};
    shifted.positionBits[0] = 1;
    values[0].placement = shifted;
    target.components = values;
    const auto structuralWithVisual = CompareOne();
    EXPECT_EQ(structuralWithVisual.comparisons[0].pairs[0].difference, Difference::OtherFields);
    values[0].placement = components[0].descriptor.placement;

    values[0].mesh = Mesh{5, 6, 0};
    target.components = values;
    const auto maskToggle = CompareOne();
    EXPECT_EQ(maskToggle.comparisons[0].pairs[0].difference, Difference::CombinedVisualFields);
    values[0].enabled = true;

    values[0].mesh = Mesh{5, 6, 6};
    target.components = values;
    const auto mask = CompareOne();
    ASSERT_EQ(mask.comparisons[0].pairs.size(), 2U);
    EXPECT_EQ(mask.comparisons[0].pairs[0].difference, Difference::ChunkMaskOnly);

    values[0].mesh = Mesh{5, 42, 7};
    Placement moved{};
    moved.positionBits[0] = 1;
    values[0].placement = moved;
    target.components = values;
    const auto placement = CompareOne();
    EXPECT_EQ(placement.comparisons[0].pairs[0].difference, Difference::OtherFields);

    values[0].placement = components[0].descriptor.placement;
    values[0].skinning = Binding{2, 3, true, {}, {1}, {}, {}};
    target.components = values;
    const auto skinning = CompareOne();
    EXPECT_EQ(skinning.comparisons[0].pairs[0].difference, Difference::OtherFields);

    values[0].skinning = components[0].descriptor.skinning;
    values[0].mesh = components[0].descriptor.mesh;
    values[0].enabled = false;
    target.components = values;
    const auto enabled = CompareOne();
    EXPECT_EQ(enabled.comparisons[0].pairs[0].difference, Difference::EnabledOnly);
}

TEST_F(AppearanceReconciliationTest, ResourceAndMaskPairRequiresExplicitOptIn)
{
    std::vector<Descriptor> values{components[0].descriptor, components[1].descriptor};
    values[0].mesh = Mesh{42, 6, 0};
    target.components = values;
    const auto notAdmitted = CompareOne();
    ASSERT_EQ(notAdmitted.comparisons[0].pairs.size(), 1U);
    EXPECT_EQ(notAdmitted.comparisons[0].unmatchedCurrent, (std::vector<std::size_t>{0}));

    target.allowMeshResourceReplacement = true;
    const auto mixed = CompareOne();
    ASSERT_EQ(mixed.comparisons[0].pairs.size(), 2U);
    EXPECT_EQ(mixed.comparisons[0].pairs[0].difference, Difference::MeshResourceAndChunkMask);
    EXPECT_EQ(mixed.comparisons[0].pairs[1].difference, Difference::EqualValues);
    EXPECT_TRUE(mixed.comparisons[0].unmatchedCurrent.empty());
    EXPECT_TRUE(mixed.comparisons[0].unmatchedDesired.empty());

    values[0].mesh = Mesh{42, 6, 7};
    target.components = values;
    const auto resource = CompareOne();
    EXPECT_EQ(resource.comparisons[0].pairs[0].difference, Difference::MeshResourceOnly);
}

// MGB test 1: one resource+mask pair, one material pair and one enabled pair
// in three distinct provider groups. Only the read-only classification is tested.
TEST_F(AppearanceReconciliationTest, MixedVisualChangesAcrossExplicitGroups)
{
    const Key emptyMagazine{8, 2};
    components.push_back({ComponentOwnership::Assembly, MakeComponent(emptyMagazine, 3)});
    groups.push_back({emptyMagazine.provider, emptyMagazine.definition, {4}});

    auto decal = components[0].descriptor;
    decal.mesh = Mesh{42, 6, 0};
    auto magazine = components[2].descriptor;
    magazine.mesh = Mesh{5, 42, 7};
    auto empty = components[4].descriptor;
    empty.enabled = false;

    const std::array targets{
        Target{source, source, std::vector<Descriptor>{decal, components[1].descriptor}, true},
        Target{unrelated, unrelated, std::vector<Descriptor>{magazine}},
        Target{emptyMagazine, emptyMagazine, std::vector<Descriptor>{empty}}};
    const auto result = Compare(targets);

    ASSERT_EQ(result.comparisons.size(), 3U);
    for (const auto& group : result.comparisons) {
        EXPECT_EQ(group.status, Status::Compared);
        EXPECT_TRUE(group.unmatchedCurrent.empty());
        EXPECT_TRUE(group.unmatchedDesired.empty());
        EXPECT_TRUE(group.ambiguousCurrent.empty());
        EXPECT_TRUE(group.ambiguousDesired.empty());
        ASSERT_FALSE(group.pairs.empty());
    }

    EXPECT_EQ(result.comparisons[0].pairs[0].difference, Difference::MeshResourceAndChunkMask);
    EXPECT_EQ(result.comparisons[1].pairs[0].difference, Difference::MeshAppearanceOnly);
    EXPECT_EQ(result.comparisons[2].pairs[0].difference, Difference::EnabledOnly);
    EXPECT_EQ(result.preservedCurrent, (std::vector<std::size_t>{3}));
    EXPECT_TRUE(result.neededDefinitions.empty());
}

TEST_F(AppearanceReconciliationTest, DistinguishesAbsentDescriptorsFromExplicitEmpty)
{
    target.components.reset();
    const auto missing = CompareOne();
    EXPECT_EQ(missing.comparisons[0].status, Status::NeedsDescriptors);
    EXPECT_EQ(missing.neededDefinitions, (std::vector<Key>{desired}));
    EXPECT_EQ(missing.preservedCurrent, (std::vector<std::size_t>{0, 1, 2, 3}));

    target.components = std::vector<Descriptor>{};
    const auto empty = CompareOne();
    EXPECT_EQ(empty.comparisons[0].status, Status::Compared);
    EXPECT_EQ(empty.comparisons[0].unmatchedCurrent, (std::vector<std::size_t>{0, 1}));
    EXPECT_TRUE(empty.comparisons[0].unmatchedDesired.empty());
    EXPECT_TRUE(empty.neededDefinitions.empty());
    EXPECT_EQ(empty.preservedCurrent, (std::vector<std::size_t>{2, 3}));
}

TEST_F(AppearanceReconciliationTest, DuplicateDesiredRetainsBothCandidates)
{
    std::vector<Descriptor> values{components[0].descriptor, components[1].descriptor};
    values.push_back(values[0]);
    target.components = values;
    const auto result = CompareOne();
    const auto& group = result.comparisons[0];
    ASSERT_EQ(group.pairs.size(), 1U);
    EXPECT_EQ(group.pairs[0].currentIndex, 1U);
    EXPECT_EQ(group.ambiguousCurrent, (std::vector<std::size_t>{0}));
    EXPECT_EQ(group.ambiguousDesired, (std::vector<std::size_t>{0, 2}));
    EXPECT_TRUE(group.unmatchedCurrent.empty());
    EXPECT_TRUE(group.unmatchedDesired.empty());
}

TEST_F(AppearanceReconciliationTest, DuplicateCurrentRetainsBothCandidates)
{
    components.push_back(components[0]);
    groups[0].componentIndices.push_back(4);
    const auto result = CompareOne();
    const auto& group = result.comparisons[0];
    ASSERT_EQ(group.pairs.size(), 1U);
    EXPECT_EQ(group.pairs[0].currentIndex, 1U);
    EXPECT_EQ(group.ambiguousCurrent, (std::vector<std::size_t>{0, 4}));
    EXPECT_EQ(group.ambiguousDesired, (std::vector<std::size_t>{0}));
    EXPECT_TRUE(group.unmatchedCurrent.empty());
    EXPECT_TRUE(group.unmatchedDesired.empty());
}

TEST_F(AppearanceReconciliationTest, UnmatchedNameOrMeshIsNotAssignedByOrder)
{
    std::vector<Descriptor> values{components[0].descriptor, components[1].descriptor};
    values[0].name = 99;
    values[1].mesh = Mesh{99, 6, 7};
    target.components = values;
    const auto result = CompareOne();
    const auto& group = result.comparisons[0];
    EXPECT_TRUE(group.pairs.empty());
    EXPECT_EQ(group.unmatchedCurrent, (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(group.unmatchedDesired, (std::vector<std::size_t>{0, 1}));
    EXPECT_TRUE(group.ambiguousCurrent.empty());
    EXPECT_TRUE(group.ambiguousDesired.empty());
}

TEST_F(AppearanceReconciliationTest, ConflictingRequestsAreBothBlocked)
{
    const std::array targets{target, target};
    const auto result = Compare(targets);
    ASSERT_EQ(result.comparisons.size(), 2U);
    EXPECT_EQ(result.comparisons[0].status, Status::ConflictingTargets);
    EXPECT_EQ(result.comparisons[1].status, Status::ConflictingTargets);
    EXPECT_EQ(result.preservedCurrent, (std::vector<std::size_t>{0, 1, 2, 3}));
    EXPECT_TRUE(result.neededDefinitions.empty());
}

TEST_F(AppearanceReconciliationTest, DifferentProviderIsNotAnImplicitTransfer)
{
    target.desired = unrelated;
    const auto result = CompareOne();
    EXPECT_EQ(result.comparisons[0].status, Status::DifferentProvider);
    EXPECT_EQ(result.preservedCurrent, (std::vector<std::size_t>{0, 1, 2, 3}));
    EXPECT_TRUE(result.neededDefinitions.empty());
}

TEST_F(AppearanceReconciliationTest, OwnershipMismatchBlocksWholeGroup)
{
    components[0].ownership = ComponentOwnership::Other;
    const auto result = CompareOne();
    EXPECT_EQ(result.comparisons[0].status, Status::OwnershipMismatch);
    EXPECT_EQ(result.preservedCurrent, (std::vector<std::size_t>{0, 1, 2, 3}));
    EXPECT_TRUE(result.comparisons[0].pairs.empty());
}

TEST_F(AppearanceReconciliationTest, AbsentSourceDoesNotRequestDesiredDefinition)
{
    target.current.definition = 99;
    target.components.reset();
    const auto result = CompareOne();
    EXPECT_EQ(result.comparisons[0].status, Status::SourceNotObserved);
    EXPECT_FALSE(result.comparisons[0].observedGroupIndex.has_value());
    EXPECT_EQ(result.preservedCurrent, (std::vector<std::size_t>{0, 1, 2, 3}));
    EXPECT_TRUE(result.neededDefinitions.empty());
}

} // namespace
} // namespace IronFixer
