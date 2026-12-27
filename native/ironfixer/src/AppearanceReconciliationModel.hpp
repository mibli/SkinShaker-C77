#pragma once

#include <ironfixer/AppearanceComparison.hpp>
#include <ironfixer/ComponentDescriptorValues.hpp>

#include <span>
#include <type_traits>
#include <utility>

#include <algorithm>

namespace IronFixer::Detail {

inline bool IsExact(const auto& key)
{
    return static_cast<std::uint64_t>(key.provider) != 0 &&
           static_cast<std::uint64_t>(key.definition) != 0;
}

inline bool IsCandidate(const auto& left, const auto& right, bool allowResourceReplacement)
{
    if (static_cast<std::uint64_t>(left.type) == 0 || static_cast<std::uint64_t>(left.name) == 0 ||
        left.type != right.type || left.name != right.name ||
        left.mesh.has_value() != right.mesh.has_value()) {
        return false;
    }

    return !left.mesh || (static_cast<std::uint64_t>(left.mesh->mesh) != 0 &&
                          static_cast<std::uint64_t>(right.mesh->mesh) != 0 &&
                          (allowResourceReplacement || left.mesh->mesh == right.mesh->mesh));
}

inline ComponentDifference CompareValues(const auto& left, const auto& right)
{
    // Candidate pairing established type, name and mesh presence. Resource differences
    // are possible only with explicit opt-in. The exact
    // requested group keys represent provenance, not a field to rewrite in live components.
    if (left.placement != right.placement || left.skinning != right.skinning ||
        left.mesh.has_value() != right.mesh.has_value()) {
        return ComponentDifference::OtherFields;
    }

    const bool enabled = left.enabled != right.enabled;
    const bool mask = left.mesh && right.mesh && left.mesh->chunkMask != right.mesh->chunkMask;
    const bool appearance =
        left.mesh && right.mesh && left.mesh->appearance != right.mesh->appearance;
    if (left.mesh && right.mesh && left.mesh->mesh != right.mesh->mesh) {
        if (!left.enabled) {
            return ComponentDifference::OtherFields;
        }

        if (enabled || appearance) {
            return ComponentDifference::MeshResourceAndVisualFields;
        }

        return mask ? ComponentDifference::MeshResourceAndChunkMask
                    : ComponentDifference::MeshResourceOnly;
    }

    if (static_cast<int>(enabled) + static_cast<int>(mask) + static_cast<int>(appearance) > 1) {
        return ComponentDifference::CombinedVisualFields;
    }

    if (enabled) {
        return left.mesh ? ComponentDifference::EnabledOnly : ComponentDifference::OtherFields;
    }

    if (mask) {
        return ComponentDifference::ChunkMaskOnly;
    }

    if (appearance) {
        return ComponentDifference::MeshAppearanceOnly;
    }

    return ComponentDifference::EqualValues;
}

inline bool ValidGroup(const auto& components, const auto& group)
{
    std::vector<std::size_t> expected;

    for (std::size_t index = 0; index < components.size(); ++index) {
        const auto& descriptor = components[index].descriptor;
        if (descriptor.appearancePath == group.provider &&
            descriptor.appearanceName == group.definition) {
            expected.push_back(index);
        }
    }

    return !expected.empty() && std::ranges::is_permutation(expected, group.componentIndices);
}

inline void CompareOccurrences(const auto& components, const auto& group, const auto& desired,
                               AppearanceGroupComparison& comparison, bool allowResourceReplacement)
{
    std::vector<std::size_t> currentCounts(group.componentIndices.size(), 0);
    std::vector<std::size_t> desiredCounts(desired.size(), 0);
    std::vector<std::size_t> candidates(group.componentIndices.size(), 0);
    std::vector<bool> pairedDesired(desired.size(), false);

    // Keep both sides' multiplicity; a candidate is pairable only when it is unique on both.
    for (std::size_t source = 0; source < group.componentIndices.size(); ++source) {
        const auto& descriptor = components[group.componentIndices[source]].descriptor;

        for (std::size_t target = 0; target < desired.size(); ++target) {
            const auto& candidate = desired[target];
            const bool exact = IsCandidate(descriptor, candidate, false);
            const bool resourceCandidate =
                allowResourceReplacement && !exact && descriptor.mesh && candidate.mesh &&
                IsCandidate(descriptor, candidate, true) &&
                std::ranges::count_if(group.componentIndices,
                                      [&](auto index) {
                                          return IsCandidate(components[index].descriptor,
                                                             candidate, true);
                                      }) == 1 &&
                std::ranges::count_if(desired, [&](const auto& entry) {
                    return IsCandidate(descriptor, entry, true);
                }) == 1;
            if (exact || resourceCandidate) {
                ++currentCounts[source];
                ++desiredCounts[target];
                candidates[source] = target;
            }
        }
    }

    for (std::size_t source = 0; source < group.componentIndices.size(); ++source) {
        const auto index = group.componentIndices[source];
        const auto target = candidates[source];

        if (currentCounts[source] == 0) {
            comparison.unmatchedCurrent.push_back(index);
        } else if (currentCounts[source] == 1 && desiredCounts[target] == 1) {
            comparison.pairs.push_back(
                {index, target, CompareValues(components[index].descriptor, desired[target])});
            pairedDesired[target] = true;
        } else {
            comparison.ambiguousCurrent.push_back(index);
        }
    }

    for (std::size_t target = 0; target < desired.size(); ++target) {
        if (desiredCounts[target] == 0) {
            comparison.unmatchedDesired.push_back(target);
        } else if (!pairedDesired[target]) {
            comparison.ambiguousDesired.push_back(target);
        }
    }
}

inline AppearanceGroupComparison CompareGroup(const auto& components, const auto& groups,
                                              const auto& targets, const auto& target)
{
    AppearanceGroupComparison comparison{};
    if (!IsExact(target.current) || !IsExact(target.desired)) {
        comparison.status = ReconciliationGroupStatus::InvalidKey;
        return comparison;
    }

    const auto group = std::ranges::find_if(groups, [&](const auto& observed) {
        return observed.provider == target.current.provider &&
               observed.definition == target.current.definition;
    });

    if (group == groups.end()) {
        comparison.status = ReconciliationGroupStatus::SourceNotObserved;
        return comparison;
    }

    comparison.observedGroupIndex = static_cast<std::size_t>(group - groups.begin());
    if (std::ranges::count_if(groups,
                              [&](const auto& observed) {
                                  return observed.provider == target.current.provider &&
                                         observed.definition == target.current.definition;
                              }) != 1 ||
        !ValidGroup(components, *group)) {
        comparison.status = ReconciliationGroupStatus::InvalidObservation;
        return comparison;
    }

    if (std::ranges::count_if(
            targets, [&](const auto& entry) { return entry.current == target.current; }) != 1) {
        comparison.status = ReconciliationGroupStatus::ConflictingTargets;
        return comparison;
    }

    if (target.current.provider != target.desired.provider) {
        comparison.status = ReconciliationGroupStatus::DifferentProvider;
        return comparison;
    }

    if (std::ranges::any_of(group->componentIndices, [&](auto index) {
            return components[index].ownership != ComponentOwnership::Assembly;
        })) {
        comparison.status = ReconciliationGroupStatus::OwnershipMismatch;
        return comparison;
    }

    if (!target.components) {
        comparison.status = ReconciliationGroupStatus::NeedsDescriptors;
        return comparison;
    }

    comparison.status = ReconciliationGroupStatus::Compared;
    CompareOccurrences(components, *group, *target.components, comparison,
                       target.allowMeshResourceReplacement);

    return comparison;
}

/** Compare the observed value spans; production and host tests instantiate the same rules.
 * The SDK-facing wrapper retains the contextual identity separately.
 */
template <class Occurrence, class Group, class Target>
auto CompareAppearanceGroups(std::span<const Occurrence> components, std::span<const Group> groups,
                             std::span<const Target> targets)
{
    using Key = std::remove_cvref_t<decltype(std::declval<Target>().current)>;
    AppearanceComparisonValues<Key> result;
    std::vector<bool> compared(components.size(), false);
    result.comparisons.reserve(targets.size());

    for (const auto& target : targets) {
        auto comparison = CompareGroup(components, groups, targets, target);
        if (comparison.status == ReconciliationGroupStatus::Compared &&
            comparison.observedGroupIndex) {
            for (const auto index : groups[*comparison.observedGroupIndex].componentIndices) {
                compared[index] = true;
            }
        } else if (comparison.status == ReconciliationGroupStatus::NeedsDescriptors &&
                   std::ranges::find(result.neededDefinitions, target.desired) ==
                       result.neededDefinitions.end()) {
            result.neededDefinitions.push_back(target.desired);
        }

        result.comparisons.push_back(std::move(comparison));
    }

    for (std::size_t index = 0; index < compared.size(); ++index) {
        if (!compared[index]) {
            result.preservedCurrent.push_back(index);
        }
    }

    return result;
}

} // namespace IronFixer::Detail
