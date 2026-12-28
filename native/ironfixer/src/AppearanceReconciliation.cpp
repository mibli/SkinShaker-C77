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

// [Temporary] Resolve parent edges by unique names in the same provider, not by array order.
std::vector<std::optional<std::size_t>>
CandidateParentLinks(const ResolvedAppearanceReconciliation& resolved, std::size_t groupIndex,
                     const CrossNameGroupEvidence& crossName)
{
    const auto& group = resolved.comparison.comparisons[groupIndex];
    const auto& observed = *resolved.observation;
    DescriptorRefs currentScope(observed.assembly.components.size(), nullptr);
    for (auto index : observed.groups[*group.observedGroupIndex].componentIndices) {
        currentScope[index] = &observed.assembly.components[index].descriptor;
    }

    DescriptorRefs desiredScope;
    for (const auto& descriptor : *resolved.targets[groupIndex].components) {
        desiredScope.push_back(&descriptor);
    }

    std::vector<std::optional<std::size_t>> links(crossName.candidates.size());
    for (std::size_t index = 0; index < crossName.candidates.size(); ++index) {
        const auto& candidate = crossName.candidates[index];
        if (candidate.parent.reference != CrossNameReference::CandidatePair ||
            !candidate.parent.metadataEqual) {
            continue;
        }

        const auto& left = Parent(*currentScope[candidate.currentIndex]);
        const auto& right = Parent(*desiredScope[candidate.desiredIndex]);
        if (!left || !right) {
            continue;
        }

        const auto currentParent = FindReference(currentScope, left->name);
        const auto desiredParent = FindReference(desiredScope, right->name);
        if (!currentParent.index || !desiredParent.index) {
            continue;
        }

        const auto found = std::ranges::find_if(crossName.candidates, [&](const auto& parent) {
            return parent.currentIndex == *currentParent.index &&
                   parent.desiredIndex == *desiredParent.index;
        });
        if (found != crossName.candidates.end()) {
            const auto parentIndex = static_cast<std::size_t>(found - crossName.candidates.begin());
            if (parentIndex != index) {
                links[index] = parentIndex;
            }
        }
    }

    return links;
}

// Assess each candidate against the entire original incident graph, never just edges
// left after consuming stronger hypotheses. Missing metadata cannot create a winner.
std::optional<StructuralHypothesis>
ResourceHypothesis(std::span<const CrossNameCandidate> candidates, std::size_t index,
                   const std::vector<const MeshResourceComparison*>& comparisons, std::size_t round)
{
    const auto& edge = candidates[index];
    const auto* evidence = comparisons[index];
    if (!edge.sameLocalPose || !evidence || !evidence->boundsDistanceSquared ||
        evidence->bones.shared == 0) {
        return std::nullopt;
    }

    const double distance = *evidence->boundsDistanceSquared;
    bool strongerBonesAndBounds = true;
    bool uniqueChunkPattern = evidence->sameSelectedChunkPattern == true;
    bool currentTie = false;
    bool desiredTie = false;
    std::vector<std::size_t> competitors;

    for (std::size_t other = 0; other < candidates.size(); ++other) {
        if (other == index) {
            continue;
        }

        const auto& alternative = candidates[other];
        const bool sameCurrent = alternative.currentIndex == edge.currentIndex;
        const bool sameDesired = alternative.desiredIndex == edge.desiredIndex;
        if (!sameCurrent && !sameDesired) {
            continue;
        }

        const auto* rival = comparisons[other];
        if (!alternative.sameLocalPose || !rival || !rival->boundsDistanceSquared) {
            return std::nullopt;
        }

        competitors.push_back(other);
        const double rivalDistance = *rival->boundsDistanceSquared;
        if (distance >= rivalDistance || evidence->bones.shared <= rival->bones.shared) {
            strongerBonesAndBounds = false;
        }

        if (distance > rivalDistance) {
            uniqueChunkPattern = false;
        } else if (distance == rivalDistance) {
            currentTie |= sameCurrent;
            desiredTie |= sameDesired;
            // Do not pick a chunk pattern against a tied competitor with different skeletal
            // evidence or unknown chunk metadata. A false value is an observed mismatch.
            if (rival->bones.shared != evidence->bones.shared ||
                rival->bones.current != evidence->bones.current ||
                rival->bones.desired != evidence->bones.desired ||
                rival->sameSelectedChunkPattern != false) {
                uniqueChunkPattern = false;
            }
        }
    }

    if (competitors.empty()) {
        return std::nullopt;
    }

    if (strongerBonesAndBounds) {
        return StructuralHypothesis{
            index, StructuralReason::BoneOverlapAndBounds, round, {}, std::move(competitors)};
    }

    if (uniqueChunkPattern && currentTie && desiredTie) {
        return StructuralHypothesis{
            index, StructuralReason::BoundsTieChunkPattern, round, {}, std::move(competitors)};
    }

    return std::nullopt;
}

