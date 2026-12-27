#include "AppearanceReconciliationModel.hpp"

#include <ironfixer/AppearanceReconciliation.hpp>

#include <algorithm>

namespace IronFixer {

AppearanceReconciliation ReconcileAppearance(const ResolvedLiveAppearance& current,
                                             std::span<const AppearanceGroupTarget> targets)
{
    auto values = Detail::CompareAppearanceGroups(
        std::span<const LiveComponentOccurrence>(current.assembly.components),
        std::span<const ObservedAppearanceGroup>(current.groups), targets);
    return {current.assembly.identity, std::move(values.preservedCurrent),
            std::move(values.comparisons), std::move(values.neededDefinitions)};
}

namespace {

// [Temporary] All names and bindings are copied descriptor values, never runtime objects.
using DescriptorRefs = std::vector<const ComponentDescriptor*>;

struct NameReference {
    std::optional<std::size_t> index;
    bool ambiguous = false;
};

NameReference FindReference(const DescriptorRefs& scope, RED4ext::CName name)
{
    NameReference result;
    if (name.IsNone()) {
        return result;
    }

    for (std::size_t index = 0; index < scope.size(); ++index) {
        if (!scope[index] || scope[index]->name != name) {
            continue;
        }

        if (result.index) {
            return {{}, true};
        }

        result.index = index;
    }

    return result;
}

const std::optional<BindingDescriptor>& Parent(const ComponentDescriptor& descriptor)
{
    static const std::optional<BindingDescriptor> absent;
    return descriptor.placement ? descriptor.placement->parent : absent;
}

bool SameBindingMetadata(const BindingDescriptor& left, const BindingDescriptor& right)
{
    return left.type == right.type && left.enabled == right.enabled && left.slot == right.slot &&
           left.hardTags == right.hardTags && left.softTags == right.softTags &&
           left.excludedTags == right.excludedTags;
}

CrossNameBindingEvidence InspectBinding(const std::optional<BindingDescriptor>& current,
                                        const std::optional<BindingDescriptor>& desired,
                                        const DescriptorRefs& currentScope,
                                        const DescriptorRefs& desiredScope,
                                        const AppearanceGroupComparison& comparison,
                                        std::span<const CrossNameCandidate> candidates)
{
    if (!current || !desired) {
        return {current.has_value() == desired.has_value() ? CrossNameReference::Neither
                                                           : CrossNameReference::OneSided,
                false};
    }

    const bool metadataEqual = SameBindingMetadata(*current, *desired);
    const auto left = FindReference(currentScope, current->name);
    const auto right = FindReference(desiredScope, desired->name);
    if (left.ambiguous || right.ambiguous) {
        return {CrossNameReference::Ambiguous, metadataEqual};
    }

    if (left.index && right.index) {
        const auto matches = [&](const auto& pair) {
            return pair.currentIndex == *left.index && pair.desiredIndex == *right.index;
        };

        if (std::ranges::any_of(comparison.pairs, matches)) {
            return {CrossNameReference::ExactPair, metadataEqual};
        }

        if (std::ranges::any_of(candidates, matches)) {
            return {CrossNameReference::CandidatePair, metadataEqual};
        }
    }

    return {current->name == desired->name ? CrossNameReference::SameName
                                           : CrossNameReference::Different,
            metadataEqual};
}

std::size_t ChildCount(const DescriptorRefs& scope, std::size_t parentIndex)
{
    const auto name = scope[parentIndex]->name;
    const auto resolved = FindReference(scope, name);
    if (resolved.index != parentIndex) {
        return 0;
    }

    return static_cast<std::size_t>(std::ranges::count_if(scope, [&](const auto* child) {
        return child && Parent(*child) && Parent(*child)->name == name;
    }));
}

CrossNameGroupEvidence InspectGroup(const ResolvedAppearanceReconciliation& resolved,
                                    std::size_t groupIndex)
{
    CrossNameGroupEvidence result{CrossNameStatus::NotCompared, {}, {}, {}};
    const auto& group = resolved.comparison.comparisons[groupIndex];
    const auto& target = resolved.targets[groupIndex];
    if (group.status != ReconciliationGroupStatus::Compared || !group.observedGroupIndex ||
        !target.components || !resolved.observation) {
        return result;
    }

    constexpr std::size_t maximumCandidateCombinations = 256;
    if (!group.unmatchedCurrent.empty() &&
        group.unmatchedDesired.size() >
            maximumCandidateCombinations / group.unmatchedCurrent.size()) {
        result.status = CrossNameStatus::LimitExceeded;
        return result;
    }

    const auto& observed = *resolved.observation;
    DescriptorRefs currentScope(observed.assembly.components.size(), nullptr);
    for (auto index : observed.groups[*group.observedGroupIndex].componentIndices) {
        currentScope[index] = &observed.assembly.components[index].descriptor;
    }

    DescriptorRefs desiredScope;
    desiredScope.reserve(target.components->size());
    for (const auto& descriptor : *target.components) {
        desiredScope.push_back(&descriptor);
    }

    result.status = CrossNameStatus::Enumerated;
    for (auto currentIndex : group.unmatchedCurrent) {
        const auto& current = *currentScope[currentIndex];
        for (auto desiredIndex : group.unmatchedDesired) {
            const auto& desired = *desiredScope[desiredIndex];
            if (current.name.IsNone() || desired.name.IsNone() || current.name == desired.name ||
                current.type != desired.type ||
                current.mesh.has_value() != desired.mesh.has_value()) {
                continue;
            }

            const bool meshes = current.mesh && desired.mesh;
            const bool samePose =
                current.placement && desired.placement &&
                current.placement->positionBits == desired.placement->positionBits &&
                current.placement->rotation == desired.placement->rotation;
            result.candidates.push_back(
                {currentIndex,
                 desiredIndex,
                 0,
                 0,
                 meshes && current.mesh->mesh == desired.mesh->mesh,
                 meshes && current.mesh->appearance == desired.mesh->appearance,
                 meshes && current.mesh->chunkMask == desired.mesh->chunkMask,
                 current.enabled == desired.enabled,
                 samePose,
                 {},
                 {},
                 0,
                 0});
        }
    }

    // The full candidate graph exists before inspecting links. Do not resolve a tie by order,
    // and do not treat a link to another tentative edge as an established correspondence.
    for (auto& candidate : result.candidates) {
        const auto& current = *currentScope[candidate.currentIndex];
        const auto& desired = *desiredScope[candidate.desiredIndex];
        candidate.currentOptions = static_cast<std::size_t>(std::ranges::count(
            result.candidates, candidate.currentIndex, &CrossNameCandidate::currentIndex));
        candidate.desiredOptions = static_cast<std::size_t>(std::ranges::count(
            result.candidates, candidate.desiredIndex, &CrossNameCandidate::desiredIndex));
        candidate.parent = InspectBinding(Parent(current), Parent(desired), currentScope,
                                          desiredScope, group, result.candidates);
        candidate.skinning = InspectBinding(current.skinning, desired.skinning, currentScope,
                                            desiredScope, group, result.candidates);
        candidate.currentChildren = ChildCount(currentScope, candidate.currentIndex);
        candidate.desiredChildren = ChildCount(desiredScope, candidate.desiredIndex);
    }

    for (auto index : group.unmatchedCurrent) {
        if (std::ranges::find(result.candidates, index, &CrossNameCandidate::currentIndex) ==
            result.candidates.end()) {
            result.currentWithoutCandidates.push_back(index);
        }
    }

    for (auto index : group.unmatchedDesired) {
        if (std::ranges::find(result.candidates, index, &CrossNameCandidate::desiredIndex) ==
            result.candidates.end()) {
            result.desiredWithoutCandidates.push_back(index);
        }
    }

    return result;
}

} // namespace

std::vector<CrossNameGroupEvidence>
InspectCrossNameCandidates(const ResolvedAppearanceReconciliation& resolved)
{
    std::vector<CrossNameGroupEvidence> evidence;
    if (resolved.comparison.comparisons.size() != resolved.targets.size()) {
        return evidence;
    }

    evidence.reserve(resolved.targets.size());
    for (std::size_t index = 0; index < resolved.targets.size(); ++index) {
        evidence.push_back(InspectGroup(resolved, index));
    }

    return evidence;
}

namespace {

using Context = AppearanceReconciliationPipeline::Context;
using Step = StageResult<AppearanceReconciliationFailure>;

template <class Error> Step Fail(Error error)
{
    return StageFailure<AppearanceReconciliationFailure>{std::move(error)};
}

Step CompareTargets(Context& context)
{
    auto& payload = context.GetPayload();
    if (!payload.observation) {
        return Fail(ReconciliationRecipeError::MissingObservation);
    }

    payload.comparison = ReconcileAppearance(*payload.observation, payload.targets);
    return Advance{};
}

Step ResolveMissing(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                    const PostNativeTask& native, std::size_t index)
{
    const auto& comparison = context.GetPayload().comparison;
    if (!comparison) {
        return PipelineError::InvalidStageResult;
    }

    if (index >= comparison->neededDefinitions.size()) {
        return Advance{};
    }

    const auto key = comparison->neededDefinitions[index];
    return context.Await<AppearancePackageResult>(
        MakeAppearancePackageRequest(factory, native, key),
        [factory, native, key, index](Context& resumed, AppearancePackageResult result) -> Step {
            if (const auto* error = std::get_if<NativeRequestError>(&result)) {
                return Fail(*error);
            }

            auto& read = std::get<AppearancePackageRead>(result);
            if (const auto* error = std::get_if<AppearancePackageError>(&read)) {
                return Fail(*error);
            }

            if (const auto* error = std::get_if<ResourceReadError>(&read)) {
                return Fail(*error);
            }

            const auto& package = std::get<AppearancePackage>(read);
            if (package.key != key) {
                return Fail(ReconciliationRecipeError::UnexpectedPackage);
            }

            auto& payload = resumed.GetPayload();
            for (std::size_t slot = 0; slot < payload.targets.size(); ++slot) {
                auto& target = payload.targets[slot];
                if (payload.comparison->comparisons[slot].status ==
                        ReconciliationGroupStatus::NeedsDescriptors &&
                    target.desired == key) {
                    target.components = package.components;
                }
            }

            return ResolveMissing(resumed, factory, native, index + 1);
        });
}

} // namespace

AppearanceReconciliationPipeline
MakeAppearanceReconciliationPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native)
{
    std::vector<AppearanceReconciliationPipeline::StageType> stages;
    stages.emplace_back([](Context& context) {
        auto& payload = context.GetPayload();
        payload.observation = context.GetRecipe().observation;
        payload.targets = context.GetRecipe().targets;
        return CompareTargets(context);
    });
    stages.emplace_back([factory, native](Context& context) {
        return ResolveMissing(context, factory, native, 0);
    });
    stages.emplace_back(CompareTargets);

    return {std::move(stages), [](AppearanceReconciliationPayload&& payload) {
                if (!payload.comparison) {
                    throw std::logic_error("Reconciliation completed without comparison");
                }

                return ResolvedAppearanceReconciliation{std::move(payload.observation),
                                                        std::move(payload.targets),
                                                        std::move(*payload.comparison)};
            }};
}

} // namespace IronFixer
