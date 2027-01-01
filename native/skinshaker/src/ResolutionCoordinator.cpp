#include "ResolutionCoordinator.hpp"
#include "EngineNotificationBridge.hpp"

#include <spdlog/logger.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>
#include <type_traits>
#include <utility>
#include <variant>

namespace SkinShaker {
namespace {

using namespace IronFixer;

ItemOwnerContext NativeContext(TargetContext context)
{
    return context == TargetContext::World ? ItemOwnerContext::World
                                           : ItemOwnerContext::InventoryPreview;
}

const char* ContextName(TargetContext context)
{
    return context == TargetContext::World ? "world" : "preview";
}

OwnedItemIdentity ExpectedItem(TargetContext context, const TargetSelection& target)
{
    RED4ext::ItemID item{};
    item.tdbid.value = target.item.record;
    item.rngSeed = target.item.seed;
    item.uniqueCounter = target.item.counter;
    item.structure = target.item.structure;
    item.flags = target.item.flags;
    RED4ext::ent::EntityID owner{};
    owner.hash = target.owner;
    return {NativeContext(context), owner, item};
}

bool MatchesIdentity(const LiveAssemblyIdentity& identity, const OwnedItemIdentity& expected)
{
    return OwnedItemIdentity{identity.context, identity.owner, identity.item} == expected;
}

void LogIdentityMismatch(spdlog::logger& logger, std::uint64_t id, const char* path,
                         const TargetSelection& target, const LiveAssemblyIdentity& observed)
{
    const auto& item = observed.item;
    logger.debug("Live discarded; request={}; context={}; record={}; "
                 "reason=identity-mismatch; "
                 "expected(owner={},seed={},counter={},structure={},flags={}); "
                 "observed(context={},owner={},record={},seed={},counter={},"
                 "structure={},flags={},weapon={})",
                 id, path, target.item.record, target.owner, target.item.seed, target.item.counter,
                 target.item.structure, target.item.flags, static_cast<unsigned>(observed.context),
                 observed.owner.hash, item.tdbid.value, item.rngSeed, item.uniqueCounter,
                 item.structure, item.flags, observed.weapon.hash);
}

template <class Error> int ErrorCode(const Error& error)
{
    if constexpr (std::is_enum_v<Error>) {
        return static_cast<int>(error);
    } else if constexpr (requires { error.error; }) {
        return static_cast<int>(error.error);
    } else {
        return -1;
    }
}

template <class Failure>
void LogFailure(spdlog::logger& logger, const char* path, std::uint64_t id, std::uint64_t record,
                const Failure& failure)
{
    std::visit(
        [&](const auto& error) {
            using Error = std::decay_t<decltype(error)>;

            if constexpr (std::is_same_v<Error, PipelineError>) {
                logger.debug("{} failed; request={}; record={}; stage={}; pipelineError={}", path,
                             id, record, failure.stageIndex, ErrorCode(error));
            } else {
                const auto code =
                    std::visit([](const auto& value) { return ErrorCode(value); }, error);
                logger.debug("{} failed; request={}; record={}; stage={}; domain={}; code={}", path,
                             id, record, failure.stageIndex, error.index(), code);
            }
        },
        failure.reason);
}

template <class Failure> std::string DescribeFailure(const char* label, const Failure& failure)
{
    std::ostringstream display;
    display << label << " failed; stage=" << failure.stageIndex;
    std::visit(
        [&display](const auto& error) {
            using Error = std::decay_t<decltype(error)>;
            if constexpr (std::is_same_v<Error, PipelineError>) {
                display << "; pipelineError=" << ErrorCode(error);
            } else {
                display << "; domain=" << error.index();
                std::visit(
                    [&display](const auto& value) {
                        display << "; code=" << ErrorCode(value);
                        if constexpr (requires { value.method; }) {
                            display << "; methodHash=" << value.method.hash;
                        }
                    },
                    error);
            }
        },
        failure.reason);
    return display.str();
}

std::string DisplayName(RED4ext::CName name)
{
    const auto* text = name.ToString();
    return text && *text ? std::string(text) : std::to_string(name.hash);
}

// [Temporary, VerifiedEngineContext] CName text resolution stays on the native context.
void LogAuthoredDescriptor(spdlog::logger& sink, std::uint64_t request, const char* role,
                           std::size_t index, const ComponentDescriptor& descriptor)
{
    sink.info("[Temporary] [ARR] descriptor; request={}; role={}; index={}; name={}; "
              "nameHash={}; type={}; provider={}; definition={}; mesh={}; resource={}; "
              "appearance={}; mask={}; enabled={}; parent={}; skinning={}",
              request, role, index, DisplayName(descriptor.name), descriptor.name.hash,
              DisplayName(descriptor.type), descriptor.appearancePath.hash,
              DisplayName(descriptor.appearanceName), descriptor.mesh.has_value(),
              descriptor.mesh ? descriptor.mesh->mesh.hash : 0,
              descriptor.mesh ? DisplayName(descriptor.mesh->appearance) : "n/a",
              descriptor.mesh ? std::to_string(descriptor.mesh->chunkMask) : "n/a",
              descriptor.enabled,
              descriptor.placement && descriptor.placement->parent
                  ? DisplayName(descriptor.placement->parent->name)
                  : "n/a",
              descriptor.skinning ? DisplayName(descriptor.skinning->name) : "n/a");
}

void LogAuthoredComparison(spdlog::logger& sink, std::uint64_t request,
                           const ResolvedAppearanceReconciliation& result)
{
    const auto& current = result.observation->assembly.components;
    for (std::size_t index = 0; index < result.targets.size(); ++index) {
        const auto& target = result.targets[index];
        const auto& group = result.comparison.comparisons[index];
        sink.info("[Temporary] [ARR] group; request={}; provider={}; current={}; desired={}; "
                  "status={}; authoredCount={}",
                  request, target.current.provider.hash, DisplayName(target.current.definition),
                  DisplayName(target.desired.definition), static_cast<unsigned>(group.status),
                  target.components ? target.components->size() : 0);
        if (!target.components) {
            continue;
        }

        const auto& desired = *target.components;
        for (const auto& pair : group.pairs) {
            sink.info("[Temporary] [ARR] pair; request={}; current={}; desired={}; difference={}; "
                      "placementEqual={}; skinningEqual={}",
                      request, pair.currentIndex, pair.desiredIndex,
                      static_cast<unsigned>(pair.difference),
                      current[pair.currentIndex].descriptor.placement ==
                          desired[pair.desiredIndex].placement,
                      current[pair.currentIndex].descriptor.skinning ==
                          desired[pair.desiredIndex].skinning);
            LogAuthoredDescriptor(sink, request, "paired-current", pair.currentIndex,
                                  current[pair.currentIndex].descriptor);
            LogAuthoredDescriptor(sink, request, "paired-desired", pair.desiredIndex,
                                  desired[pair.desiredIndex]);
        }

        for (auto ordinal : group.unmatchedCurrent) {
            LogAuthoredDescriptor(sink, request, "unmatched-current", ordinal,
                                  current[ordinal].descriptor);
        }

        for (auto ordinal : group.unmatchedDesired) {
            LogAuthoredDescriptor(sink, request, "unmatched-desired", ordinal, desired[ordinal]);
        }

        for (auto ordinal : group.ambiguousCurrent) {
            LogAuthoredDescriptor(sink, request, "ambiguous-current", ordinal,
                                  current[ordinal].descriptor);
        }

        for (auto ordinal : group.ambiguousDesired) {
            LogAuthoredDescriptor(sink, request, "ambiguous-desired", ordinal, desired[ordinal]);
        }
    }

    // Meshes outside the compared provider must remain untouched. Include their origin to
    // distinguish a separate attachment/provider from an unmatched authored component.
    for (auto ordinal : result.comparison.preservedCurrent) {
        const auto& descriptor = current[ordinal].descriptor;
        if (descriptor.mesh) {
            LogAuthoredDescriptor(sink, request, "preserved-current", ordinal, descriptor);
        }
    }
}

// [Temporary, VerifiedEngineContext] Lexical hints are diagnostic, never match criteria.
std::vector<std::string> NameTokens(RED4ext::CName name)
{
    std::vector<std::string> tokens;
    const auto* text = name.ToString();
    if (!text) {
        return tokens;
    }

    std::string token;
    const auto finish = [&] {
        if (token.size() >= 2 && std::ranges::find(tokens, token) == tokens.end()) {
            tokens.push_back(token);
        }

        token.clear();
    };

    for (const char* cursor = text; *cursor; ++cursor) {
        const auto character = static_cast<unsigned char>(*cursor);
        if (std::isalpha(character)) {
            token += static_cast<char>(std::tolower(character));
        } else {
            finish();
        }
    }

    finish();
    return tokens;
}

std::string SharedNameTokens(const std::array<RED4ext::CName, 2>& names)
{
    const auto left = NameTokens(names[0]);
    const auto right = NameTokens(names[1]);
    std::string common;
    for (const auto& token : left) {
        if (std::ranges::find(right, token) == right.end()) {
            continue;
        }

        if (!common.empty()) {
            common += ',';
        }

        common += token;
    }

    return common.empty() ? "none" : common;
}

const char* ReferenceText(CrossNameReference reference)
{
    switch (reference) {
    case CrossNameReference::Neither:
        return "neither";
    case CrossNameReference::OneSided:
        return "one-sided";
    case CrossNameReference::SameName:
        return "same-name";
    case CrossNameReference::ExactPair:
        return "exact-pair";
    case CrossNameReference::CandidatePair:
        return "candidate-pair";
    case CrossNameReference::Different:
        return "different";
    case CrossNameReference::Ambiguous:
        return "ambiguous";
    }

    return "unknown";
}

void LogCrossNameComparison(spdlog::logger& sink, std::uint64_t request,
                            const ResolvedAppearanceReconciliation& resolved,
                            std::span<const CrossNameGroupEvidence> evidence)
{
    const auto& current = resolved.observation->assembly.components;
    for (std::size_t index = 0; index < evidence.size(); ++index) {
        const auto& group = evidence[index];
        sink.info("[Temporary] [CCC] group; request={}; target={}; status={}; candidates={}; "
                  "currentWithoutCandidates={}; desiredWithoutCandidates={}; accepted=0",
                  request, index, static_cast<unsigned>(group.status), group.candidates.size(),
                  group.currentWithoutCandidates.size(), group.desiredWithoutCandidates.size());
        if (group.status != CrossNameStatus::Enumerated) {
            continue;
        }

        const auto& desired = *resolved.targets[index].components;
        for (const auto& candidate : group.candidates) {
            const auto& left = current[candidate.currentIndex].descriptor;
            const auto& right = desired[candidate.desiredIndex];
            sink.info("[Temporary] [CCC] candidate; request={}; current={}; desired={}; "
                      "currentName={}; desiredName={}; type={}; mesh={}; "
                      "currentOptions={}; desiredOptions={}; sharedNameTokens={}; "
                      "sameResource={}; sameMeshAppearance={}; sameChunkMask={}; "
                      "sameEnabled={}; sameLocalPose={}; parentReference={}; "
                      "parentMetadataEqual={}; skinningReference={}; skinningMetadataEqual={}; "
                      "currentChildren={}; desiredChildren={}",
                      request, candidate.currentIndex, candidate.desiredIndex,
                      DisplayName(left.name), DisplayName(right.name), DisplayName(left.type),
                      left.mesh.has_value(), candidate.currentOptions, candidate.desiredOptions,
                      SharedNameTokens({left.name, right.name}), candidate.sameResource,
                      candidate.sameMeshAppearance, candidate.sameChunkMask, candidate.sameEnabled,
                      candidate.sameLocalPose, ReferenceText(candidate.parent.reference),
                      candidate.parent.metadataEqual, ReferenceText(candidate.skinning.reference),
                      candidate.skinning.metadataEqual, candidate.currentChildren,
                      candidate.desiredChildren);
        }

        for (auto ordinal : group.currentWithoutCandidates) {
            sink.info(
                "[Temporary] [CCC] no candidate; request={}; side=current; occurrence={}; name={}",
                request, ordinal, DisplayName(current[ordinal].descriptor.name));
        }

        for (auto ordinal : group.desiredWithoutCandidates) {
            sink.info(
                "[Temporary] [CCC] no candidate; request={}; side=desired; occurrence={}; name={}",
                request, ordinal, DisplayName(desired[ordinal].name));
        }
    }
}

const char* StructuralReasonText(StructuralReason reason)
{
    switch (reason) {
    case StructuralReason::ResourceAnchor:
        return "resource-anchor";
    case StructuralReason::ReciprocalSingleton:
        return "reciprocal-singleton";
    case StructuralReason::ParentOfHypothesis:
        return "parent-of-hypothesis";
    case StructuralReason::ChildOfHypothesis:
        return "child-of-hypothesis";
    case StructuralReason::BothLinks:
        return "both-links";
    case StructuralReason::BoneOverlapAndBounds:
        return "bone-overlap-and-bounds";
    case StructuralReason::BoundsTieChunkPattern:
        return "bounds-tie-chunk-pattern";
    }

    return "unknown";
}

// [Temporary, VerifiedEngineContext] Display only the immutable worker refinement.
void LogStructuralRefinement(spdlog::logger& sink, std::uint64_t request,
                             const ResolvedAppearanceReconciliation& resolved,
                             std::span<const CrossNameGroupEvidence> crossName,
                             std::span<const StructuralGroupEvidence> structural, const char* stage)
{
    const auto& current = resolved.observation->assembly.components;
    for (std::size_t index = 0; index < structural.size(); ++index) {
        const auto& group = structural[index];
        sink.info("[Temporary] [{}] group; request={}; target={}; status={}; supported={}; "
                  "residual={}; unresolvedCurrent={}; unresolvedDesired={}; "
                  "proposalConflicts={}; linkConflicts={}; currentWithoutResidual={}; "
                  "desiredWithoutResidual={}; accepted=0",
                  stage, request, index, static_cast<unsigned>(group.status),
                  group.hypotheses.size(), group.residualCandidates.size(),
                  group.unresolvedCurrent.size(), group.unresolvedDesired.size(),
                  group.competingProposals.size(), group.inconsistentLinks.size(),
                  group.currentWithoutResidual.size(), group.desiredWithoutResidual.size());
        if (group.status != CrossNameStatus::Enumerated) {
            continue;
        }

        const auto& candidates = crossName[index].candidates;
        const auto& desired = *resolved.targets[index].components;
        for (const auto& hypothesis : group.hypotheses) {
            const auto& edge = candidates[hypothesis.candidateIndex];
            sink.info("[Temporary] [{}] hypothesis; request={}; candidate={}; current={}; "
                      "desired={}; currentName={}; desiredName={}; reason={}; round={}; "
                      "witnesses={}; accepted=false",
                      stage, request, hypothesis.candidateIndex, edge.currentIndex,
                      edge.desiredIndex, DisplayName(current[edge.currentIndex].descriptor.name),
                      DisplayName(desired[edge.desiredIndex].name),
                      StructuralReasonText(hypothesis.reason), hypothesis.round,
                      hypothesis.witnesses.size());
            for (auto competitor : hypothesis.resourceCompetitors) {
                const auto& rival = candidates[competitor];
                sink.info("[Temporary] [{}] resource competitor; request={}; candidate={}; "
                          "alternative={}; current={}; desired={}",
                          stage, request, hypothesis.candidateIndex, competitor, rival.currentIndex,
                          rival.desiredIndex);
            }

            for (auto witness : hypothesis.witnesses) {
                const auto& source = candidates[witness];
                sink.info("[Temporary] [{}] witness; request={}; candidate={}; "
                          "sourceCandidate={}; sourceCurrent={}; sourceDesired={}",
                          stage, request, hypothesis.candidateIndex, witness, source.currentIndex,
                          source.desiredIndex);
            }
        }

        for (auto candidateIndex : group.residualCandidates) {
            const auto& edge = candidates[candidateIndex];
            const auto currentOptions =
                std::ranges::count_if(group.residualCandidates, [&](auto other) {
                    return candidates[other].currentIndex == edge.currentIndex;
                });
            const auto desiredOptions =
                std::ranges::count_if(group.residualCandidates, [&](auto other) {
                    return candidates[other].desiredIndex == edge.desiredIndex;
                });
            sink.info(
                "[Temporary] [{}] residual; request={}; candidate={}; current={}; desired={}; "
                "currentOptions={}; desiredOptions={}",
                stage, request, candidateIndex, edge.currentIndex, edge.desiredIndex,
                currentOptions, desiredOptions);
        }

        for (auto candidateIndex : group.competingProposals) {
            sink.info("[Temporary] [{}] proposal conflict; request={}; candidate={}", stage,
                      request, candidateIndex);
        }

        for (auto candidateIndex : group.inconsistentLinks) {
            sink.info("[Temporary] [{}] inconsistent parent link; request={}; candidate={}", stage,
                      request, candidateIndex);
        }

        for (auto ordinal : group.currentWithoutResidual) {
            sink.info("[Temporary] [{}] no remaining candidate; request={}; side=current; "
                      "occurrence={}; name={}",
                      stage, request, ordinal, DisplayName(current[ordinal].descriptor.name));
        }

        for (auto ordinal : group.desiredWithoutResidual) {
            sink.info("[Temporary] [{}] no remaining candidate; request={}; side=desired; "
                      "occurrence={}; name={}",
                      stage, request, ordinal, DisplayName(desired[ordinal].name));
        }
    }
}

const char* ResourcePairKindText(ResourcePairKind kind)
{
    switch (kind) {
    case ResourcePairKind::Supported:
        return "supported";
    case ResourcePairKind::Residual:
        return "residual";
    case ResourcePairKind::Eliminated:
        return "eliminated";
    case ResourcePairKind::ExactName:
        return "exact-name";
    }

    return "unknown";
}

std::string OverlapText(const MeshNameOverlap& overlap)
{
    return std::to_string(overlap.shared) + "/" + std::to_string(overlap.current) + "/" +
           std::to_string(overlap.desired);
}

const char* OptionalBoolText(std::optional<bool> value)
{
    return !value ? "n/a" : *value ? "true" : "false";
}

// [Temporary, WorkerThread] Compare results are already owned values. Do not resolve CNames here.
std::size_t LogResourcePairs(spdlog::logger& sink, std::uint64_t request,
                             const CorrespondenceInspection& inspection)
{
    std::size_t compared = 0;
    for (const auto& pair : inspection.pairs) {
        const auto candidate = pair.candidate ? std::to_string(*pair.candidate) : "n/a";
        if (!pair.comparison) {
            sink.info("[Temporary] [RCE] pair unavailable; request={}; target={}; candidate={}; "
                      "kind={}; current={}; desired={}; currentPath={}; desiredPath={}",
                      request, pair.target, candidate, ResourcePairKindText(pair.kind),
                      pair.current, pair.desired, pair.currentPath.hash, pair.desiredPath.hash);
            continue;
        }

        ++compared;
        const auto& evidence = *pair.comparison;
        sink.info(
            "[Temporary] [RCE] pair; request={}; target={}; candidate={}; kind={}; "
            "current={}; desired={}; currentPath={}; desiredPath={}; bones={}; "
            "floatTracks={}; materials={}; appearances={}; sameOrderedBones={}; "
            "sameOrderedFloatTracks={}; sameRigMatrixCount={}; sameMaterialEntries={}; "
            "currentAppearanceOnDesired={}; desiredAppearanceOnCurrent={}; "
            "selectedChunkMaterials={}; sameOrderedSelectedChunkMaterials={}; sameBounds={}; "
            "boundsDistanceSquared={}; sameSelectedChunkPattern={}",
            request, pair.target, candidate, ResourcePairKindText(pair.kind), pair.current,
            pair.desired, pair.currentPath.hash, pair.desiredPath.hash, OverlapText(evidence.bones),
            OverlapText(evidence.floatTracks), OverlapText(evidence.materials),
            OverlapText(evidence.appearances), evidence.sameOrderedBones,
            evidence.sameOrderedFloatTracks, evidence.sameRigMatrixCount,
            evidence.sameMaterialEntries, evidence.currentAppearanceOnDesired,
            evidence.desiredAppearanceOnCurrent,
            evidence.selectedChunkMaterials ? OverlapText(*evidence.selectedChunkMaterials) : "n/a",
            OptionalBoolText(evidence.sameOrderedSelectedChunkMaterials),
            OptionalBoolText(evidence.sameBounds),
            evidence.boundsDistanceSquared ? fmt::format("{:.12g}", *evidence.boundsDistanceSquared)
                                           : "n/a",
            OptionalBoolText(evidence.sameSelectedChunkPattern));
    }

    return compared;
}

// [Temporary, WorkerThread] Diagnostic only. Indices refer to the existing ARR/RCE log.
std::string LogResidualEvidence(spdlog::logger& sink, std::uint64_t request,
                                const CorrespondenceInspection& inspection,
                                std::span<const ResidualGroupEvidence> groups)
{
    std::size_t regionCount = 0;
    std::size_t candidateCount = 0;
    std::size_t comparable = 0;
    std::size_t original = 0;
    std::size_t residual = 0;
    std::size_t isolatedCurrent = 0;
    std::size_t isolatedDesired = 0;
    std::size_t supported = 0;
    std::size_t remainingCurrent = 0;
    std::size_t remainingDesired = 0;
    std::size_t retainedBaseline = 0;
    std::size_t residualOnly = 0;
    std::size_t overlapRejected = 0;
    std::size_t bindingRejected = 0;
    std::size_t bonesRejected = 0;
    std::size_t chunksRejected = 0;
    const auto rankText = [](const ResidualBoundsRank& rank) {
        return fmt::format("{}/{}/{}/{}", rank.options, rank.comparable, rank.nearer, rank.tied);
    };
    const auto number = [](std::optional<double> value) {
        return value ? fmt::format("{:.12g}", *value) : "n/a";
    };
    const auto indices = [](std::span<const std::size_t> values) {
        std::string result;
        for (auto value : values) {
            if (!result.empty()) {
                result += ",";
            }
            result += std::to_string(value);
        }
        return result;
    };
    for (std::size_t target = 0; target < groups.size(); ++target) {
        const auto& group = groups[target];
        regionCount += group.regions.size();
        candidateCount += group.candidates.size();
        isolatedCurrent += group.isolatedCurrent.size();
        isolatedDesired += group.isolatedDesired.size();
        remainingCurrent += group.remainingCurrent;
        remainingDesired += group.remainingDesired;
        retainedBaseline += inspection.combined[target].hypotheses.size();
        sink.info(
            "[Temporary] [RSE] group; request={}; target={}; status={}; "
            "isolatedCurrent=[{}]; isolatedDesired=[{}]; rankFields=options/comparable/nearer/tied",
            request, target, static_cast<unsigned>(group.status), indices(group.isolatedCurrent),
            indices(group.isolatedDesired));
        for (std::size_t i = 0; i < group.regions.size(); ++i) {
            const auto& region = group.regions[i];
            sink.info(
                "[Temporary] [RSE] region; request={}; target={}; region={}; "
                "currentCount={}; desiredCount={}; current=[{}]; desired=[{}]; candidates=[{}]",
                request, target, i, region.current.size(), region.desired.size(),
                indices(region.current), indices(region.desired), indices(region.candidates));
        }
        for (const auto& candidate : group.candidates) {
            const auto& edge = inspection.crossName[target].candidates[candidate.candidateIndex];
            const auto& refinement = candidate.refinement;
            comparable += candidate.distance.has_value();
            original += refinement.reciprocalOriginal;
            residual += refinement.reciprocalResidual;
            supported += refinement.Supported();
            residualOnly += refinement.reciprocalResidual && !refinement.reciprocalOriginal;

            if (refinement.reciprocalOriginal) {
                overlapRejected += !refinement.positiveOverlap;
                bindingRejected += !refinement.corroboratedBindings;
                bonesRejected += !refinement.sharedBones;
                chunksRejected += !refinement.matchingChunkPattern;
            }

            if (refinement.reciprocalOriginal || refinement.reciprocalResidual) {
                sink.info("[Temporary] [RCR] candidate; request={}; target={}; candidate={}; "
                          "current={}; desired={}; reciprocalOriginal={}; reciprocalResidual={}; "
                          "positiveOverlap={}; corroboratedBindings={}; sharedBones={}; "
                          "matchingChunkPattern={}; supported={}; accepted=false",
                          request, target, candidate.candidateIndex, edge.currentIndex,
                          edge.desiredIndex, refinement.reciprocalOriginal,
                          refinement.reciprocalResidual, refinement.positiveOverlap,
                          refinement.corroboratedBindings, refinement.sharedBones,
                          refinement.matchingChunkPattern, refinement.Supported());
            }

            sink.info(
                "[Temporary] [RSE] candidate; request={}; target={}; candidate={}; "
                "current={}; desired={}; sameLocalPose={}; boundsDistanceSquared={}; "
                "centerDistanceSquared={}; extentDistanceSquared={}; boundsIoU={}; "
                "currentOriginal={}; desiredOriginal={}; currentResidual={}; desiredResidual={}; "
                "reciprocalOriginal={}; reciprocalResidual={}; accepted=false",
                request, target, candidate.candidateIndex, edge.currentIndex, edge.desiredIndex,
                edge.sameLocalPose, number(candidate.distance),
                number(candidate.shape ? std::optional{candidate.shape->centerDistanceSquared}
                                       : std::nullopt),
                number(candidate.shape ? std::optional{candidate.shape->extentDistanceSquared}
                                       : std::nullopt),
                number(candidate.shape ? candidate.shape->intersectionOverUnion : std::nullopt),
                rankText(candidate.currentOriginal), rankText(candidate.desiredOriginal),
                rankText(candidate.currentResidual), rankText(candidate.desiredResidual),
                refinement.reciprocalOriginal, refinement.reciprocalResidual);
        }
    }
    const auto summary = fmt::format(
        "[RSE] Residual evidence: groups={}; regions={}; candidates={}; comparable={}; "
        "reciprocal original={}; reciprocal residual={}; isolated current/desired={}/{}; "
        "accepted=0. No write; see log.",
        groups.size(), regionCount, candidateCount, comparable, original, residual, isolatedCurrent,
        isolatedDesired);
    sink.info("[Temporary] {} request={}; workerThread={}", summary, request, GetCurrentThreadId());
    const auto refined = fmt::format(
        "[RCR] Supported residual hypotheses={}; retained CCR={}; "
        "reciprocal original={}; residual-only={}; rejected original "
        "overlap/binding/bones/chunks={}/{}/{}/{}; "
        "remaining current/desired={}/{}; accepted=0. No write; see log.",
        supported, retainedBaseline, original, residualOnly, overlapRejected, bindingRejected,
        bonesRejected, chunksRejected, remainingCurrent, remainingDesired);
    sink.info("[Temporary] {} request={}; workerThread={}", refined, request, GetCurrentThreadId());
    return summary + "\n" + refined;
}

// [Temporary, WorkerThread] Keep names as hashes on the worker; ARR logs resolve their text.
std::string LogUnmatchedComponents(spdlog::logger& sink, std::uint64_t request,
                                   const ResolvedAppearanceReconciliation& resolved,
                                   std::span<const UnmatchedComponentEvidence> evidence)
{
    std::array<std::array<std::size_t, 5>, 2> counts{};
    std::array<std::size_t, 2> referenced{};
    std::array<std::array<std::size_t, 4>, 2> kinds{};
    std::size_t outsideReferences = 0;
    const auto countText = [](std::optional<std::size_t> value) {
        return value ? std::to_string(*value) : "n/a";
    };
    constexpr std::array dispositions{"no-original-candidates", "alternatives-consumed",
                                      "unresolved-alternatives", "ambiguous", "unavailable"};
    constexpr std::array kindNames{"skinned-mesh", "rigid-mesh", "other-mesh", "non-mesh"};
    for (const auto& entry : evidence) {
        const auto side = entry.desired ? 1U : 0U;
        const auto descriptorAt = [&](std::size_t occurrence) -> const ComponentDescriptor& {
            return entry.desired ? (*resolved.targets[entry.target].components)[occurrence]
                                 : resolved.observation->assembly.components[occurrence].descriptor;
        };
        const auto& descriptor = descriptorAt(entry.occurrence);
        const auto disposition = static_cast<std::size_t>(entry.disposition);
        const auto kind = static_cast<std::size_t>(entry.kind);
        ++counts[side][disposition];
        ++kinds[side][kind];
        referenced[side] += !entry.referrers.empty();
        sink.info("[Temporary] [UCC] occurrence; request={}; target={}; side={}; occurrence={}; "
                  "nameHash={}; typeHash={}; disposition={}; kind={}; ownership={}; enabled={}; "
                  "mask={}; originalCandidates={}; remainingCandidates={}; nameMatches={}; "
                  "parentTargets={}; skinningTargets={}; referrers={}",
                  request, entry.target, entry.desired ? "desired" : "current", entry.occurrence,
                  descriptor.name.hash, descriptor.type.hash, dispositions[disposition],
                  kindNames[kind],
                  entry.ownership ? std::to_string(static_cast<unsigned>(*entry.ownership)) : "n/a",
                  entry.enabled, entry.chunkMask ? std::to_string(*entry.chunkMask) : "n/a",
                  entry.originalCandidates, entry.remainingCandidates, entry.nameMatches,
                  countText(entry.parentTargets), countText(entry.skinningTargets),
                  entry.referrers.size());
        for (const auto& reference : entry.referrers) {
            outsideReferences += reference.outsideGroup;
            const auto& referrer = descriptorAt(reference.occurrence);
            sink.info("[Temporary] [UCC] declared name reference; request={}; target={}; side={}; "
                      "occurrence={}; referrer={}; referrerNameHash={}; referrerTypeHash={}; "
                      "parent={}; skinning={}; outsideGroup={}; enabled={}",
                      request, entry.target, entry.desired ? "desired" : "current",
                      entry.occurrence, reference.occurrence, referrer.name.hash,
                      referrer.type.hash, reference.parent, reference.skinning,
                      reference.outsideGroup, referrer.enabled);
        }
    }

    const auto summary = fmt::format(
        "[UCC] Unmatched classification: current/desired no original={}/{}; consumed={}/{}; "
        "unresolved={}/{}; ambiguous={}/{}; unavailable={}/{}; "
        "skinned={}/{}; rigid={}/{}; other mesh={}/{}; non-mesh={}/{}; "
        "referenced={}/{}; outside referrers={}; accepted=0. No write; see log.",
        counts[0][0], counts[1][0], counts[0][1], counts[1][1], counts[0][2], counts[1][2],
        counts[0][3], counts[1][3], counts[0][4], counts[1][4], kinds[0][0], kinds[1][0],
        kinds[0][1], kinds[1][1], kinds[0][2], kinds[1][2], kinds[0][3], kinds[1][3], referenced[0],
        referenced[1], outsideReferences);
    sink.info("[Temporary] {} request={}; workerThread={}", summary, request, GetCurrentThreadId());
    return summary;
}

// [Temporary, WorkerThread] Region topology only; preserve both directions of boundary evidence.
std::string LogComponentSubtrees(spdlog::logger& sink, std::uint64_t request,
                                 std::span<const ComponentSubtreeEvidence> regions)
{
    std::array<std::array<std::size_t, 3>, 2> shapes{};
    std::array<std::size_t, 2> nodes{}, largest{}, internal{}, incoming{}, outgoing{}, missing{};
    constexpr std::array shapeNames{"singleton", "tree", "complex"};
    constexpr std::array linkNames{"internal",      "matched",      "unsupported-pair",
                                   "outside-group", "unclassified", "unrepresented"};
    for (std::size_t index = 0; index < regions.size(); ++index) {
        const auto& region = regions[index];
        const auto side = region.desired ? 1U : 0U;
        const auto shape = static_cast<std::size_t>(region.shape);
        ++shapes[side][shape];
        nodes[side] += region.members.size();
        largest[side] = std::max(largest[side], region.members.size());
        const auto sideName = region.desired ? "desired" : "current";
        sink.info("[Temporary] [CSC] region; request={}; target={}; side={}; region={}; "
                  "shape={}; members={}; roots={}; nonMesh={}; uncertain={}",
                  request, region.target, sideName, index, shapeNames[shape], region.members.size(),
                  region.roots.size(), region.nonMesh, region.uncertain);

        for (const auto member : region.members) {
            sink.info("[Temporary] [CSC] member; request={}; target={}; side={}; region={}; "
                      "occurrence={}; root={}",
                      request, region.target, sideName, index, member,
                      std::ranges::find(region.roots, member) != region.roots.end());
        }

        for (const auto& link : region.links) {
            if (link.kind == ComponentSubtreeLinkKind::Internal) {
                ++internal[side];
            } else if (link.kind == ComponentSubtreeLinkKind::Unrepresented) {
                ++missing[side];
            } else if (link.incoming) {
                ++incoming[side];
            } else {
                ++outgoing[side];
            }

            sink.info("[Temporary] [CSC] declared link; request={}; target={}; side={}; "
                      "region={}; dependent={}; anchor={}; nameHash={}; parent={}; skinning={}; "
                      "kind={}; incoming={}",
                      request, region.target, sideName, index, link.dependent,
                      link.anchor ? std::to_string(*link.anchor) : "n/a", link.name.hash,
                      link.parent, link.skinning, linkNames[static_cast<std::size_t>(link.kind)],
                      link.incoming);
        }
    }

    const auto summary = fmt::format(
        "[CSC] Component subtrees: current/desired singleton={}/{}; trees={}/{}; complex={}/{}; "
        "members={}/{}; largest={}/{}; internal links={}/{}; incoming={}/{}; outgoing={}/{}; "
        "unrepresented={}/{}; accepted=0. No write; see log.",
        shapes[0][0], shapes[1][0], shapes[0][1], shapes[1][1], shapes[0][2], shapes[1][2],
        nodes[0], nodes[1], largest[0], largest[1], internal[0], internal[1], incoming[0],
        incoming[1], outgoing[0], outgoing[1], missing[0], missing[1]);
    sink.info("[Temporary] {} request={}; workerThread={}", summary, request, GetCurrentThreadId());
    return summary;
}

// [Temporary, WorkerThread] Report authored local values independently of binding differences.
std::string LogAuthoredTransforms(spdlog::logger& sink, std::uint64_t request,
                                  std::span<const AuthoredTransformPairEvidence> evidence)
{
    const auto values = [](const auto& array) {
        if (!array) {
            return std::string("n/a");
        }

        std::string text = "[";
        for (const auto value : *array) {
            if (text.size() > 1) {
                text += ",";
            }

            text += fmt::format("{}", value);
        }

        return text + "]";
    };
    const auto label = [](const std::optional<bool>& equal) {
        return !equal ? "n/a" : *equal ? "same" : "different";
    };
    std::array<std::size_t, 4> comparable{}, different{};
    std::size_t absent = 0;
    std::size_t oneSided = 0;
    std::size_t skinningDifferent = 0;
    for (const auto& entry : evidence) {
        const auto& current = entry.currentPlacement;
        const auto& desired = entry.desiredPlacement;
        absent += !current && !desired;
        oneSided += current.has_value() != desired.has_value();
        skinningDifferent += !entry.sameSkinning;
        const std::array comparisons{entry.samePosition, entry.sameRotation, entry.sameVisualScale,
                                     entry.sameParent};
        for (std::size_t index = 0; index < comparisons.size(); ++index) {
            comparable[index] += comparisons[index].has_value();
            different[index] += comparisons[index] == false;
        }

        // Raw fixed-point position and quaternion components, not an inferred world transform.
        sink.info("[Temporary] [ATR] pair; request={}; target={}; current={}; desired={}; "
                  "currentName={}; desiredName={}; crossName={}; status={}; "
                  "position={}; rotation={}; visualScale={}; parent={}; skinning={}; "
                  "positionBits={}/{}; quaternion={}/{}; scale={}/{}; parentName={}/{}",
                  request, entry.target, entry.pair.current, entry.pair.desired,
                  DisplayName(entry.currentName), DisplayName(entry.desiredName),
                  entry.pair.crossName, static_cast<unsigned>(entry.pair.status),
                  label(entry.samePosition), label(entry.sameRotation),
                  label(entry.sameVisualScale), label(entry.sameParent),
                  entry.sameSkinning ? "same" : "different",
                  values(current ? std::optional{current->positionBits} : std::nullopt),
                  values(desired ? std::optional{desired->positionBits} : std::nullopt),
                  values(current ? std::optional{current->rotation} : std::nullopt),
                  values(desired ? std::optional{desired->rotation} : std::nullopt),
                  values(current ? current->diagnosticVisualScale : std::nullopt),
                  values(desired ? desired->diagnosticVisualScale : std::nullopt),
                  current && current->parent ? DisplayName(current->parent->name) : "n/a",
                  desired && desired->parent ? DisplayName(desired->parent->name) : "n/a");
    }

    const auto summary = fmt::format(
        "[ATR] Transform evidence: pairs={}; placement absent/one-sided={}/{}; "
        "position different/comparable={}/{}; rotation={}/{}; visualScale={}/{}; "
        "parent={}/{}; skinning different={}; accepted=0. No write; see log.",
        evidence.size(), absent, oneSided, different[0], comparable[0], different[1], comparable[1],
        different[2], comparable[2], different[3], comparable[3], skinningDifferent);
    sink.info("[Temporary] {} request={}; workerThread={}", summary, request, GetCurrentThreadId());
    return summary;
}

// [Temporary, WorkerThread] Composition requirements, not an execution recipe.
std::string LogAuthoredCompositionDelta(spdlog::logger& sink, std::uint64_t request,
                                        const AuthoredCompositionDelta& delta,
                                        std::span<const ComponentSubtreeEvidence> regions)
{
    constexpr std::array pairKinds{"property-only", "resource-bearing", "unsupported",
                                   "retained-binding"};
    constexpr std::array pairStatuses{"unchanged",
                                      "proposed",
                                      "unsupported-fields",
                                      "unsupported-resource-class",
                                      "resource-evidence-unavailable",
                                      "appearance-unavailable",
                                      "invalid-values"};
    constexpr std::array regionKinds{"visual", "auxiliary", "mixed"};
    std::array<std::size_t, 4> pairs{};
    std::size_t steps = 0;
    std::size_t retainedBindings = 0;
    for (const auto& entry : delta.pairs) {
        const auto kind = static_cast<std::size_t>(entry.kind);
        ++pairs[kind];
        steps += entry.steps;
        retainedBindings += entry.pair.retainedDifferentBindings;
        sink.info("[Temporary] [ACD] pair requirement; request={}; target={}; current={}; "
                  "desired={}; kind={}; status={}; steps={}; crossName={}; retainedBindings={}; "
                  "resourceDifference={}; placementDifference={}; skinningDifference={}",
                  request, entry.target, entry.pair.current, entry.pair.desired, pairKinds[kind],
                  pairStatuses[static_cast<std::size_t>(entry.pair.status)], entry.steps,
                  entry.pair.crossName, entry.pair.retainedDifferentBindings,
                  entry.resourceDifference, entry.placementDifference, entry.skinningDifference);
    }

    std::array<std::array<std::size_t, 3>, 2> content{};
    std::array<std::size_t, 2> visualLeaves{}, visualTrees{}, competing{}, uncertain{}, boundary{};
    for (const auto& entry : delta.regions) {
        const auto& region = regions[entry.region];
        const auto side = region.desired ? 1U : 0U;
        const auto kind = static_cast<std::size_t>(entry.kind);
        ++content[side][kind];
        visualLeaves[side] += entry.kind == CompositionRegionKind::Visual &&
                              region.shape == ComponentSubtreeShape::Singleton;
        visualTrees[side] += entry.kind == CompositionRegionKind::Visual &&
                             region.shape == ComponentSubtreeShape::Tree;
        competing[side] += entry.competing != 0;
        uncertain[side] += entry.uncertain != 0 || region.shape == ComponentSubtreeShape::Complex;
        boundary[side] += entry.incoming != 0 || entry.nonMatchedBoundary != 0;
        sink.info("[Temporary] [ACD] region requirement; request={}; target={}; side={}; "
                  "region={}; kind={}; shape={}; members={}; noOriginal={}; consumed={}; "
                  "competing={}; uncertain={}; topologyUncertain={}; incoming={}; "
                  "nonMatchedBoundary={}",
                  request, region.target, region.desired ? "desired" : "current", entry.region,
                  regionKinds[kind], static_cast<unsigned>(region.shape), region.members.size(),
                  entry.noOriginal, entry.consumed, entry.competing, entry.uncertain,
                  region.uncertain, entry.incoming, entry.nonMatchedBoundary);
    }

    const auto summary = fmt::format(
        "[ACD] Composition delta: accounted={}; complete={}; unchanged={}; "
        "property/resource/unsupported/binding-only pairs={}/{}/{}/{}; steps={}; "
        "retained bindings={}; current/desired visual leaves={}/{}; visual trees={}/{}; "
        "auxiliary={}/{}; mixed={}/{}; competing regions={}/{}; uncertain={}/{}; "
        "boundary limitations={}/{}; accepted=0. No write; see log.",
        delta.accounted, delta.complete, delta.unchanged, pairs[0], pairs[1], pairs[2], pairs[3],
        steps, retainedBindings, visualLeaves[0], visualLeaves[1], visualTrees[0], visualTrees[1],
        content[0][1], content[1][1], content[0][2], content[1][2], competing[0], competing[1],
        uncertain[0], uncertain[1], boundary[0], boundary[1]);
    sink.info("[Temporary] {} request={}; workerThread={}", summary, request, GetCurrentThreadId());
    return summary;
}

std::string InspectionNames(std::span<const RED4ext::CName> names)
{
    std::string result;
    for (auto name : names) {
        if (!result.empty()) {
            result += ",";
        }

        result += DisplayName(name);
        result += "(" + std::to_string(name.hash) + ")";
    }

    return result;
}

// [Temporary, VerifiedEngineContext] Display each resource once, not once per candidate.
void LogResourceSnapshots(spdlog::logger& sink, std::uint64_t request,
                          const MeshResourcesRead& resources)
{
    for (const auto& observation : resources) {
        const auto path = observation.path.hash;
        const auto* mesh = std::get_if<MeshResourceSnapshot>(&observation.read);
        if (!mesh) {
            const auto* error = std::get_if<ResourceReadError>(&observation.read);
            sink.info("[Temporary] [RCE] resource unavailable; request={}; path={}; "
                      "readError={}; inspectionLimit={}",
                      request, path, error ? static_cast<int>(*error) : -1, !error);
            continue;
        }

        sink.info("[Temporary] [RCE] resource; request={}; path={}; bones=[{}]; rigMatrixCount={}; "
                  "floatTracks=[{}]; materials={}; appearances={}; nullAppearances={}",
                  request, path, InspectionNames(mesh->bones), mesh->boneRigMatrixCount,
                  InspectionNames(mesh->floatTracks), mesh->materials.size(),
                  mesh->appearances.size(), mesh->nullAppearances);
        if (mesh->bounds) {
            const auto& bounds = *mesh->bounds;
            sink.info(
                "[Temporary] [RCE] bounds; request={}; path={}; min=[{},{},{}]; max=[{},{},{}]",
                request, path, bounds[0], bounds[1], bounds[2], bounds[3], bounds[4], bounds[5]);
        }

        for (const auto& material : mesh->materials) {
            sink.info(
                "[Temporary] [RCE] material; request={}; path={}; name={}({}); index={}; local={}",
                request, path, DisplayName(material.name), material.name.hash, material.index,
                material.local);
        }

        for (const auto& appearance : mesh->appearances) {
            sink.info("[Temporary] [RCE] appearance; request={}; path={}; name={}({}); "
                      "chunkMaterials=[{}]; tags=[{}]",
                      request, path, DisplayName(appearance.name), appearance.name.hash,
                      InspectionNames(appearance.chunkMaterials), InspectionNames(appearance.tags));
        }
    }
}

// [Temporary, VerifiedEngineContext] Keep the CET reply short. The log preserves
// the authored names, provider provenance and package evidence for this slot.
std::string DescribeFinishes(spdlog::logger& sink, std::uint64_t request,
                             const EquippedWeaponAppearance& query)
{
    if (!query.slot.item) {
        return "Empty slot.";
    }

    const auto& item = query.slot.item->item;
    const auto slot = query.slot.index + 1;
    const auto& root = query.records.front();
    const auto* record = root.read ? std::get_if<ItemAppearanceRecord>(&*root.read) : nullptr;

    if (!record || !root.alias || root.alias->status != FactoryLookupStatus::Unique) {
        sink.info("[Temporary] [GUI4] request={} slot={} record={} rootLookup={}", request, slot,
                  item.tdbid.value, root.alias ? ErrorCode(root.alias->status) : -1);
        return fmt::format("Slot {}: root provider unresolved. See GUI4 log.", slot);
    }

    const auto& row = root.alias->matches.front().row;
    const auto provider =
        std::ranges::find(query.providers, row.resource, &EquippedProviderCatalogue::provider);
    const auto* catalogue = provider == query.providers.end()
                                ? nullptr
                                : std::get_if<AppearanceCatalogue>(&provider->read);

    if (!catalogue) {
        sink.info("[Temporary] [GUI4] request={} slot={} provider={} unavailable", request, slot,
                  row.resource.hash);
        return fmt::format("Slot {}: catalogue unavailable. See GUI4 log.", slot);
    }

    sink.info("[Temporary] [GUI4] request={} slot={} item={}/{}/{}/{}/{} template={} "
              "alias={} provider={} path={} partType={} preset={} explicit={} tags=[{}] "
              "definitions={} bodyCache={}",
              request, slot, item.tdbid.value, item.rngSeed, item.uniqueCounter, item.structure,
              item.flags, DisplayName(record->entityName), row.aliasText, row.resource.hash,
              row.path, DisplayName(catalogue->partType), DisplayName(catalogue->preset),
              DisplayName(record->appearanceName), InspectionNames(record->visualTags),
              catalogue->definitions.size(), provider->reused ? "hit" : "miss");

    for (const auto& part : query.composition->parts) {
        const auto evidence =
            std::ranges::find(query.records, part.item.tdbid, &LogicalRecordEvidence::recordID);
        const auto* match = evidence != query.records.end() && evidence->alias &&
                                    evidence->alias->status == FactoryLookupStatus::Unique
                                ? &evidence->alias->matches.front().row
                                : nullptr;
        sink.info(
            "[Temporary] [GUI4] request={} installedSlot={} item={}/{}/{} provider={} alias={}",
            request, part.slot.value, part.item.tdbid.value, part.item.rngSeed,
            part.item.uniqueCounter, match ? match->resource.hash : 0,
            match ? match->aliasText : "unresolved");
    }

    std::string candidates;
    std::size_t count = 0;

    for (std::size_t index = 0; index < query.finishes.size(); ++index) {
        const auto& finish = query.finishes[index];
        const auto& header = catalogue->definitions[index];
        const auto* package = std::get_if<AppearancePackage>(&finish.read);
        const auto* error = std::get_if<AppearancePackageError>(&finish.read);
        const auto* resource = std::get_if<ResourceReadError>(&finish.read);
        const auto visuals = header.visuals.value_or(DefinitionVisuals{});
        const auto name = DisplayName(finish.key.definition);
        const auto meshes =
            package ? std::ranges::count_if(package->components,
                                            [](const auto& member) {
                                                return member.mesh && !member.mesh->mesh.IsEmpty();
                                            })
                    : 0;
        const char* status = "unavailable";

        switch (finish.status) {
        case FinishStatus::BodyCandidate:
            status = "body";
            break;
        case FinishStatus::PartReview:
            status = "review-parts";
            break;
        case FinishStatus::NoGeometry:
            status = "no-geometry";
            break;
        case FinishStatus::Unavailable:
            break;
        }

        if (finish.status == FinishStatus::BodyCandidate) {
            if (!candidates.empty()) {
                candidates += ", ";
            }

            candidates += name;
            ++count;
        }

        sink.info("[Temporary] [GUI4] request={} index={} definition={}({}) parent={} "
                  "tags=[{}] inherited=[{}] status={} components={} meshes={} "
                  "parts={} masks={} overrides={} proxy={} packageError={} resourceError={}",
                  request, index, name, finish.key.definition.hash,
                  DisplayName(header.parentAppearance), InspectionNames(header.visualTags),
                  InspectionNames(header.inheritedVisualTags), status,
                  package ? package->components.size() : 0, meshes, visuals.parts, visuals.masks,
                  visuals.overrides, visuals.proxy.hash, error ? ErrorCode(*error) : -1,
                  resource ? ErrorCode(*resource) : -1);

        if (package) {
            for (const auto& member : package->components) {
                if (member.mesh) {
                    sink.info("[Temporary] [GUI4] request={} index={} mesh={} resource={} look={} "
                              "mask={} enabled={} parent={}",
                              request, index, DisplayName(member.name), member.mesh->mesh.hash,
                              DisplayName(member.mesh->appearance), member.mesh->chunkMask,
                              member.enabled,
                              member.placement && member.placement->parent
                                  ? DisplayName(member.placement->parent->name)
                                  : "None");
                }
            }
        }
    }

    return fmt::format("[GUI4] Slot {} {}: {}/{} body candidates. {}. See log.", slot,
                       row.aliasText, count, query.finishes.size(),
                       candidates.empty() ? "None" : candidates);
}

void DescribeRecord(std::ostringstream& display, const EquippedWeaponAppearance& query,
                    RED4ext::TweakDBID recordID)
{
    const auto found = std::ranges::find(query.records, recordID, &LogicalRecordEvidence::recordID);
    if (found == query.records.end()) {
        display << "record unavailable";
        return;
    }

    const auto& alias = found->alias;
    if (!alias) {
        display << "record unavailable";
        return;
    }

    if (alias->status != FactoryLookupStatus::Unique) {
        display << "provider lookup status=" << static_cast<unsigned>(alias->status);
        return;
    }

    const auto& row = alias->matches.front().row;
    display << row.aliasText << " | ";
    const auto provider =
        std::ranges::find(query.providers, row.resource, &EquippedProviderCatalogue::provider);
    const auto* catalogue = provider == query.providers.end()
                                ? nullptr
                                : std::get_if<AppearanceCatalogue>(&provider->read);
    if (!catalogue) {
        display << "catalogue unavailable";
        return;
    }

    display << "candidates: ";
    constexpr std::size_t displayLimit = 64;
    const auto count = std::min(displayLimit, catalogue->definitions.size());
    for (std::size_t index = 0; index < count; ++index) {
        if (index != 0) {
            display << ", ";
        }

        display << DisplayName(catalogue->definitions[index].name);
    }

    if (count < catalogue->definitions.size()) {
        display << " (+" << catalogue->definitions.size() - count << " more)";
    }
}

std::string DescribeEquipment(const EquippedWeaponAppearance& query,
                              const std::shared_ptr<const ResolvedTargetAppearance>& live)
{
    std::ostringstream display;
    display << "Weapon slot " << query.slot.index + 1 << ": ";
    const auto& identity = query.slot.item;
    if (!identity) {
        display << "empty";
        return display.str();
    }

    const auto& item = identity->item;
    display << "record=" << item.tdbid.value << ", seed=" << item.rngSeed
            << ", counter=" << item.uniqueCounter
            << ", structure=" << static_cast<unsigned>(item.structure)
            << ", flags=" << static_cast<unsigned>(item.flags) << "\nRoot: ";
    DescribeRecord(display, query, item.tdbid);

    if (query.composition) {
        for (const auto& part : query.composition->parts) {
            display << "\nPart slot=" << part.slot.value << ", record=" << part.item.tdbid.value
                    << ", seed=" << part.item.rngSeed << ", counter=" << part.item.uniqueCounter
                    << " | ";
            DescribeRecord(display, query, part.item.tdbid);
        }
    }

    const InstalledComposition* liveComposition = nullptr;
    if (live) {
        const auto& observedComposition = live->observed.composition;
        if (observedComposition) {
            liveComposition = &*observedComposition;
        }
    }
    const auto& composition = query.composition;
    if (live && liveComposition && MatchesIdentity(live->observed.assembly.identity, *identity) &&
        composition &&
        std::is_permutation(composition->parts.begin(), composition->parts.end(),
                            liveComposition->parts.begin(), liveComposition->parts.end())) {
        display << "\nObserved world groups (snapshot):";
        for (const auto& group : live->observed.groups) {
            if (group.ExactKey() && group.logicalCandidates.size() == 1) {
                const auto& logical = live->observed.logical[group.logicalCandidates.front()];
                display << "\n  partSlot=";
                const auto partIndex = logical.partIndex;
                if (partIndex) {
                    display << liveComposition->parts[*partIndex].slot.value;
                } else {
                    display << "root";
                }

                display << " | " << DisplayName(group.definition);
            }
        }
    } else {
        display << "\nNo matching world observation; authored candidates only.";
    }

    return display.str();
}

void LogMaterialResult(spdlog::logger& logger, const char* action,
                       const ComponentWriteResult& result, std::uint64_t request)
{
    logger.info("Material {}; request={}; status={}; attempted={}; refreshed={}; assemblyError={}; "
                "nativeThread={}",
                action, request, ErrorCode(result.status), result.attempted, result.refreshed,
                result.assemblyFailure ? ErrorCode(*result.assemblyFailure) : -1,
                GetCurrentThreadId());
}

std::string MaterialResultText(const char* action, const ComponentWriteResult& result)
{
    std::ostringstream display;
    display << action << "; status=" << ErrorCode(result.status)
            << "; attempted=" << result.attempted << "; refreshed=" << result.refreshed;
    return display.str();
}

} // namespace

ResolutionCoordinator::ResolutionCoordinator(const NativeFlightRegistry::RequestFactory& factory,
                                             const PostNativeTask& native,
                                             std::shared_ptr<spdlog::logger> logger)
    : logger(std::move(logger)), native(native),
      equipmentPipeline(MakeEquippedWeaponAppearancePipeline(factory, native, true)),
      livePipeline(MakeLiveAppearanceResolutionPipeline(factory, native)),
      authoredPipeline(MakeAppearanceResolutionPipeline(factory, native)),
      reconciliationPipeline(MakeAppearanceReconciliationPipeline(factory, native)),
      compositionPipeline(MakeCompositionInspectionPipeline(factory, native))
{
}

void ResolutionCoordinator::MaterialState::DiscardExpired(spdlog::logger& logger)
{
    if (active && active->session.stop_requested()) {
        logger.warn("Material restoration unverified; request={}; weapon={}; "
                    "reason=session-token-expired; batch discarded",
                    active->request, active->batch.baseline.identity.weapon.hash);
        active.reset();
    }
}

void ResolutionCoordinator::MaterialState::Apply(ComponentBatch batch, std::int32_t slot,
                                                 const std::stop_token& relevance,
                                                 const std::stop_token& session,
                                                 spdlog::logger& logger,
                                                 AppearanceQueryReply& reply, std::uint64_t request)
{
    DiscardExpired(logger);
    if (active) {
        logger.info("Material apply rejected; request={}; outstandingRequest={}; "
                    "reason=outstanding-batch",
                    request, active->request);
        reply.Publish("Apply rejected: restore the outstanding material batch first.");
        return;
    }

    if (relevance.stop_requested() || reply.Token().stop_requested() || session.stop_requested() ||
        batch.baseline.identity.context != ItemOwnerContext::World) {
        logger.info("Material apply rejected; request={}; relevanceStopped={}; "
                    "commandStopped={}; sessionStopped={}; world={}",
                    request, relevance.stop_requested(), reply.Token().stop_requested(),
                    session.stop_requested(),
                    batch.baseline.identity.context == ItemOwnerContext::World);
        reply.Publish("Apply cancelled or outside the world context.");
        return;
    }

    // Recheck the requested equipment slot in addition to the adapter's full live baseline.
    const auto equipped = ReadEquippedWeapon(slot - 1, relevance);
    const auto* weapon = std::get_if<EquippedWeaponSlot>(&equipped);
    if (!weapon || !weapon->item || !MatchesIdentity(batch.baseline.identity, *weapon->item)) {
        reply.Publish("Apply rejected: equipment identity changed.");
        logger.info("Material apply rejected; request={}; reason=equipment-identity", request);
        return;
    }

    auto& retained = active.emplace(Retained{std::move(batch), session, request});
    logger.info("Material batch admitted; request={}; slot={}; changes={}; weapon={}", request,
                slot, retained.batch.changes.size(), retained.batch.baseline.identity.weapon.hash);
    const auto applied = ApplyComponentBatch(retained.batch, relevance);
    const bool success = applied.status == ComponentWriteStatus::Verified &&
                         !relevance.stop_requested() && !reply.Token().stop_requested() &&
                         !session.stop_requested();
    std::optional<ComponentWriteResult> rollback;
    if (!success) {
        // A cancelled cosmetic request does not cancel cleanup of an attempted write.
        if (applied.attempted != 0) {
            rollback = RestoreComponentBatch(retained.batch, session);
        }

        if (!rollback || rollback->status == ComponentWriteStatus::Verified) {
            active.reset();
        }
    }

    LogMaterialResult(logger, "apply", applied, request);
    if (rollback) {
        LogMaterialResult(logger, "rollback", *rollback, request);
    }

    auto text = MaterialResultText(
        success ? "Material applied and verified" : "Material apply not completed", applied);
    if (rollback) {
        text += "\n" + MaterialResultText(rollback->status == ComponentWriteStatus::Verified
                                              ? "Rollback verified"
                                              : "Rollback unverified",
                                          *rollback);
    }

    if (active) {
        logger.debug("Material restoration batch retained; request={}; weapon={}", request,
                     active->batch.baseline.identity.weapon.hash);
        text += "\nKeep this weapon drawn; use SkinShakerRestoreWeaponAppearance().";
    }

    reply.Publish(std::move(text));
}

void ResolutionCoordinator::MaterialState::Restore(const std::stop_token& session,
                                                   spdlog::logger& logger,
                                                   AppearanceQueryReply& reply)
{
    DiscardExpired(logger);
    if (!active) {
        logger.info("Material restore rejected; reason=no-outstanding-batch");
        reply.Publish("No outstanding material batch.");
        return;
    }

    const auto& retained = *active;
    const auto request = retained.request;
    if (retained.session != session) {
        logger.warn("Material restore rejected; request={}; reason=session-token-mismatch; "
                    "batch retained",
                    request);
        reply.Publish("Restore rejected: session token mismatch; original batch retained.");
        return;
    }

    if (session.stop_requested() || reply.Token().stop_requested()) {
        logger.info("Material restore rejected; request={}; sessionStopped={}; commandStopped={}; "
                    "batch retained",
                    request, session.stop_requested(), reply.Token().stop_requested());
        reply.Publish("Restore cancelled: session or command expired.");
        return;
    }

    logger.info("Material restore admitted; request={}; weapon={}; changes={}; nativeThread={}",
                request, retained.batch.baseline.identity.weapon.hash,
                retained.batch.changes.size(), GetCurrentThreadId());
    const auto held = VerifyComponentBatch(retained.batch, false, session);
    const auto restored = RestoreComponentBatch(retained.batch, session);
    if (restored.status == ComponentWriteStatus::Verified) {
        active.reset();
    }

    LogMaterialResult(logger, "held-verification", held, request);
    LogMaterialResult(logger, "restore", restored, request);
    if (active) {
        logger.warn("Material restoration unverified; request={}; batch retained", request);
    } else {
        logger.info("Material restoration verified; request={}; batch released", request);
    }

    reply.Publish(MaterialResultText("Held verification", held) + "\n" +
                  MaterialResultText(restored.status == ComponentWriteStatus::Verified
                                         ? "Original materials restored and verified"
                                         : "Restoration unverified; original batch retained",
                                     restored));
}

void ResolutionCoordinator::RestoreMaterials(const LifecycleCoordinator& lifecycle,
                                             const std::shared_ptr<AppearanceQueryReply>& reply)
{
    const auto session = lifecycle.SessionToken();
    logger->info("Material restore requested; epoch={}; sessionActive={}; ready={}; outstanding={}",
                 lifecycle.Epoch(), session.has_value(), lifecycle.SessionReady(),
                 material->active.has_value());
    if (!session || !lifecycle.SessionReady()) {
        logger->info("Material restore rejected; reason=gameplay-session-unavailable");
        reply->Publish("Restore rejected: gameplay session unavailable.");
        return;
    }

    material->Restore(*session, *logger, *reply);
}

RED4ext::ItemID ResolutionCoordinator::MountedItem(const LifecycleCoordinator& lifecycle,
                                                   TargetContext context)
{
    const auto target = lifecycle.Target(context);

    if (target && (target->visual || target->seeded)) {
        return ExpectedItem(context, *target).item;
    }

    return {};
}

void ResolutionCoordinator::Synchronize(const LifecycleCoordinator& lifecycle, ExecutionHost& host)
{
    RetireDuplicateMesh(false, true);
    meshResumeOpportunity = true;
    const auto world = lifecycle.Target(TargetContext::World);
    worldMutationAllowed = lifecycle.SessionReady() && !lifecycle.PreviewOpen() && world &&
                           world->visual && !world->token.stop_requested();
    if (meshTrial.SessionExpired()) {
        if (automaticMeshTrial) {
            automaticMeshTrial->reply->Publish(
                "[ALE] Session ended; restoration not verified. Batch terminated.");
            logger->info("[Temporary] [ALE] continuation terminated; reason=session ended; "
                         "advances={}; mutations={}; outstanding={}",
                         automaticMeshTrial->advances, automaticMeshTrial->mutations,
                         meshTrial.Outstanding());
            automaticMeshTrial.reset();
        }

        meshOperation.reset();
        const bool outstanding = meshTrial.Outstanding();
        meshTrial.Close(true);
        logger->info("[Temporary] [ALE] session ended; restorationUnverified={}; "
                     "attempted=0; retained={}; outstanding={}",
                     outstanding, meshTrial.Active(), meshTrial.Outstanding());
    }
    material->DiscardExpired(*logger);
    RetireExpiredIntentBatches();
    ExpireIntent(false);
    const auto session = lifecycle.SessionToken();
    const auto previewDemand = lifecycle.PreviewDemandToken();

    // [Temporary] W2l. A manual arm after drawing a weapon can miss OnPuppetReady.
    if (session && selectionSession != *session) {
        selectionSession = *session;
        EngineNotificationBridge::WatchTemplate(0, *session, logger, &authoredPipeline, {},
                                                EngineNotificationBridge::TraceMode::Lifecycle);
        logger->info("[Temporary] [W2l] Selection trace armed epoch={}", lifecycle.Epoch());
    }

    for (const auto context : {TargetContext::World, TargetContext::Preview}) {
        auto& current = live[static_cast<std::size_t>(context)];
        auto& selection = selections[static_cast<std::size_t>(context)];
        auto& automatic = intentRequests[static_cast<std::size_t>(context)];
        const auto demand = context == TargetContext::World ? session : previewDemand;
        const auto target = lifecycle.Target(context);

        if (!lifecycle.SessionReady() || !demand || !target ||
            (!target->visual && !target->seeded)) {
            selection.reset();
            automatic.reset();
            current.reset();
            continue;
        }

        // A seed can be read once when already mounted. A subsequent visual event
        // supersedes that provisional observation even if the selection token is unchanged.
        if (current && current->Matches(*target, *demand) &&
            current->target.visual == target->visual) {
            continue;
        }

        selection.reset();
        automatic.reset();
        current.reset();
        current.emplace(*target, *demand, RequestStamp{++nextRequestId, lifecycle.Epoch()});
        SubmitLive(context, *current, host);
    }

    const auto preview = lifecycle.Target(TargetContext::Preview);

    if (!lifecycle.SessionReady() || !previewDemand || !preview) {
        catalogue.reset();
        return;
    }

    if (catalogue && catalogue->Matches(*preview, *previewDemand)) {
        return;
    }

    catalogue.reset();
    catalogue.emplace(*preview, *previewDemand, RequestStamp{++nextRequestId, lifecycle.Epoch()});
    SubmitCatalogue(*catalogue, host);
}

void ResolutionCoordinator::SubmitLive(TargetContext context, LiveRequest& request,
                                       ExecutionHost& host)
{
    const auto target = request.target;
    const auto relevance = request.relevance.get_token();
    const auto id = request.stamp.id;
    const auto path = ContextName(context);
    const auto expected = ExpectedItem(context, target);
    logger->debug("Live request; request={}; epoch={}; context={}; record={}; seed={}; "
                  "visualHint={}; seeded={}; detail=logical",
                  id, request.stamp.epoch, path, target.item.record, target.item.seed,
                  target.visual, target.seeded);
    request.operation = host.Submit(
        livePipeline,
        LiveAppearanceRecipe{NativeContext(context), LiveAppearanceDetail::LogicalAssociations,
                             OwnedItemQuery{expected}},
        {},
        [sink = logger, publication = request.publication, target, relevance, id, expected, path,
         context, post = native, coordinator = this,
         execution = &host](LiveAppearanceResolutionPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || target.token.stop_requested()) {
                    sink->debug(
                        "Live discarded; request={}; context={}; record={}; reason=superseded", id,
                        path, target.item.record);
                    return;
                }

                if (auto* resolved = std::get_if<ResolvedLiveAppearance>(&outcome)) {
                    if (!MatchesIdentity(resolved->assembly.identity, expected)) {
                        if (!resolved->resolvedQuery || *resolved->resolvedQuery != expected) {
                            LogIdentityMismatch(*sink, id, path, target,
                                                resolved->assembly.identity);
                            return;
                        }

                        sink->debug("Live identity resolved through transaction; request={}; "
                                    "context={}; requestedStructure={}; mountedStructure={}; "
                                    "record={}; seed={}; counter={}; flags={}",
                                    id, path, expected.item.structure,
                                    resolved->assembly.identity.item.structure,
                                    resolved->assembly.identity.item.tdbid.value,
                                    resolved->assembly.identity.item.rngSeed,
                                    resolved->assembly.identity.item.uniqueCounter,
                                    resolved->assembly.identity.item.flags);
                    }

                    // No desired finish has been selected yet. An empty target list means
                    // preserve all occurrences, not that the assembly is mutation-ready.
                    auto baseline = ReconcileAppearance(*resolved, {});
                    const auto meshes = std::ranges::count_if(
                        resolved->assembly.components, [](const auto& component) {
                            return component.descriptor.mesh.has_value();
                        });
                    const auto uniqueGroups =
                        std::ranges::count_if(resolved->groups, [](const auto& group) {
                            return group.logicalCandidates.size() == 1;
                        });
                    const auto ambiguousGroups =
                        std::ranges::count_if(resolved->groups, [](const auto& group) {
                            return group.logicalCandidates.size() > 1;
                        });
                    const auto exactGroups =
                        std::ranges::count_if(resolved->groups, [](const auto& group) {
                            return group.ExactKey().has_value();
                        });
                    auto result = std::make_shared<const ResolvedTargetAppearance>(
                        ResolvedTargetAppearance{std::move(*resolved), std::move(baseline)});

                    if (relevance.stop_requested() || target.token.stop_requested()) {
                        sink->debug(
                            "Live discarded; request={}; context={}; record={}; reason=superseded",
                            id, path, target.item.record);
                        return;
                    }

                    publication->result.store(result);
                    const auto& observed = result->observed;
                    sink->debug(
                        "Live resolved; request={}; context={}; record={}; seed={}; weapon={}; "
                        "components={}; meshes={}; groups={}; parts={}; records={}; "
                        "exactGroups={}; uniqueCandidates={}; sharedCandidates={}; tables={}; "
                        "workerThread={}",
                        id, path, target.item.record, target.item.seed,
                        observed.assembly.identity.weapon.hash, observed.assembly.components.size(),
                        meshes, observed.groups.size(),
                        observed.composition ? observed.composition->parts.size() : 0,
                        observed.records.size(), exactGroups, uniqueGroups, ambiguousGroups,
                        observed.catalogueScopes.size(), GetCurrentThreadId());
                    sink->debug("Reconciliation baseline; request={}; context={}; preserved={}; "
                                "comparisons={}; neededDefinitions={}; workerThread={}",
                                id, path, result->baseline.preservedCurrent.size(),
                                result->baseline.comparisons.size(),
                                result->baseline.neededDefinitions.size(), GetCurrentThreadId());
                    // Delivery is an event, not an idle observer. Available native tasks run
                    // before coordinator destruction; Close cancels relevance and native admission.
                    static_cast<void>(post([coordinator, execution, context, relevance,
                                            sink](NativeAccess access) noexcept {
                        if (access != NativeAccess::Available || relevance.stop_requested()) {
                            return;
                        }

                        try {
                            if (context == TargetContext::World) {
                                coordinator->meshResumeOpportunity = true;
                            }

                            coordinator->ReconcileIntent(context, *execution);
                        } catch (...) {
                            try {
                                sink->error("Intent delivery failed");
                            } catch (...) {
                                return;
                            }
                        }
                    }));
                } else if (const auto* failure =
                               std::get_if<LiveAppearanceResolutionPipeline::Failed>(&outcome)) {
                    // The LR recipe rejects a foreign owner/item before any composition
                    // or catalogue work. The initial rejected snapshot is retained in partial.
                    if (failure->partial.assembly && !failure->partial.resolvedQuery &&
                        !MatchesIdentity(failure->partial.assembly->identity, expected)) {
                        LogIdentityMismatch(*sink, id, path, target,
                                            failure->partial.assembly->identity);
                        LogFailure(*sink, "Identity lookup", id, target.item.record, *failure);
                        return;
                    }

                    LogFailure(*sink, path, id, target.item.record, *failure);
                } else {
                    sink->debug("Live cancelled; request={}; context={}; record={}", id, path,
                                target.item.record);
                }
            } catch (...) {
                // A completion must not throw across the worker host, even if logging fails.
                publication->result.store(nullptr);
                try {
                    sink->error("Resolution delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    request.Link();

    if (!request.operation) {
        logger->debug("Live admission rejected; request={}; context={}; record={}", id, path,
                      target.item.record);
    }
}

void ResolutionCoordinator::SubmitCatalogue(CatalogueRequest& request, ExecutionHost& host)
{
    const auto target = request.target;
    const auto relevance = request.relevance.get_token();
    const auto id = request.stamp.id;
    RED4ext::TweakDBID record;
    record.value = target.item.record;
    logger->debug("Catalogue request; request={}; epoch={}; record={}; seed={}", id,
                  request.stamp.epoch, target.item.record, target.item.seed);
    request.operation = host.Submit(
        authoredPipeline,
        AppearanceResolutionRecipe{
            RecordAppearanceSource{record, {FactoryCatalogueScope::WeaponAppearances}}},
        {},
        [sink = logger, publication = request.publication, target, relevance,
         id](AppearanceResolutionPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || target.token.stop_requested()) {
                    sink->debug("Catalogue discarded; request={}; record={}; reason=superseded", id,
                                target.item.record);
                    return;
                }

                if (auto* resolved = std::get_if<AppearanceResolutionResult>(&outcome)) {
                    if (auto* candidates = std::get_if<ResolvedAppearanceCatalogue>(resolved)) {
                        sink->debug("Catalogue resolved; request={}; record={}; provider={}; "
                                    "definitions={}; workerThread={}",
                                    id, target.item.record, candidates->catalogue.provider.hash,
                                    candidates->catalogue.definitions.size(), GetCurrentThreadId());
                        publication->result.store(
                            std::make_shared<const ResolvedAppearanceCatalogue>(
                                std::move(*candidates)));
                    }
                } else if (const auto* failure =
                               std::get_if<AppearanceResolutionPipeline::Failed>(&outcome)) {
                    LogFailure(*sink, "Catalogue", id, target.item.record, *failure);
                } else {
                    sink->debug("Catalogue cancelled; request={}; record={}", id,
                                target.item.record);
                }
            } catch (...) {
                // A completion must not throw across the worker host, even if logging fails.
                publication->result.store(nullptr);
                try {
                    sink->error("Resolution delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    request.Link();

    if (!request.operation) {
        logger->debug("Catalogue admission rejected; request={}; record={}", id,
                      target.item.record);
    }
}

void ResolutionCoordinator::Close(bool nativeAccess) noexcept
{
    cosmeticTrial.reset();
    worldMutationAllowed = false;
    if (automaticMeshTrial) {
        automaticMeshTrial->reply->Cancel();
        automaticMeshTrial.reset();
    }

    try {
        RetireDuplicateMesh(true, nativeAccess);
    } catch (...) {
        duplicateMesh.reset();
    }

    compositionRequest.reset();
    meshOperation.reset();
    const bool meshOutstanding = meshTrial.Outstanding();
    meshTrial.Close(nativeAccess);
    // Do not decrement SDK weak references once the verified engine context is unavailable.
    std::size_t abandoned = 0;
    if (!nativeAccess) {
        for (auto& held : intentBatches) {
            if (held.lifetime.Abandon()) {
                ++abandoned;
            }
        }
    }

    try {
        if (meshOutstanding) {
            logger->warn("Mesh trial context closed with unverified restoration.");
        }
        if (nativeAccess) {
            RetireExpiredIntentBatches();
        }

        if (abandoned != 0) {
            logger->warn("Intent lifetime backing retained until process exit; count={}",
                         abandoned);
        }

        ExpireIntent(true);
    } catch (...) {
        // Cancellation and owned-state release remain mandatory even if logging fails.
        intent.reset();
        intentBatches.clear();
        for (auto& request : intentRequests) {
            request.reset();
        }
    }

    equipment.reset();

    for (auto& selection : selections) {
        selection.reset();
    }

    for (auto& request : live) {
        request.reset();
    }

    catalogue.reset();
    auto& active = material->active;
    if (active) {
        // No engine access from Close or unload. Do not claim restoration on context loss.
        const auto request = active->request;
        const auto weapon = active->batch.baseline.identity.weapon.hash;
        active.reset();
        try {
            logger->warn("Material restoration unverified; request={}; weapon={}; "
                         "reason=context-closed; batch discarded",
                         request, weapon);
        } catch (...) {
            return;
        }
    }
}

std::shared_ptr<const ResolvedTargetAppearance>
ResolutionCoordinator::Live(TargetContext context) const noexcept
{
    const auto& request = live[static_cast<std::size_t>(context)];
    return request ? request->Result() : nullptr;
}

std::shared_ptr<const ResolvedAppearanceCatalogue> ResolutionCoordinator::Catalogue() const noexcept
{
    return catalogue ? catalogue->Result() : nullptr;
}

void ResolutionCoordinator::QueryEquipped(std::int32_t slot, const LifecycleCoordinator& lifecycle,
                                          ExecutionHost& host,
                                          const std::shared_ptr<AppearanceQueryReply>& reply)
{
    const auto session = lifecycle.SessionToken();
    if (!session || !lifecycle.SessionReady() || slot < 1 || slot > 3) {
        reply->Publish("Query rejected: enter gameplay and choose weapon slot 1, 2 or 3.");
        return;
    }

    equipment.reset();
    equipment.emplace(reply);
    const auto& world = live[static_cast<std::size_t>(TargetContext::World)];
    const auto observation = world ? world->Result() : nullptr;
    const auto observationToken = world ? world->relevance.get_token() : std::stop_token{};
    const auto id = ++nextRequestId;
    logger->info("Equipment query; request={}; slot={}; epoch={}", id, slot, lifecycle.Epoch());
    equipment->operation = host.Submit(
        equipmentPipeline, {slot - 1, *session}, {},
        [sink = logger, post = native, reply, session = *session, id, slot, observation,
         observationToken](EquippedWeaponAppearancePipeline::Outcome outcome) noexcept {
            try {
                if (session.stop_requested() || reply->Token().stop_requested()) {
                    return;
                }

                if (auto* resolved = std::get_if<EquippedWeaponAppearance>(&outcome)) {
                    const auto parts =
                        resolved->composition ? resolved->composition->parts.size() : 0;
                    const auto record =
                        resolved->slot.item ? resolved->slot.item->item.tdbid.value : 0;
                    const auto seed = resolved->slot.item ? resolved->slot.item->item.rngSeed : 0;
                    const auto item =
                        resolved->slot.item ? resolved->slot.item->item : RED4ext::ItemID{};
                    const auto available =
                        std::ranges::count_if(resolved->providers, [](const auto& provider) {
                            return std::holds_alternative<AppearanceCatalogue>(provider.read);
                        });
                    sink->info("Equipment resolved; request={}; slot={}; record={}; seed={}; "
                               "counter={}; structure={}; flags={}; parts={}; records={}; "
                               "providers={}; catalogues={}; workerThread={}",
                               id, slot, record, seed, item.uniqueCounter, item.structure,
                               item.flags, parts, resolved->records.size(),
                               resolved->providers.size(), available, GetCurrentThreadId());
                    // CName text belongs to the engine. Resolve it only on the verified context;
                    // publish an owned string to CET, not native objects or a delayed log dump.
                    auto owned = std::make_shared<EquippedWeaponAppearance>(std::move(*resolved));
                    if (!post([reply, session, owned, observation, sink, id,
                               observationToken](NativeAccess access) noexcept {
                            try {
                                if (session.stop_requested() || reply->Token().stop_requested()) {
                                    return;
                                }

                                if (access == NativeAccess::Available) {
                                    const auto report = DescribeFinishes(*sink, id, *owned);
                                    const auto live =
                                        observationToken.stop_requested() ? nullptr : observation;
                                    reply->Publish(report + "\n" + DescribeEquipment(*owned, live));
                                } else {
                                    reply->Publish("Native display context unavailable.");
                                }
                            } catch (...) {
                                reply->Cancel();
                            }
                        })) {
                        reply->Publish("Native display admission rejected.");
                    }
                } else if (const auto* failure =
                               std::get_if<EquippedWeaponAppearancePipeline::Failed>(&outcome)) {
                    LogFailure(*sink, "Equipment", id, 0, *failure);
                    reply->Publish(DescribeFailure("Equipment query", *failure));
                } else {
                    reply->Publish("Equipment query cancelled.");
                }
            } catch (...) {
                reply->Cancel();
            }
        });
    if (!equipment->operation) {
        reply->Publish("Equipment query admission rejected.");
        return;
    }

    equipment->replyStop.emplace(reply->Token(), [request = &*equipment] {
        if (request->operation) {
            request->operation->Cancel();
        }
    });
    equipment->sessionStop.emplace(*session, [reply] { reply->Cancel(); });
}

void ResolutionCoordinator::SelectEquipped(
    std::int32_t slot, RED4ext::TweakDBID partSlot, RED4ext::CName definition,
    const LifecycleCoordinator& lifecycle, ExecutionHost& host,
    const std::shared_ptr<AppearanceQueryReply>& reply, bool apply, bool automatic,
    bool visibilityProbe, RED4ext::CName probeComponent, RED4ext::CName probeAppearance,
    bool resourcePlan, bool applyCorrespondence)
{
    const auto reject = [&](std::string reason) {
        logger->info("Equipment selection rejected; slot={}; partSlot={}; reason={}", slot,
                     partSlot.value, reason);
        reply->Publish(std::move(reason));
    };
    const auto session = lifecycle.SessionToken();
    if (!session || !lifecycle.SessionReady() || slot < 1 || slot > 3 || definition.IsNone()) {
        reject("Selection rejected: invalid slot/definition or gameplay not ready.");
        return;
    }

    if (meshTrial.Active()) {
        reject("Selection rejected: finish or discard the mesh resource trial first.");
        return;
    }

    material->DiscardExpired(*logger);
    if ((automatic && intent) || (apply && (intent || !intentBatches.empty()))) {
        reject("Selection rejected: clear automatic intent or finish retained restoration first.");
        return;
    }

    if (resourcePlan && (apply || automatic || intent || !intentBatches.empty())) {
        reject("Authored resource selection requires no outstanding appearance intent.");
        return;
    }

    if (applyCorrespondence &&
        (!resourcePlan || !worldMutationAllowed || lifecycle.PreviewOpen() || automaticMeshTrial)) {
        reject("DFI requires a drawn world weapon outside inventory; no write.");
        return;
    }

    if (material->active) {
        reject("Selection rejected: restore the outstanding material batch first.");
        return;
    }

    const auto equipped = ReadEquippedWeapon(slot - 1, *session);
    const auto* weapon = std::get_if<EquippedWeaponSlot>(&equipped);
    if (!weapon) {
        const auto& failed = std::get<InstalledCompositionFailure>(equipped);
        reject(
            "Equipment lookup failed; code=" + std::to_string(static_cast<unsigned>(failed.error)) +
            "; methodHash=" + std::to_string(failed.method.hash));
        return;
    }

    const auto& currentSlot = live[static_cast<std::size_t>(TargetContext::World)];
    const auto* current = currentSlot ? &*currentSlot : nullptr;
    const auto snapshot = current ? current->Result() : nullptr;
    const auto& item = weapon->item;
    if (!current || !snapshot || !item ||
        !MatchesIdentity(snapshot->observed.assembly.identity, *item)) {
        reject("Draw the weapon in that slot and wait for its current world resolution.");
        return;
    }

    const auto& observed = snapshot->observed;
    const auto& composition = observed.composition;
    if (!composition) {
        reject("Selection rejected: installed composition not observed.");
        return;
    }

    const auto& parts = composition->parts;
    std::optional<std::size_t> partIndex;
    if (partSlot.IsValid()) {
        const auto found = std::ranges::find(parts, partSlot, &InstalledPart::slot);
        if (found == parts.end() ||
            std::ranges::count(parts, partSlot, &InstalledPart::slot) != 1) {
            reject("Selection rejected: no unique installed part for that slot.");
            return;
        }

        partIndex = static_cast<std::size_t>(found - parts.begin());
    }

    const auto logical =
        std::ranges::find(observed.logical, partIndex, &LogicalAppearanceOccurrence::partIndex);
    if (logical == observed.logical.end()) {
        reject("Selection rejected: logical occurrence not observed.");
        return;
    }

    const auto logicalIndex = static_cast<std::size_t>(logical - observed.logical.begin());
    std::optional<std::size_t> groupIndex;
    for (std::size_t index = 0; index < observed.groups.size(); ++index) {
        const auto& group = observed.groups[index];
        if (!group.ExactKey() || group.logicalCandidates.size() != 1 ||
            group.logicalCandidates.front() != logicalIndex) {
            continue;
        }

        if (groupIndex) {
            reject("Selection rejected: multiple observed groups for this part.");
            return;
        }

        groupIndex = index;
    }

    if (!groupIndex) {
        reject("Selection rejected: no uniquely associated observed provider group.");
        return;
    }

    if (automatic) {
        auto visibility = VisibilityProbe::None;
        if (visibilityProbe) {
            if (definition == RED4ext::CName("mask")) {
                visibility = VisibilityProbe::ChunkMask;
            } else if (definition == RED4ext::CName("disable")) {
                visibility = VisibilityProbe::Disable;
            } else if (definition == RED4ext::CName("maskDisable")) {
                visibility = VisibilityProbe::MaskDisable;
            } else if (definition == RED4ext::CName("combined") && !probeAppearance.IsNone()) {
                visibility = VisibilityProbe::Combined;
            } else {
                reject("Visibility probe requires mask, disable, maskDisable or a combined "
                       "material target.");
                return;
            }
        }

        const auto key = observed.groups[*groupIndex].ExactKey();
        if (!partIndex || !key) {
            reject("Intent requires one uniquely associated installed part.");
            return;
        }

        if (visibilityProbe) {
            const auto& group = observed.groups[*groupIndex];
            const auto eligible = std::ranges::count_if(group.componentIndices, [&](auto ordinal) {
                const auto& descriptor = observed.assembly.components[ordinal].descriptor;
                return descriptor.name == probeComponent && descriptor.enabled && descriptor.mesh &&
                       descriptor.mesh->chunkMask != 0 &&
                       (visibility != VisibilityProbe::Combined ||
                        descriptor.mesh->appearance != probeAppearance);
            });
            if (probeComponent.IsNone() || eligible != 1) {
                reject("Visibility probe requires one enabled mesh with that component name.");
                return;
            }
        }

        const auto id = ++nextRequestId;
        intent.emplace(
            AppearanceIntent{*item,
                             parts[*partIndex],
                             {key->provider, visibilityProbe ? key->definition : definition},
                             slot,
                             id,
                             *session,
                             visibility,
                             probeComponent,
                             probeAppearance});
        logger->info(
            "Intent set; intent={}; slot={}; record={}; seed={}; partSlot={}; "
            "provider={}; definition={}; visibilityProbe={}; component={}; probeAppearance={}",
            id, slot, item->item.tdbid.value, item->item.rngSeed, partSlot.value,
            key->provider.hash, definition.hash, static_cast<unsigned>(visibility),
            probeComponent.hash, probeAppearance.hash);
        reply->Publish(
            visibilityProbe
                ? "[Temporary] Visibility probe set; clear intent to restore."
                : "Session appearance intent set; world and preview reconcile on observation.");
        ReconcileIntent(TargetContext::World, host);
        ReconcileIntent(TargetContext::Preview, host);
        return;
    }

    static_cast<void>(Select(TargetContext::World, current->stamp.id, *groupIndex, definition, host,
                             *session, reply, apply, slot, resourcePlan, applyCorrespondence));
}

bool ResolutionCoordinator::Select(TargetContext context, std::uint64_t observationId,
                                   std::size_t groupIndex, RED4ext::CName definition,
                                   ExecutionHost& host, const std::stop_token& session,
                                   const std::shared_ptr<AppearanceQueryReply>& reply, bool apply,
                                   std::int32_t equipmentSlot, bool resourcePlan,
                                   bool applyCorrespondence)
{
    const auto index = static_cast<std::size_t>(context);
    const auto& slot = live[index];
    const auto* current = slot ? &*slot : nullptr;
    const auto snapshot = current ? current->Result() : nullptr;
    if (!current || !snapshot || current->stamp.id != observationId ||
        groupIndex >= snapshot->observed.groups.size() || definition.IsNone()) {
        logger->info("Selection rejected; context={}; observation={}; group={}; "
                     "reason=stale-or-invalid",
                     ContextName(context), observationId, groupIndex);
        reply->Publish("Selection rejected: live observation changed or invalid request.");
        return false;
    }

    const auto key = snapshot->observed.groups[groupIndex].ExactKey();
    if (!key) {
        logger->info("Selection rejected; observation={}; group={}; reason=incomplete-stamp",
                     observationId, groupIndex);
        reply->Publish("Selection rejected: incomplete provider stamp.");
        return false;
    }

    auto& selection = selections[index];
    selection.reset();
    selection.emplace(current->target, current->relevance.get_token(),
                      RequestStamp{++nextRequestId, current->stamp.epoch});
    selection->reply = reply;

    const auto id = selection->stamp.id;
    const auto relevance = selection->relevance.get_token();
    const auto targetToken = selection->target.token;
    const auto demand = selection->demand;
    const auto path = ContextName(context);

    // Keep the exact immutable observation alive without copying it or holding the coordinator.
    auto observation = std::shared_ptr<const ResolvedLiveAppearance>(snapshot, &snapshot->observed);
    const AppearanceDefinitionKey desired{key->provider, definition};
    const auto record = snapshot->observed.assembly.identity.item.tdbid.value;
    logger->info("Selection request; request={}; observation={}; context={}; provider={}; "
                 "current={}; desired={}",
                 id, observationId, path, key->provider.hash, key->definition.hash,
                 definition.hash);
    selection->operation = host.Submit(
        reconciliationPipeline,
        AppearanceReconciliationRecipe{
            std::move(observation), {{*key, desired, {}, resourcePlan}}, resourcePlan},
        {},
        [sink = logger, publication = selection->publication, reply, relevance, targetToken, demand,
         session, id, observationId, path, record, apply, equipmentSlot, resourcePlan,
         applyCorrespondence, coordinator = this, post = native,
         material = material](AppearanceReconciliationPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || targetToken.stop_requested() ||
                    demand.stop_requested() || session.stop_requested()) {
                    sink->info("Selection discarded; request={}; observation={}; reason=superseded",
                               id, observationId);
                    return;
                }

                if (auto* resolved = std::get_if<ResolvedAppearanceReconciliation>(&outcome)) {
                    // Diagnostic metadata belongs to this delivery, not the retained selection.
                    auto diagnostic = std::move(resolved->inspection);
                    resolved->inspection.reset();
                    auto result = std::make_shared<const ResolvedAppearanceReconciliation>(
                        std::move(*resolved));
                    if (relevance.stop_requested() || targetToken.stop_requested() ||
                        demand.stop_requested() || session.stop_requested()) {
                        sink->info(
                            "Selection discarded; request={}; observation={}; reason=superseded",
                            id, observationId);
                        return;
                    }

                    publication->result.store(result);
                    std::ostringstream display;
                    display << "Read-only comparison complete. Preserved occurrences: "
                            << result->comparison.preservedCurrent.size() << "\n";
                    for (const auto& group : result->comparison.comparisons) {
                        const auto materials =
                            std::ranges::count_if(group.pairs, [](const auto& pair) {
                                return pair.difference == ComponentDifference::MeshAppearanceOnly;
                            });
                        const auto structural =
                            std::ranges::count_if(group.pairs, [](const auto& pair) {
                                return pair.difference == ComponentDifference::OtherFields;
                            });
                        const auto masks =
                            std::ranges::count(group.pairs, ComponentDifference::ChunkMaskOnly,
                                               &ComponentCorrespondence::difference);
                        const auto toggles =
                            std::ranges::count(group.pairs, ComponentDifference::EnabledOnly,
                                               &ComponentCorrespondence::difference);
                        const auto combined = std::ranges::count(
                            group.pairs, ComponentDifference::CombinedVisualFields,
                            &ComponentCorrespondence::difference);
                        display << "Status=" << static_cast<unsigned>(group.status)
                                << "; pairs=" << group.pairs.size()
                                << "; material-only=" << materials << "; mask-only=" << masks
                                << "; enabled-only=" << toggles << "; combined=" << combined
                                << "; other fields=" << structural
                                << "; unmatched current/desired=" << group.unmatchedCurrent.size()
                                << "/" << group.unmatchedDesired.size()
                                << "; ambiguous current/desired=" << group.ambiguousCurrent.size()
                                << "/" << group.ambiguousDesired.size() << "\n";
                        sink->info("Selection comparison; request={}; status={}; pairs={}; "
                                   "materialOnly={}; maskOnly={}; enabledOnly={}; "
                                   "combinedVisual={}; otherFields={}; "
                                   "unmatchedCurrent={}; "
                                   "unmatchedDesired={}; ambiguousCurrent={}; ambiguousDesired={}",
                                   id, static_cast<unsigned>(group.status), group.pairs.size(),
                                   materials, masks, toggles, combined, structural,
                                   group.unmatchedCurrent.size(), group.unmatchedDesired.size(),
                                   group.ambiguousCurrent.size(), group.ambiguousDesired.size());
                    }

                    if (resourcePlan) {
                        const auto plan = PlanComponentBatch(*result);
                        std::array<std::size_t, std::variant_size_v<IronFixer::ComponentValue>>
                            properties{};
                        std::size_t resourcePairs = 0;
                        for (const auto& group : result->comparison.comparisons) {
                            resourcePairs +=
                                std::ranges::count_if(group.pairs, [](const auto& pair) {
                                    return pair.difference ==
                                               ComponentDifference::MeshResourceOnly ||
                                           pair.difference ==
                                               ComponentDifference::MeshResourceAndChunkMask ||
                                           pair.difference ==
                                               ComponentDifference::MeshResourceAndVisualFields;
                                });
                        }

                        const auto* batch = std::get_if<ComponentBatch>(&plan);
                        if (batch) {
                            for (const auto& change : batch->changes) {
                                ++properties[change.desired.index()];
                                sink->info("[Temporary] [ARR] planned step; request={}; "
                                           "occurrence={}; property={}",
                                           id, change.occurrence, change.desired.index());
                            }
                        }

                        const auto status =
                            batch ? "ready"
                            : std::get<ComponentPlanStatus>(plan) == ComponentPlanStatus::NoChanges
                                ? "no-changes"
                            : std::get<ComponentPlanStatus>(plan) ==
                                    ComponentPlanStatus::UnsupportedComparison
                                ? "unsupported-comparison"
                                : "invalid-batch";
                        sink->info("[Temporary] [ARR] worker plan; request={}; status={}; "
                                   "resourcePairs={}; "
                                   "changes={}; appearance={}; mask={}; enabled={}; resource={}; "
                                   "attempted=0; workerThread={}",
                                   id, status, resourcePairs, batch ? batch->changes.size() : 0,
                                   properties[0], properties[1], properties[2], properties[3],
                                   GetCurrentThreadId());
                        display << "[ARR] Read-only plan: " << status
                                << "; resourcePairs=" << resourcePairs
                                << "; changes=" << (batch ? batch->changes.size() : 0)
                                << "; appearance=" << properties[0] << "; mask=" << properties[1]
                                << "; enabled=" << properties[2] << "; resource=" << properties[3]
                                << ". No write; see log.";
                        if (!diagnostic) {
                            reply->Publish("Correspondence inspection unavailable; no write.");
                            return;
                        }

                        const auto& inspection = *diagnostic;
                        const auto& crossName = inspection.crossName;
                        std::size_t candidateCount = 0;
                        std::size_t competing = 0;
                        std::size_t withoutCurrent = 0;
                        std::size_t withoutDesired = 0;
                        std::size_t skipped = 0;
                        for (const auto& group : crossName) {
                            candidateCount += group.candidates.size();
                            competing +=
                                std::ranges::count_if(group.candidates, [](const auto& candidate) {
                                    return candidate.currentOptions > 1 ||
                                           candidate.desiredOptions > 1;
                                });
                            withoutCurrent += group.currentWithoutCandidates.size();
                            withoutDesired += group.desiredWithoutCandidates.size();
                            skipped += group.status != CrossNameStatus::Enumerated ? 1 : 0;
                        }

                        sink->info("[Temporary] [CCC] worker evidence; request={}; candidates={}; "
                                   "competing={}; currentWithoutCandidates={}; "
                                   "desiredWithoutCandidates={}; "
                                   "skippedGroups={}; accepted=0; attempted=0; workerThread={}",
                                   id, candidateCount, competing, withoutCurrent, withoutDesired,
                                   skipped, GetCurrentThreadId());
                        display << "\n[CCC] Hypotheses: " << candidateCount
                                << "; competing=" << competing
                                << "; without candidates current/desired=" << withoutCurrent << "/"
                                << withoutDesired << "; skippedGroups=" << skipped
                                << "; accepted=0. No write; see log.";
                        const auto& structural = inspection.structural;
                        std::size_t resourceAnchors = 0;
                        std::size_t singletons = 0;
                        std::size_t propagated = 0;
                        std::size_t residual = 0;
                        std::size_t unresolvedCurrent = 0;
                        std::size_t unresolvedDesired = 0;
                        std::size_t conflicts = 0;
                        std::size_t linkConflicts = 0;
                        std::size_t noResidualCurrent = 0;
                        std::size_t noResidualDesired = 0;
                        for (const auto& group : structural) {
                            for (const auto& hypothesis : group.hypotheses) {
                                if (hypothesis.reason == StructuralReason::ResourceAnchor) {
                                    ++resourceAnchors;
                                } else if (hypothesis.reason ==
                                           StructuralReason::ReciprocalSingleton) {
                                    ++singletons;
                                } else {
                                    ++propagated;
                                }
                            }

                            residual += group.residualCandidates.size();
                            unresolvedCurrent += group.unresolvedCurrent.size();
                            unresolvedDesired += group.unresolvedDesired.size();
                            conflicts += group.competingProposals.size();
                            linkConflicts += group.inconsistentLinks.size();
                            noResidualCurrent += group.currentWithoutResidual.size();
                            noResidualDesired += group.desiredWithoutResidual.size();
                        }

                        sink->info(
                            "[Temporary] [SCR] worker refinement; request={}; resourceAnchors={}; "
                            "singletons={}; propagated={}; residual={}; unresolvedCurrent={}; "
                            "unresolvedDesired={}; proposalConflicts={}; linkConflicts={}; "
                            "currentWithoutResidual={}; desiredWithoutResidual={}; "
                            "accepted=0; attempted=0; workerThread={}",
                            id, resourceAnchors, singletons, propagated, residual,
                            unresolvedCurrent, unresolvedDesired, conflicts, linkConflicts,
                            noResidualCurrent, noResidualDesired, GetCurrentThreadId());
                        display << "\n[SCR] Supported hypotheses="
                                << resourceAnchors + singletons + propagated
                                << "; anchors=" << resourceAnchors << "; singletons=" << singletons
                                << "; propagated=" << propagated << "; residual=" << residual
                                << "; unresolved current/desired=" << unresolvedCurrent << "/"
                                << unresolvedDesired << "; proposal/link conflicts=" << conflicts
                                << "/" << linkConflicts << "; accepted=0. No write; see log.";
                        const auto compared = LogResourcePairs(*sink, id, inspection);
                        const auto loaded =
                            std::ranges::count_if(inspection.resources, [](const auto& entry) {
                                return std::holds_alternative<MeshResourceSnapshot>(entry.read);
                            });
                        sink->info(
                            "[Temporary] [RCE] worker evidence; request={}; distinctPaths={}; "
                            "observedPaths={}; loaded={}; pairs={}; compared={}; limitExceeded={}; "
                            "requestError={}; accepted=0; attempted=0; workerThread={}",
                            id, inspection.distinctPaths, inspection.resources.size(), loaded,
                            inspection.pairs.size(), compared, inspection.resourceLimitExceeded,
                            inspection.requestError ? static_cast<int>(*inspection.requestError)
                                                    : -1,
                            GetCurrentThreadId());
                        display << "\n[RCE] Resource evidence: paths=" << inspection.distinctPaths
                                << "; loaded=" << loaded << "; pairs=" << inspection.pairs.size()
                                << "; compared=" << compared
                                << "; limitExceeded=" << inspection.resourceLimitExceeded
                                << "; requestError="
                                << (inspection.requestError
                                        ? static_cast<int>(*inspection.requestError)
                                        : -1)
                                << "; accepted=0. No write; see log.";
                        std::size_t combinedSupported = 0;
                        std::size_t boneAndBounds = 0;
                        std::size_t chunkTies = 0;
                        std::size_t combinedResidual = 0;
                        std::size_t combinedCurrent = 0;
                        std::size_t combinedDesired = 0;
                        std::size_t combinedConflicts = 0;
                        std::size_t combinedLinkConflicts = 0;
                        std::size_t retainedBaseline = 0;
                        for (std::size_t index = 0; index < inspection.combined.size(); ++index) {
                            const auto& group = inspection.combined[index];
                            combinedSupported += group.hypotheses.size();
                            combinedResidual += group.residualCandidates.size();
                            combinedCurrent += group.unresolvedCurrent.size();
                            combinedDesired += group.unresolvedDesired.size();
                            combinedConflicts += group.competingProposals.size();
                            combinedLinkConflicts += group.inconsistentLinks.size();
                            for (const auto& hypothesis : group.hypotheses) {
                                if (hypothesis.reason == StructuralReason::BoneOverlapAndBounds) {
                                    ++boneAndBounds;
                                } else if (hypothesis.reason ==
                                           StructuralReason::BoundsTieChunkPattern) {
                                    ++chunkTies;
                                }

                                if (std::ranges::find(inspection.structural[index].hypotheses,
                                                      hypothesis.candidateIndex,
                                                      &StructuralHypothesis::candidateIndex) !=
                                    inspection.structural[index].hypotheses.end()) {
                                    ++retainedBaseline;
                                }
                            }
                        }

                        sink->info(
                            "[Temporary] [CCR] worker refinement; request={}; supported={}; "
                            "baseline={}; retainedBaseline={}; boneAndBounds={}; chunkTies={}; "
                            "residual={}; unresolvedCurrent={}; unresolvedDesired={}; "
                            "proposalConflicts={}; linkConflicts={}; accepted=0; attempted=0; "
                            "workerThread={}",
                            id, combinedSupported, resourceAnchors + singletons + propagated,
                            retainedBaseline, boneAndBounds, chunkTies, combinedResidual,
                            combinedCurrent, combinedDesired, combinedConflicts,
                            combinedLinkConflicts, GetCurrentThreadId());
                        display << "\n[CCR] Supported hypotheses=" << combinedSupported
                                << "; retained baseline=" << retainedBaseline
                                << "; bone+bounds=" << boneAndBounds << "; chunk ties=" << chunkTies
                                << "; residual=" << combinedResidual
                                << "; unresolved current/desired=" << combinedCurrent << "/"
                                << combinedDesired
                                << "; proposal/link conflicts=" << combinedConflicts << "/"
                                << combinedLinkConflicts << "; accepted=0. No write; see log.";
                        const auto residualEvidence = InspectResidualCorrespondence(inspection);
                        display << '\n'
                                << LogResidualEvidence(*sink, id, inspection, residualEvidence);
                        auto projected = InspectCorrespondencePlan(
                            *result, inspection,
                            applyCorrespondence
                                ? CorrespondencePlanningMode::ExperimentalPartialBatch
                                : CorrespondencePlanningMode::Inspect,
                            residualEvidence);
                        std::array<std::size_t, std::variant_size_v<IronFixer::ComponentValue>>
                            projectedProperties{};
                        std::size_t exactPairs = 0;
                        std::size_t crossPairs = 0;
                        std::size_t residualPairs = 0;
                        std::size_t rigidCandidates = 0;
                        std::size_t rigidProposed = 0;
                        std::size_t unchanged = 0;
                        std::size_t proposed = 0;
                        std::size_t unsupported = 0;
                        std::size_t retainedBindings = 0;
                        std::size_t unmatchedCurrent = 0;
                        std::size_t unmatchedDesired = 0;
                        std::size_t ambiguousCurrent = 0;
                        std::size_t ambiguousDesired = 0;
                        const auto pairStatus = [](CorrespondencePlanStatus status) {
                            switch (status) {
                            case CorrespondencePlanStatus::Unchanged:
                                return "unchanged";
                            case CorrespondencePlanStatus::Proposed:
                                return "proposed";
                            case CorrespondencePlanStatus::UnsupportedFields:
                                return "unsupported-fields";
                            case CorrespondencePlanStatus::UnsupportedResourceClass:
                                return "unsupported-resource-class";
                            case CorrespondencePlanStatus::ResourceEvidenceUnavailable:
                                return "resource-evidence-unavailable";
                            case CorrespondencePlanStatus::AppearanceUnavailable:
                                return "appearance-unavailable";
                            case CorrespondencePlanStatus::InvalidValues:
                                return "invalid-values";
                            }
                            return "unknown";
                        };
                        for (std::size_t index = 0; index < projected.groups.size(); ++index) {
                            const auto& group = projected.groups[index];
                            unmatchedCurrent += group.unmatchedCurrent.size();
                            unmatchedDesired += group.unmatchedDesired.size();
                            ambiguousCurrent += group.ambiguousCurrent.size();
                            ambiguousDesired += group.ambiguousDesired.size();
                            for (const auto& pair : group.pairs) {
                                if (pair.crossName) {
                                    ++crossPairs;
                                } else {
                                    ++exactPairs;
                                }

                                residualPairs += pair.residual ? 1 : 0;
                                if (pair.rigidResource) {
                                    ++rigidCandidates;
                                    rigidProposed +=
                                        pair.status == CorrespondencePlanStatus::Proposed ? 1 : 0;
                                }
                                retainedBindings += pair.retainedDifferentBindings ? 1 : 0;
                                if (pair.status == CorrespondencePlanStatus::Unchanged) {
                                    ++unchanged;
                                } else if (pair.status == CorrespondencePlanStatus::Proposed) {
                                    ++proposed;
                                } else {
                                    ++unsupported;
                                }

                                sink->info("[Temporary] [CRP] pair; request={}; target={}; "
                                           "current={}; desired={}; crossName={}; "
                                           "retainedDifferentBindings={}; residual={}; "
                                           "rigidResource={}; status={}",
                                           id, index, pair.current, pair.desired, pair.crossName,
                                           pair.retainedDifferentBindings, pair.residual,
                                           pair.rigidResource, pairStatus(pair.status));
                            }

                            for (const auto occurrence : group.unmatchedCurrent) {
                                sink->info("[Temporary] [CRP] unmatched; request={}; target={}; "
                                           "side=current; occurrence={}; preserved=true",
                                           id, index, occurrence);
                            }

                            for (const auto occurrence : group.unmatchedDesired) {
                                sink->info("[Temporary] [CRP] unmatched; request={}; target={}; "
                                           "side=desired; occurrence={}; injection=false",
                                           id, index, occurrence);
                            }
                        }

                        for (const auto& change : projected.changes) {
                            ++projectedProperties[change.desired.index()];
                            const auto value = std::visit(
                                [](const auto& entry) -> std::uint64_t {
                                    using Value = std::decay_t<decltype(entry)>;
                                    if constexpr (std::is_same_v<Value, RED4ext::CName> ||
                                                  std::is_same_v<Value, RED4ext::ResourcePath>) {
                                        return entry.hash;
                                    } else if constexpr (std::is_same_v<
                                                             Value, IronFixer::LocalPositionBits>) {
                                        return 0; // LTA is not emitted by this planner.
                                    } else {
                                        return static_cast<std::uint64_t>(entry);
                                    }
                                },
                                change.desired);
                            sink->info(
                                "[Temporary] [CRP] projected step; request={}; occurrence={}; "
                                "property={}; desired={}",
                                id, change.occurrence, change.desired.index(), value);
                        }

                        const auto projectionStatus =
                            projected.projectionStatus == ProjectionStatus::Valid ? "valid"
                            : projected.projectionStatus == ProjectionStatus::NoChanges
                                ? "no-changes"
                            : projected.projectionStatus == ProjectionStatus::Invalid
                                ? "invalid"
                                : "unavailable";
                        sink->info("[Temporary] [CRP] worker projection; request={}; status={}; "
                                   "complete={}; exactPairs={}; crossPairs={}; unchanged={}; "
                                   "proposedPairs={}; unsupportedPairs={}; retainedBindings={}; "
                                   "unmatchedCurrent={}; unmatchedDesired={}; ambiguousCurrent={}; "
                                   "ambiguousDesired={}; preservedOutside={}; changes={}; "
                                   "appearance={}; mask={}; enabled={}; resource={}; "
                                   "accepted=0; attempted=0; workerThread={}",
                                   id, projectionStatus, projected.complete, exactPairs, crossPairs,
                                   unchanged, proposed, unsupported, retainedBindings,
                                   unmatchedCurrent, unmatchedDesired, ambiguousCurrent,
                                   ambiguousDesired, result->comparison.preservedCurrent.size(),
                                   projected.changes.size(), projectedProperties[0],
                                   projectedProperties[1], projectedProperties[2],
                                   projectedProperties[3], GetCurrentThreadId());
                        if (!applyCorrespondence) {
                            sink->info(
                                "[Temporary] [RRP] Projection; request={}; residualPairs={}; "
                                "rigidCandidates={}; rigidProposed={}; rigidRejected={}; "
                                "accepted=0; attempted=0",
                                id, residualPairs, rigidCandidates, rigidProposed,
                                rigidCandidates - rigidProposed);
                        }

                        display << (applyCorrespondence ? "\n[RBA] Projection: "
                                                        : "\n[RRP] Projection: ")
                                << projectionStatus
                                << "; complete=" << (projected.complete ? "true" : "false")
                                << "; exact/cross pairs=" << exactPairs << "/" << crossPairs
                                << "; residual pairs=" << residualPairs
                                << "; unchanged/proposed/unsupported=" << unchanged << "/"
                                << proposed << "/" << unsupported
                                << "; retained bindings=" << retainedBindings
                                << "; unmatched current/desired=" << unmatchedCurrent << "/"
                                << unmatchedDesired << "; ambiguous=" << ambiguousCurrent << "/"
                                << ambiguousDesired << "; changes=" << projected.changes.size()
                                << "; appearance=" << projectedProperties[0]
                                << "; mask=" << projectedProperties[1]
                                << "; enabled=" << projectedProperties[2]
                                << "; resource=" << projectedProperties[3];
                        display << "; rigid candidates/proposed/rejected=" << rigidCandidates << "/"
                                << rigidProposed << "/" << rigidCandidates - rigidProposed
                                << ". No write; see log.";
                        if (!applyCorrespondence) {
                            const auto unmatched =
                                InspectUnmatchedComponents(*result, inspection, projected);
                            const auto regions =
                                InspectComponentSubtrees(*result, projected, unmatched);
                            const auto delta = InspectAuthoredCompositionDelta(*result, projected,
                                                                               unmatched, regions);
                            const auto transforms = InspectAuthoredTransforms(*result, projected);
                            display << '\n'
                                    << LogUnmatchedComponents(*sink, id, *result, unmatched) << '\n'
                                    << LogComponentSubtrees(*sink, id, regions) << '\n'
                                    << LogAuthoredCompositionDelta(*sink, id, delta, regions)
                                    << '\n'
                                    << LogAuthoredTransforms(*sink, id, transforms);
                        }
                        if (applyCorrespondence) {
                            sink->info("[Temporary] [RBA] worker admission; request={}; "
                                       "admitted={}; noOp={}; complete={}; residualPairs={}; "
                                       "changes={}; resource={}; rigidCandidates={}; "
                                       "rigidProposed={}; rigidRejected={}; attempted=0; "
                                       "workerThread={}",
                                       id, projected.admittedBatch.has_value(),
                                       projected.admittedNoOp, projected.complete, residualPairs,
                                       projected.changes.size(), projectedProperties[3],
                                       rigidCandidates, rigidProposed,
                                       rigidCandidates - rigidProposed, GetCurrentThreadId());
                        }

                        if (!post([sink, reply, result, relevance, targetToken, demand, session, id,
                                   coordinator, applyCorrespondence,
                                   batch = std::move(projected.admittedBatch),
                                   noOp = projected.admittedNoOp, text = display.str(),
                                   evidence = std::move(*diagnostic)](
                                      NativeAccess access) mutable noexcept {
                                try {
                                    if (relevance.stop_requested() ||
                                        targetToken.stop_requested() || demand.stop_requested() ||
                                        session.stop_requested() ||
                                        reply->Token().stop_requested()) {
                                        return;
                                    }

                                    if (access != NativeAccess::Available) {
                                        reply->Publish(
                                            "[ARR] Native display context unavailable; no write.");
                                        return;
                                    }

                                    LogAuthoredComparison(*sink, id, *result);
                                    LogCrossNameComparison(*sink, id, *result, evidence.crossName);
                                    LogStructuralRefinement(*sink, id, *result, evidence.crossName,
                                                            evidence.structural, "SCR");
                                    LogStructuralRefinement(*sink, id, *result, evidence.crossName,
                                                            evidence.combined, "CCR");
                                    LogResourceSnapshots(*sink, id, evidence.resources);
                                    if (applyCorrespondence) {
                                        if (!batch) {
                                            reply->Publish(
                                                text +
                                                (noOp ? "\n[DFI] Complete projection matches; no "
                                                        "write."
                                                      : "\n[DFI] Batch not admitted; no write."));
                                            return;
                                        }

                                        coordinator->StartAuthoredBatch(std::move(*batch), session,
                                                                        targetToken, reply->Token(),
                                                                        reply);
                                    } else {
                                        reply->Publish(text);
                                    }
                                } catch (...) {
                                    if (applyCorrespondence) {
                                        try {
                                            reply->Publish("[DFI] Native delivery failed; inspect "
                                                           "log before retry.");
                                        } catch (...) {
                                            reply->Cancel();
                                        }
                                    } else {
                                        reply->Cancel();
                                    }
                                }
                            })) {
                            reply->Publish("[ARR] Native display admission rejected; no write.");
                        }
                    } else if (apply) {
                        auto plan = PlanComponentBatch(*result);
                        if (auto* batch = std::get_if<ComponentBatch>(&plan)) {
                            if (!std::ranges::all_of(batch->changes, [](const auto& change) {
                                    return std::holds_alternative<RED4ext::CName>(change.desired);
                                })) {
                                reply->Publish("Use the session intent for component changes.");
                                return;
                            }

                            // Worker plans from immutable values. Only the verified context can
                            // acquire the exact assembly, retain its restoration batch and write.
                            // Observation demand gates admission, never the retained batch
                            // lifetime.
                            if (!post([batch = std::move(*batch), material, sink, reply, relevance,
                                       demand, session, id,
                                       equipmentSlot](NativeAccess access) mutable noexcept {
                                    try {
                                        if (access != NativeAccess::Available ||
                                            relevance.stop_requested() || demand.stop_requested() ||
                                            session.stop_requested() ||
                                            reply->Token().stop_requested()) {
                                            reply->Publish(
                                                "Apply cancelled or native context unavailable.");
                                            return;
                                        }

                                        material->Apply(std::move(batch), equipmentSlot, relevance,
                                                        session, *sink, *reply, id);
                                    } catch (...) {
                                        reply->Cancel();
                                    }
                                })) {
                                reply->Publish("Apply native admission rejected.");
                            }
                        } else {
                            const auto status = std::get<ComponentPlanStatus>(plan);
                            sink->info("Material plan not admitted; request={}; status={}", id,
                                       ErrorCode(status));
                            reply->Publish(status == ComponentPlanStatus::NoChanges
                                               ? "No component changes required."
                                               : "Apply rejected: comparison is not a supported "
                                                 "component batch.");
                        }
                    } else {
                        reply->Publish(display.str());
                    }
                    sink->info("Selection resolved; request={}; observation={}; context={}; "
                               "preserved={}; groups={}; neededDefinitions={}; workerThread={}",
                               id, observationId, path, result->comparison.preservedCurrent.size(),
                               result->comparison.comparisons.size(),
                               result->comparison.neededDefinitions.size(), GetCurrentThreadId());
                } else if (const auto* failure =
                               std::get_if<AppearanceReconciliationPipeline::Failed>(&outcome)) {
                    LogFailure(*sink, "Selection", id, record, *failure);
                    reply->Publish(DescribeFailure("Selection", *failure));
                } else {
                    reply->Publish("Selection cancelled.");
                    sink->info("Selection cancelled; request={}; observation={}", id,
                               observationId);
                }
            } catch (...) {
                publication->result.store(nullptr);
                try {
                    reply->Publish("Selection delivery failed.");
                    sink->error("Selection delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    selection->Link();
    if (!selection->operation) {
        logger->info("Selection admission rejected; request={}", id);
        reply->Publish("Selection admission rejected.");
        return false;
    }

    return true;
}

std::shared_ptr<const ResolvedAppearanceReconciliation>
ResolutionCoordinator::Reconciliation(TargetContext context) const noexcept
{
    const auto& selection = selections[static_cast<std::size_t>(context)];
    return selection ? selection->Result() : nullptr;
}

} // namespace SkinShaker