StructuralGroupEvidence RefineGroup(const ResolvedAppearanceReconciliation& resolved,
                                    std::size_t groupIndex, const CrossNameGroupEvidence& crossName,
                                    std::span<const ResourcePairEvidence> resources)
{
    StructuralGroupEvidence result{crossName.status, {}, {}, {}, {}, {}, {}, {}, {}};
    if (crossName.status != CrossNameStatus::Enumerated) {
        return result;
    }

    const auto& comparison = resolved.comparison.comparisons[groupIndex];
    const auto& candidates = crossName.candidates;
    const auto& observed = resolved.observation->assembly.components;
    const auto& desired = *resolved.targets[groupIndex].components;
    const auto links = CandidateParentLinks(resolved, groupIndex, crossName);
    std::vector<bool> usedCurrent(observed.size(), false);
    std::vector<bool> usedDesired(desired.size(), false);
    std::vector<bool> blockedCurrent(observed.size(), false);
    std::vector<bool> blockedDesired(desired.size(), false);
    std::vector<bool> supported(candidates.size(), false);

    const auto unused = [&](const auto& edge) {
        return !usedCurrent[edge.currentIndex] && !usedDesired[edge.desiredIndex];
    };
    const auto available = [&](const auto& edge) {
        return unused(edge) && !blockedCurrent[edge.currentIndex] &&
               !blockedDesired[edge.desiredIndex];
    };

    // Proposals are collected from one snapshot. Select only edges unique on both sides
    // of this tier, and retain every conflict without allowing a weaker tier to break it.
    const auto admit = [&](std::vector<StructuralHypothesis> proposals) {
        std::vector<std::size_t> currentCounts(observed.size(), 0);
        std::vector<std::size_t> desiredCounts(desired.size(), 0);
        for (const auto& proposal : proposals) {
            const auto& edge = candidates[proposal.candidateIndex];
            ++currentCounts[edge.currentIndex];
            ++desiredCounts[edge.desiredIndex];
        }

        for (auto& proposal : proposals) {
            const auto index = proposal.candidateIndex;
            const auto& edge = candidates[index];
            if (currentCounts[edge.currentIndex] != 1 || desiredCounts[edge.desiredIndex] != 1) {
                result.competingProposals.push_back(index);
                blockedCurrent[edge.currentIndex] = true;
                blockedDesired[edge.desiredIndex] = true;
            } else {
                usedCurrent[edge.currentIndex] = true;
                usedDesired[edge.desiredIndex] = true;
                supported[index] = true;
                result.hypotheses.push_back(std::move(proposal));
            }
        }
    };

    std::vector<StructuralHypothesis> proposals;
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        const auto& edge = candidates[index];
        const auto& mesh = observed[edge.currentIndex].descriptor.mesh;
        if (edge.sameResource && mesh && !mesh->mesh.IsEmpty() &&
            edge.parent.reference == CrossNameReference::ExactPair && edge.parent.metadataEqual) {
            proposals.push_back({index, StructuralReason::ResourceAnchor, 0, {}});
        }
    }

    admit(std::move(proposals));
    proposals.clear();
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        const auto& edge = candidates[index];
        if (available(edge) && edge.currentOptions == 1 && edge.desiredOptions == 1) {
            proposals.push_back({index, StructuralReason::ReciprocalSingleton, 1, {}});
        }
    }

    admit(std::move(proposals));

    // Each productive propagation round consumes at least one new edge. No promotion
    // solely because consuming other edges has made this edge a residual singleton.
    std::size_t round = 2;
    const auto propagate = [&] {
        for (; round < candidates.size() + 2; ++round) {
            std::vector<StructuralHypothesis> linkProposals;
            for (std::size_t index = 0; index < candidates.size(); ++index) {
                if (!available(candidates[index])) {
                    continue;
                }

                std::vector<std::size_t> witnesses;
                const bool childOfHypothesis = links[index] && supported[*links[index]];
                if (childOfHypothesis) {
                    witnesses.push_back(*links[index]);
                }

                bool parentOfHypothesis = false;
                for (const auto& hypothesis : result.hypotheses) {
                    if (links[hypothesis.candidateIndex] == index) {
                        parentOfHypothesis = true;
                        witnesses.push_back(hypothesis.candidateIndex);
                    }
                }

                if (parentOfHypothesis || childOfHypothesis) {
                    const auto reason = parentOfHypothesis && childOfHypothesis
                                            ? StructuralReason::BothLinks
                                        : parentOfHypothesis ? StructuralReason::ParentOfHypothesis
                                                             : StructuralReason::ChildOfHypothesis;
                    linkProposals.push_back({index, reason, round, std::move(witnesses)});
                }
            }

            if (linkProposals.empty()) {
                break;
            }

            const auto previousCount = result.hypotheses.size();
            admit(std::move(linkProposals));
            if (result.hypotheses.size() == previousCount) {
                break;
            }
        }
    };

    propagate();

    if (!resources.empty()) {
        std::vector<const MeshResourceComparison*> comparisons(candidates.size(), nullptr);
        for (const auto& pair : resources) {
            if (pair.target == groupIndex && pair.candidate &&
                *pair.candidate < candidates.size() && pair.comparison) {
                comparisons[*pair.candidate] = &*pair.comparison;
            }
        }

        std::vector<StructuralHypothesis> resourceProposals;
        for (std::size_t index = 0; index < candidates.size(); ++index) {
            if (!available(candidates[index])) {
                continue;
            }

            if (auto resource = ResourceHypothesis(candidates, index, comparisons, round)) {
                resourceProposals.push_back(std::move(*resource));
            }
        }

        if (!resourceProposals.empty()) {
            const auto previousCount = result.hypotheses.size();
            admit(std::move(resourceProposals));
            ++round;
            if (result.hypotheses.size() != previousCount) {
                propagate();
            }
        }
    }

    for (const auto& hypothesis : result.hypotheses) {
        const auto link = links[hypothesis.candidateIndex];
        if (link && !supported[*link] && !unused(candidates[*link])) {
            result.inconsistentLinks.push_back(hypothesis.candidateIndex);
        }
    }

    std::vector<bool> currentHasResidual(observed.size(), false);
    std::vector<bool> desiredHasResidual(desired.size(), false);
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        const auto& edge = candidates[index];
        if (unused(edge)) {
            result.residualCandidates.push_back(index);
            currentHasResidual[edge.currentIndex] = true;
            desiredHasResidual[edge.desiredIndex] = true;
        }
    }

    for (auto index : comparison.unmatchedCurrent) {
        if (!usedCurrent[index]) {
            result.unresolvedCurrent.push_back(index);
            if (!currentHasResidual[index]) {
                result.currentWithoutResidual.push_back(index);
            }
        }
    }

    for (auto index : comparison.unmatchedDesired) {
        if (!usedDesired[index]) {
            result.unresolvedDesired.push_back(index);
            if (!desiredHasResidual[index]) {
                result.desiredWithoutResidual.push_back(index);
            }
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

std::vector<StructuralGroupEvidence>
RefineCorrespondence(const ResolvedAppearanceReconciliation& resolved,
                     std::span<const CrossNameGroupEvidence> crossName,
                     std::span<const ResourcePairEvidence> resources)
{
    std::vector<StructuralGroupEvidence> evidence;
    if (crossName.size() != resolved.targets.size() ||
        crossName.size() != resolved.comparison.comparisons.size()) {
        return evidence;
    }

    evidence.reserve(crossName.size());
    for (std::size_t index = 0; index < crossName.size(); ++index) {
        evidence.push_back(RefineGroup(resolved, index, crossName[index], resources));
    }

    return evidence;
}

std::vector<ResidualGroupEvidence>
InspectResidualCorrespondence(const CorrespondenceInspection& inspection)
{
    std::vector<ResidualGroupEvidence> result;
    if (inspection.crossName.size() != inspection.combined.size()) {
        return result;
    }

    for (std::size_t target = 0; target < inspection.crossName.size(); ++target) {
        const auto& combined = inspection.combined[target];
        auto& group = result.emplace_back(ResidualGroupEvidence{combined.status,
                                                                {},
                                                                {},
                                                                combined.currentWithoutResidual,
                                                                combined.desiredWithoutResidual,
                                                                combined.unresolvedCurrent.size(),
                                                                combined.unresolvedDesired.size()});
        if (combined.status != CrossNameStatus::Enumerated) {
            continue;
        }

        const auto& edges = inspection.crossName[target].candidates;
        std::vector<const MeshResourceComparison*> comparisons(edges.size(), nullptr);
        for (const auto& pair : inspection.pairs) {
            if (pair.target == target && pair.candidate && *pair.candidate < edges.size() &&
                pair.comparison && edges[*pair.candidate].sameLocalPose) {
                comparisons[*pair.candidate] = &*pair.comparison;
            }
        }

        std::vector<bool> residual(edges.size(), false);
        for (auto index : combined.residualCandidates) {
            if (index < edges.size()) {
                residual[index] = true;
            }
        }

        for (std::size_t index = 0; index < edges.size(); ++index) {
            if (!residual[index]) {
                continue;
            }

            const auto& edge = edges[index];
            const auto* comparison = comparisons[index];
            ResidualCandidateEvidence evidence{index,
                                               comparison ? comparison->boundsDistanceSquared
                                                          : std::nullopt,
                                               comparison ? comparison->boundsShape : std::nullopt,
                                               {},
                                               {},
                                               {},
                                               {},
                                               {}};
            const auto count = [&](ResidualBoundsRank& rank, std::size_t candidate) {
                ++rank.options;
                const auto* other = comparisons[candidate];
                if (other && other->boundsDistanceSquared) {
                    ++rank.comparable;
                    if (evidence.distance) {
                        rank.nearer += *other->boundsDistanceSquared < *evidence.distance;
                        rank.tied += *other->boundsDistanceSquared == *evidence.distance;
                    }
                }
            };
            for (std::size_t other = 0; other < edges.size(); ++other) {
                if (edge.currentIndex == edges[other].currentIndex) {
                    count(evidence.currentOriginal, other);
                    if (residual[other]) {
                        count(evidence.currentResidual, other);
                    }
                }
                if (edge.desiredIndex == edges[other].desiredIndex) {
                    count(evidence.desiredOriginal, other);
                    if (residual[other]) {
                        count(evidence.desiredResidual, other);
                    }
                }
            }
            // Original incident competition is decisive. Removing other hypotheses may never
            // create a new winner. A unique nearest edge on both original endpoints is disjoint
            // from every other such edge, so no greedy selection or rescoring is necessary.
            const auto uniqueNearest = [](const ResidualBoundsRank& rank) {
                return rank.options == rank.comparable && rank.nearer == 0 && rank.tied == 1;
            };
            const auto exactLink = [](const CrossNameBindingEvidence& binding) {
                return binding.reference == CrossNameReference::ExactPair && binding.metadataEqual;
            };
            const auto compatibleLink = [&](const CrossNameBindingEvidence& binding) {
                return binding.reference == CrossNameReference::Neither || exactLink(binding);
            };
            evidence.refinement = {evidence.distance && uniqueNearest(evidence.currentOriginal) &&
                                       uniqueNearest(evidence.desiredOriginal),
                                   evidence.distance && uniqueNearest(evidence.currentResidual) &&
                                       uniqueNearest(evidence.desiredResidual),
                                   evidence.shape && evidence.shape->intersectionOverUnion &&
                                       *evidence.shape->intersectionOverUnion > 0.0,
                                   compatibleLink(edge.parent) && compatibleLink(edge.skinning) &&
                                       (exactLink(edge.parent) || exactLink(edge.skinning)),
                                   comparison && comparison->bones.shared != 0,
                                   comparison && comparison->sameSelectedChunkPattern == true};

            if (evidence.refinement.Supported()) {
                --group.remainingCurrent;
                --group.remainingDesired;
            }

            group.candidates.push_back(evidence);
        }

        std::vector<bool> visited(edges.size(), false);
        for (std::size_t seed = 0; seed < edges.size(); ++seed) {
            if (!residual[seed] || visited[seed]) {
                continue;
            }
            auto& region = group.regions.emplace_back();
            const auto add = [&](std::size_t index) {
                visited[index] = true;
                region.candidates.push_back(index);
                const auto& edge = edges[index];
                if (std::ranges::find(region.current, edge.currentIndex) == region.current.end()) {
                    region.current.push_back(edge.currentIndex);
                }
                if (std::ranges::find(region.desired, edge.desiredIndex) == region.desired.end()) {
                    region.desired.push_back(edge.desiredIndex);
                }
            };
            add(seed);
            for (std::size_t cursor = 0; cursor < region.candidates.size(); ++cursor) {
                const auto& edge = edges[region.candidates[cursor]];
                for (std::size_t other = 0; other < edges.size(); ++other) {
                    if (residual[other] && !visited[other] &&
                        (edge.currentIndex == edges[other].currentIndex ||
                         edge.desiredIndex == edges[other].desiredIndex)) {
                        add(other);
                    }
                }
            }
        }
    }

    return result;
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

// [Temporary] Include structurally supported, residual, and eliminated edges; the latter
// supply negative controls, not known-invalid pairs. Exact-name resource changes are a
// separate control. Do not fetch resources for unchanged same-name material-only pairs.
std::vector<RED4ext::ResourcePath>
PrepareResourceInspection(ResolvedAppearanceReconciliation& resolved)
{
    auto& inspection = resolved.inspection.emplace();
    inspection.crossName = InspectCrossNameCandidates(resolved);
    inspection.structural = RefineCorrespondence(resolved, inspection.crossName);
    // If resource inspection cannot complete, retain the established structural baseline.
    inspection.combined = inspection.structural;
    std::vector<RED4ext::ResourcePath> paths;
    const auto& observed = resolved.observation->assembly.components;
    const auto addPair = [&](std::size_t target, std::optional<std::size_t> candidate,
                             std::size_t current, std::size_t desired, ResourcePairKind kind) {
        const auto& left = observed[current].descriptor.mesh;
        const auto& right = (*resolved.targets[target].components)[desired].mesh;
        if (!left || !right) {
            return;
        }

        inspection.pairs.push_back(
            {target, candidate, current, desired, kind, left->mesh, right->mesh, {}});
        for (auto path : {left->mesh, right->mesh}) {
            if (!path.IsEmpty() && std::ranges::find(paths, path) == paths.end()) {
                paths.push_back(path);
            }
        }
    };

    for (std::size_t target = 0; target < inspection.crossName.size(); ++target) {
        const auto& group = inspection.crossName[target];
        const auto& structural = inspection.structural[target];
        for (std::size_t index = 0; index < group.candidates.size(); ++index) {
            const auto& edge = group.candidates[index];
            const bool supported = std::ranges::find(structural.hypotheses, index,
                                                     &StructuralHypothesis::candidateIndex) !=
                                   structural.hypotheses.end();
            const bool residual = std::ranges::find(structural.residualCandidates, index) !=
                                  structural.residualCandidates.end();
            const auto kind = supported  ? ResourcePairKind::Supported
                              : residual ? ResourcePairKind::Residual
                                         : ResourcePairKind::Eliminated;
            addPair(target, index, edge.currentIndex, edge.desiredIndex, kind);
        }

        if (resolved.comparison.comparisons[target].status != ReconciliationGroupStatus::Compared) {
            continue;
        }

        for (const auto& pair : resolved.comparison.comparisons[target].pairs) {
            const auto& left = observed[pair.currentIndex].descriptor.mesh;
            const auto& right = (*resolved.targets[target].components)[pair.desiredIndex].mesh;
            if (left && right && left->mesh != right->mesh) {
                addPair(target, {}, pair.currentIndex, pair.desiredIndex,
                        ResourcePairKind::ExactName);
            }
        }
    }

    inspection.distinctPaths = paths.size();
    return paths;
}

void CompareResourceInspection(ResolvedAppearanceReconciliation& resolved)
{
    auto& inspection = *resolved.inspection;
    const auto find = [&](RED4ext::ResourcePath path) -> const MeshResourceSnapshot* {
        const auto it =
            std::ranges::find(inspection.resources, path, &MeshResourceObservation::path);
        return it == inspection.resources.end() ? nullptr
                                                : std::get_if<MeshResourceSnapshot>(&it->read);
    };

    for (auto& pair : inspection.pairs) {
        const auto* left = find(pair.currentPath);
        const auto* right = find(pair.desiredPath);
        if (left && right) {
            const auto& current =
                resolved.observation->assembly.components[pair.current].descriptor;
            const auto& desired = (*resolved.targets[pair.target].components)[pair.desired];
            if (current.mesh && desired.mesh) {
                pair.comparison = CompareMeshResources(*left, current.mesh->appearance, *right,
                                                       desired.mesh->appearance);
            }
        }
    }
    inspection.combined = RefineCorrespondence(resolved, inspection.crossName, inspection.pairs);
}

Step InspectResources(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                      const PostNativeTask& native)
{
    auto& payload = context.GetPayload();
    if (!payload.comparison) {
        return PipelineError::InvalidStageResult;
    }

    auto& resolved = payload.resolved.emplace(
        ResolvedAppearanceReconciliation{std::move(payload.observation), std::move(payload.targets),
                                         std::move(*payload.comparison)});
    payload.comparison.reset();
    if (!context.GetRecipe().inspectResourceCorrespondence) {
        return Advance{};
    }

    auto paths = PrepareResourceInspection(resolved);
    if (!resolved.inspection) {
        return PipelineError::InvalidStageResult;
    }

    if (paths.size() > meshResourceInspectionLimit) {
        resolved.inspection->resourceLimitExceeded = true;
        return Advance{};
    }

    if (paths.empty()) {
        return Advance{};
    }

    return context.Await<MeshResourcesResult>(
        MakeMeshResourcesRequest(factory, native, std::move(paths)),
        [](Context& resumed, MeshResourcesResult result) -> Step {
            auto& completed = resumed.GetPayload().resolved;
            if (!completed || !completed->inspection) {
                return PipelineError::InvalidStageResult;
            }

            auto& resolved = *completed;
            if (auto* error = std::get_if<NativeRequestError>(&result)) {
                resolved.inspection->requestError = *error;
            } else {
                resolved.inspection->resources = std::move(std::get<MeshResourcesRead>(result));
                CompareResourceInspection(resolved);
            }

            return Advance{};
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
    stages.emplace_back(
        [factory, native](Context& context) { return InspectResources(context, factory, native); });

    return {std::move(stages), [](AppearanceReconciliationPayload&& payload) {
                if (!payload.resolved) {
                    throw std::logic_error("Reconciliation completed without comparison");
                }

                return std::move(*payload.resolved);
            }};
}

} // namespace IronFixer
