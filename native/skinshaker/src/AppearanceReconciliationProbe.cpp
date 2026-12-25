#include "AppearanceReconciliationProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/AppearanceReconciliation.hpp>

#include <algorithm>
#include <array>
#include <atomic>

namespace SkinShaker {
namespace {

using namespace IronFixer;
using Clock = std::chrono::steady_clock;
using Status = ReconciliationGroupStatus;
using Difference = ComponentDifference;
constexpr auto observationWindow = std::chrono::minutes(5);
constexpr auto observationInterval = std::chrono::milliseconds(500);
constexpr std::size_t logLimit = 12;

enum class Phase : std::uint8_t {
    WorldObserve,
    WorldAssociate,
    PreviewObserve,
    PreviewAssociate,
    Complete
};

bool IsPreview(Phase phase)
{
    return phase == Phase::PreviewObserve || phase == Phase::PreviewAssociate;
}

bool IsAssociated(Phase phase)
{
    return phase == Phase::WorldAssociate || phase == Phase::PreviewAssociate;
}

bool SameSpecimen(const RED4ext::ItemID& left, const RED4ext::ItemID& right)
{
    // Diagnostic pairing only; all requests retain exact contextual ItemIDs.
    return left.tdbid == right.tdbid && left.rngSeed == right.rngSeed &&
           left.uniqueCounter == right.uniqueCounter && left.structure == right.structure;
}

std::vector<ComponentDescriptor> CopyGroup(const ResolvedLiveAppearance& model,
                                           const ObservedAppearanceGroup& group)
{
    std::vector<ComponentDescriptor> values;
    values.reserve(group.componentIndices.size());

    for (const auto index : group.componentIndices) {
        values.push_back(model.assembly.components[index].descriptor);
    }

    return values;
}

std::vector<AppearanceGroupTarget> SelfTargets(const ResolvedLiveAppearance& model)
{
    std::vector<AppearanceGroupTarget> targets;

    for (const auto& group : model.groups) {
        if (const auto key = group.ExactKey()) {
            targets.push_back({*key, *key, CopyGroup(model, group)});
        }
    }

    return targets;
}

std::size_t CountDifference(const AppearanceGroupComparison& comparison, Difference difference)
{
    return static_cast<std::size_t>(
        std::ranges::count(comparison.pairs, difference, &ComponentCorrespondence::difference));
}

bool CheckPartition(const ResolvedLiveAppearance& current,
                    std::span<const AppearanceGroupTarget> targets,
                    const AppearanceReconciliation& result)
{
    if (result.identity != current.assembly.identity ||
        targets.size() != result.comparisons.size()) {
        return false;
    }

    std::vector<unsigned> sourceVisits(current.assembly.components.size(), 0);

    for (const auto index : result.preservedCurrent) {
        if (index >= sourceVisits.size() || ++sourceVisits[index] != 1) {
            return false;
        }
    }

    for (std::size_t index = 0; index < targets.size(); ++index) {
        const auto& comparison = result.comparisons[index];
        const auto& target = targets[index];
        if (comparison.status != Status::Compared) {
            if (!comparison.pairs.empty() || !comparison.unmatchedCurrent.empty() ||
                !comparison.unmatchedDesired.empty() || !comparison.ambiguousCurrent.empty() ||
                !comparison.ambiguousDesired.empty()) {
                return false;
            }
            continue;
        }

        if (!comparison.observedGroupIndex || !target.components ||
            *comparison.observedGroupIndex >= current.groups.size()) {
            return false;
        }

        const auto& group = current.groups[*comparison.observedGroupIndex];
        if (group.ExactKey() != target.current || comparison.pairs.size() +
                                                          comparison.unmatchedCurrent.size() +
                                                          comparison.ambiguousCurrent.size() !=
                                                      group.componentIndices.size()) {
            return false;
        }

        std::vector<unsigned> desiredVisits(target.components->size(), 0);
        const auto source = [&](std::size_t value) {
            return value < sourceVisits.size() &&
                   std::ranges::find(group.componentIndices, value) !=
                       group.componentIndices.end() &&
                   ++sourceVisits[value] == 1;
        };
        const auto desired = [&](std::size_t value) {
            return value < desiredVisits.size() && ++desiredVisits[value] == 1;
        };

        for (const auto& pair : comparison.pairs) {
            if (!source(pair.currentIndex) || !desired(pair.desiredIndex)) {
                return false;
            }
        }

        if (!std::ranges::all_of(comparison.unmatchedCurrent, source) ||
            !std::ranges::all_of(comparison.ambiguousCurrent, source) ||
            !std::ranges::all_of(comparison.unmatchedDesired, desired) ||
            !std::ranges::all_of(comparison.ambiguousDesired, desired) ||
            !std::ranges::all_of(desiredVisits, [](auto visits) { return visits == 1; }) ||
            !std::ranges::all_of(group.componentIndices, [&](auto value) {
                return value < sourceVisits.size() && sourceVisits[value] == 1;
            })) {
            return false;
        }
    }

    return std::ranges::all_of(sourceVisits, [](auto visits) { return visits == 1; });
}

void ReportComparison(spdlog::logger& logger, const char* label,
                      const ResolvedLiveAppearance& current,
                      std::span<const AppearanceGroupTarget> targets,
                      const AppearanceReconciliation& result)
{
    logger.info("[Temporary] [RC] comparison; case={}; components={}; groups={}; preserved={}; "
                "neededDefinitions={}; workerThread={}",
                label, current.assembly.components.size(), result.comparisons.size(),
                result.preservedCurrent.size(), result.neededDefinitions.size(),
                GetCurrentThreadId());

    for (std::size_t index = 0; index < std::min(logLimit, targets.size()); ++index) {
        const auto& comparison = result.comparisons[index];
        const auto& target = targets[index];
        const auto candidates =
            comparison.observedGroupIndex
                ? current.groups[*comparison.observedGroupIndex].logicalCandidates.size()
                : 0;

        logger.info(
            "[Temporary] [RC] group; case={}; provider={}; source={}; desired={}; status={}; "
            "logicalCandidates={}; pairs={}; equal={}; materialOnly={}; other={}; "
            "unmatchedCurrent={}; unmatchedDesired={}; ambiguousCurrent={}; ambiguousDesired={}",
            label, target.current.provider.hash, target.current.definition.hash,
            target.desired.definition.hash, static_cast<unsigned>(comparison.status), candidates,
            comparison.pairs.size(), CountDifference(comparison, Difference::EqualValues),
            CountDifference(comparison, Difference::MeshAppearanceOnly),
            CountDifference(comparison, Difference::OtherFields),
            comparison.unmatchedCurrent.size(), comparison.unmatchedDesired.size(),
            comparison.ambiguousCurrent.size(), comparison.ambiguousDesired.size());
    }

    if (targets.size() > logLimit) {
        logger.info("[Temporary] [RC] omitted groups={}", targets.size() - logLimit);
    }
}

bool Control(spdlog::logger& logger, const char* label, bool passed)
{
    logger.info("[Temporary] [RC] control; case={}; passed={}", label, passed);
    return passed;
}

// These are diagnostic alterations of copied values, never actual engine names/requests.
bool CheckValueControls(spdlog::logger& logger, const ResolvedLiveAppearance& current,
                        const AppearanceGroupTarget& original,
                        const ComponentCorrespondence& chosen)
{
    const auto selected = chosen.desiredIndex;
    if (!original.components || selected >= original.components->size() ||
        chosen.currentIndex >= current.assembly.components.size()) {
        return Control(logger, "invalid-value-specimen", false);
    }

    const auto& baseline = *original.components;
    const auto mesh = baseline[selected].mesh;
    if (!mesh) {
        return Control(logger, "invalid-mesh-specimen", false);
    }

    const auto originalMesh = *mesh;
    auto target = original;
    target.desired.definition = RED4ext::CName("skinshaker_temporary_reconciliation_definition");

    const auto check = [&](const char* label, const auto& validate) {
        const std::span targets(&target, 1);
        const auto plan = ReconcileAppearance(current, targets);
        const auto& comparison = plan.comparisons.front();
        ReportComparison(logger, label, current, targets, plan);
        return Control(logger, label,
                       CheckPartition(current, targets, plan) && validate(plan, comparison));
    };

    target.components.reset();
    bool passed = check("missing-descriptors", [&](const auto& plan, const auto& comparison) {
        return comparison.status == Status::NeedsDescriptors &&
               plan.neededDefinitions == std::vector<AppearanceDefinitionKey>{target.desired} &&
               plan.preservedCurrent.size() == current.assembly.components.size();
    });

    auto modified = baseline;
    auto material = originalMesh;
    material.appearance = RED4ext::CName("skinshaker_temporary_reconciliation_material");
    modified[selected].mesh = material;
    target.components = modified;
    passed &= check("material-only", [&](const auto& plan, const auto& comparison) {
        const auto found = std::ranges::find(comparison.pairs, chosen.currentIndex,
                                             &ComponentCorrespondence::currentIndex);
        return comparison.status == Status::Compared && found != comparison.pairs.end() &&
               found->desiredIndex == selected &&
               found->difference == Difference::MeshAppearanceOnly &&
               CountDifference(comparison, Difference::MeshAppearanceOnly) == 1 &&
               CountDifference(comparison, Difference::OtherFields) == 0 &&
               plan.neededDefinitions.empty() &&
               plan.preservedCurrent.size() + baseline.size() == current.assembly.components.size();
    });

    modified = baseline;
    auto structural = originalMesh;
    structural.chunkMask ^= 1U;
    modified[selected].mesh = structural;
    target.components = modified;
    passed &= check("structural-difference", [&](const auto&, const auto& comparison) {
        const auto found = std::ranges::find(comparison.pairs, chosen.currentIndex,
                                             &ComponentCorrespondence::currentIndex);
        return comparison.status == Status::Compared && found != comparison.pairs.end() &&
               found->difference == Difference::OtherFields &&
               CountDifference(comparison, Difference::OtherFields) == 1 &&
               CountDifference(comparison, Difference::MeshAppearanceOnly) == 0;
    });

    modified = baseline;
    modified.push_back(baseline[selected]);
    target.components = modified;
    passed &= check("duplicate-desired", [&](const auto&, const auto& comparison) {
        return comparison.status == Status::Compared &&
               std::ranges::find(comparison.ambiguousCurrent, chosen.currentIndex) !=
                   comparison.ambiguousCurrent.end() &&
               std::ranges::find(comparison.ambiguousDesired, selected) !=
                   comparison.ambiguousDesired.end() &&
               std::ranges::find(comparison.ambiguousDesired, baseline.size()) !=
                   comparison.ambiguousDesired.end() &&
               std::ranges::find(comparison.pairs, chosen.currentIndex,
                                 &ComponentCorrespondence::currentIndex) == comparison.pairs.end();
    });

    modified = baseline;
    modified[selected].name = RED4ext::CName("skinshaker_temporary_reconciliation_component");
    target.components = modified;
    passed &= check("unmatched-occurrences", [&](const auto&, const auto& comparison) {
        return comparison.status == Status::Compared &&
               std::ranges::find(comparison.unmatchedCurrent, chosen.currentIndex) !=
                   comparison.unmatchedCurrent.end() &&
               std::ranges::find(comparison.unmatchedDesired, selected) !=
                   comparison.unmatchedDesired.end();
    });

    target.components = std::vector<ComponentDescriptor>{};
    passed &= check("explicit-empty", [&](const auto& plan, const auto& comparison) {
        return comparison.status == Status::Compared && plan.neededDefinitions.empty() &&
               comparison.unmatchedCurrent.size() == baseline.size() && comparison.pairs.empty() &&
               comparison.unmatchedDesired.empty();
    });

    target = original;
    target.desired.provider = RED4ext::ResourcePath("skinshaker\\temporary_reconciliation.app");
    passed &= check("different-provider", [&](const auto& plan, const auto& comparison) {
        return comparison.status == Status::DifferentProvider &&
               plan.preservedCurrent.size() == current.assembly.components.size() &&
               plan.neededDefinitions.empty();
    });

    const std::array duplicates{original, original};
    const auto conflict = ReconcileAppearance(current, duplicates);
    passed &=
        Control(logger, "conflicting-targets",
                CheckPartition(current, duplicates, conflict) &&
                    std::ranges::all_of(conflict.comparisons,
                                        [](const auto& comparison) {
                                            return comparison.status == Status::ConflictingTargets;
                                        }) &&
                    conflict.preservedCurrent.size() == current.assembly.components.size());

    auto repeated = current;
    const auto duplicateIndex = repeated.assembly.components.size();
    auto occurrence = repeated.assembly.components[chosen.currentIndex];
    occurrence.ordinal = static_cast<std::uint32_t>(duplicateIndex);
    repeated.assembly.components.push_back(std::move(occurrence));
    const auto group = std::ranges::find_if(repeated.groups, [&](const auto& observed) {
        return observed.ExactKey() == original.current;
    });
    if (group == repeated.groups.end()) {
        return false;
    }

    group->componentIndices.push_back(duplicateIndex);
    const std::span single(&original, 1);
    const auto repeatedResult = ReconcileAppearance(repeated, single);
    const auto& repeatedComparison = repeatedResult.comparisons.front();
    passed &=
        Control(logger, "duplicate-current",
                CheckPartition(repeated, single, repeatedResult) &&
                    repeatedComparison.status == Status::Compared &&
                    std::ranges::find(repeatedComparison.ambiguousCurrent, chosen.currentIndex) !=
                        repeatedComparison.ambiguousCurrent.end() &&
                    std::ranges::find(repeatedComparison.ambiguousCurrent, duplicateIndex) !=
                        repeatedComparison.ambiguousCurrent.end() &&
                    std::ranges::find(repeatedComparison.ambiguousDesired, selected) !=
                        repeatedComparison.ambiguousDesired.end());

    auto unowned = current;
    unowned.assembly.components[chosen.currentIndex].ownership = ComponentOwnership::Other;
    const auto blocked = ReconcileAppearance(unowned, single);
    passed &= Control(logger, "ownership-mismatch",
                      CheckPartition(unowned, single, blocked) &&
                          blocked.comparisons.front().status == Status::OwnershipMismatch &&
                          blocked.preservedCurrent.size() == current.assembly.components.size());

    auto missing = original;
    missing.current.definition = RED4ext::CName("skinshaker_temporary_reconciliation_missing");
    const std::span absent(&missing, 1);
    const auto absentResult = ReconcileAppearance(current, absent);
    passed &=
        Control(logger, "absent-source",
                CheckPartition(current, absent, absentResult) &&
                    absentResult.comparisons.front().status == Status::SourceNotObserved &&
                    absentResult.preservedCurrent.size() == current.assembly.components.size());

    return passed;
}

bool CheckObservation(spdlog::logger& logger, const char* label,
                      const ResolvedLiveAppearance& current, bool valueControls)
{
    const auto empty = ReconcileAppearance(current, {});
    bool passed = Control(logger, "no-targets",
                          CheckPartition(current, {}, empty) &&
                              empty.preservedCurrent.size() == current.assembly.components.size() &&
                              empty.neededDefinitions.empty());

    const auto targets = SelfTargets(current);
    const auto result = ReconcileAppearance(current, targets);
    ReportComparison(logger, label, current, targets, result);
    passed &= Control(
        logger, label,
        !targets.empty() && CheckPartition(current, targets, result) &&
            std::ranges::all_of(result.comparisons, [](const auto& comparison) {
                return comparison.status == Status::Compared &&
                       CountDifference(comparison, Difference::EqualValues) ==
                           comparison.pairs.size() &&
                       comparison.unmatchedCurrent.size() == comparison.unmatchedDesired.size() &&
                       comparison.ambiguousCurrent.size() == comparison.ambiguousDesired.size();
            }));

    if (!valueControls) {
        return passed;
    }

    for (std::size_t index = 0; index < result.comparisons.size(); ++index) {
        const auto& comparison = result.comparisons[index];
        const auto selected = std::ranges::find_if(comparison.pairs, [&](const auto& pair) {
            return current.assembly.components[pair.currentIndex].descriptor.mesh.has_value();
        });

        if (selected != comparison.pairs.end()) {
            return CheckValueControls(logger, current, targets[index], *selected) && passed;
        }
    }

    return Control(logger, "unique-mesh-specimen", false);
}

bool CompareContexts(spdlog::logger& logger, const ResolvedLiveAppearance& world,
                     const ResolvedLiveAppearance& preview)
{
    std::vector<AppearanceGroupTarget> targets;

    // Compare only common exact visual groups. Do not equate Receiver and root, or infer
    // ownership from equal provider keys. Missing groups are not deletion requests.
    for (const auto& group : preview.groups) {
        const auto key = group.ExactKey();
        if (key && std::ranges::any_of(world.groups, [&](const auto& observed) {
                return observed.ExactKey() == key;
            })) {
            targets.push_back({*key, *key, CopyGroup(preview, group)});
        }
    }

    const auto result = ReconcileAppearance(world, targets);
    ReportComparison(logger, "world-from-preview", world, targets, result);
    return Control(logger, "world-from-preview",
                   !targets.empty() && CheckPartition(world, targets, result) &&
                       std::ranges::all_of(result.comparisons, [](const auto& comparison) {
                           return comparison.status == Status::Compared;
                       }));
}

bool IsWaiting(LiveAssemblyError error)
{
    using enum LiveAssemblyError;
    return error == OwnerUnavailable || error == OwnerNotAttached || error == SlotEmpty ||
           error == WeaponNotAttached || error == ChangedDuringRead || error == WrongWeaponType;
}

} // namespace

struct AppearanceReconciliationProbe::State {
    State(const NativeFlightRegistry::RequestFactory& factory, const PostNativeTask& native,
          std::shared_ptr<spdlog::logger> sink)
        : logger(std::move(sink)), posts(std::make_shared<std::atomic_size_t>(0)),
          pipeline(MakeLiveAppearanceResolutionPipeline(factory,
                                                        [native, counter = posts](NativeTask task) {
                                                            ++*counter;
                                                            return native(std::move(task));
                                                        }))
    {
    }

    std::shared_ptr<spdlog::logger> logger;
    std::shared_ptr<std::atomic_size_t> posts;
    LiveAppearanceResolutionPipeline pipeline;
    std::atomic_bool ready{false};
    Phase phase = Phase::WorldObserve;
    std::optional<LiveAssemblyIdentity> expected;
    std::optional<ResolvedLiveAppearance> world;
    std::optional<LiveAssemblyError> waiting;
    bool worldControls = false;
    bool previewControls = false;
    bool contextComparison = false;
    bool failed = false;

    LiveAppearanceRecipe NextRecipe() const
    {
        return {IsPreview(phase) ? ItemOwnerContext::InventoryPreview : ItemOwnerContext::World,
                IsAssociated(phase) ? LiveAppearanceDetail::LogicalAssociations
                                    : LiveAppearanceDetail::ObservedOnly,
                expected};
    }

    void Retry()
    {
        phase = IsPreview(phase) ? Phase::PreviewObserve : Phase::WorldObserve;
        expected.reset();
    }

    void ObserveModel(ResolvedLiveAppearance model)
    {
        waiting.reset();
        const auto& identity = model.assembly.identity;
        const bool meshBearing =
            std::ranges::any_of(model.assembly.components, [](const auto& occurrence) {
                return occurrence.descriptor.mesh.has_value();
            });

        if (!meshBearing ||
            (IsPreview(phase) &&
             (!world || !SameSpecimen(identity.item, world->assembly.identity.item)))) {
            Retry();
            return;
        }

        if (!IsAssociated(phase)) {
            if (posts->load() != 1) {
                failed = true;
                return;
            }

            expected = identity;
            phase = IsPreview(phase) ? Phase::PreviewAssociate : Phase::WorldAssociate;
            return;
        }

        const auto count = posts->load();
        if (!expected || identity != *expected || !model.composition ||
            count != 4 + model.records.size() + model.catalogueScopes.size()) {
            failed = true;
            return;
        }

        logger->info("[Temporary] [RC] observation; context={}; owner={}; weapon={}; record={}; "
                     "seed={}; flags={}; nativePosts={}; components={}; logical={}",
                     IsPreview(phase) ? "preview" : "world", identity.owner.hash,
                     identity.weapon.hash, identity.item.tdbid.value, identity.item.rngSeed,
                     identity.item.flags, count, model.assembly.components.size(),
                     model.logical.size());

        // Reconciliation runs in this value-delivery callback, with no native request capability.
        if (phase == Phase::WorldAssociate) {
            worldControls = CheckObservation(*logger, "world-self", model, true);
            world = std::move(model);
            phase = Phase::PreviewObserve;
            expected.reset();
            logger->info(
                "[Temporary] [RC] world controls done; open inventory with the same weapon");
        } else {
            previewControls = CheckObservation(*logger, "preview-self", model, false);
            contextComparison = CompareContexts(*logger, *world, model);
            phase = Phase::Complete;
        }

        const auto reconciliationPosts = posts->load() - count;
        failed = reconciliationPosts != 0 || !worldControls ||
                 (phase == Phase::Complete && (!previewControls || !contextComparison));
        logger->info("[Temporary] [RC] reconciliation nativePosts={}", reconciliationPosts);
    }

    void ObserveFailure(const LiveAppearanceResolutionPipeline::Failed& failure)
    {
        const auto* reason = std::get_if<LiveAppearanceFailure>(&failure.reason);
        const auto* assembly = reason ? std::get_if<LiveAssemblyFailure>(reason) : nullptr;
        const auto* domain = reason ? std::get_if<LiveAppearanceError>(reason) : nullptr;

        if (assembly && IsWaiting(assembly->error)) {
            if (waiting != assembly->error) {
                logger->info("[Temporary] [RC] waiting; context={}; code={}",
                             IsPreview(phase) ? "preview" : "world",
                             static_cast<unsigned>(assembly->error));
                waiting = assembly->error;
            }
            Retry();
            return;
        }

        if (domain && (*domain == LiveAppearanceError::AssemblyIdentityMismatch ||
                       *domain == LiveAppearanceError::CompositionChanged)) {
            Retry();
            return;
        }

        logger->warn("[Temporary] [RC] resolution failure; stage={}", failure.stageIndex);
        failed = true;
    }

    void Observe(LiveAppearanceResolutionPipeline::Outcome outcome) noexcept
    {
        try {
            if (auto* model = std::get_if<ResolvedLiveAppearance>(&outcome)) {
                ObserveModel(std::move(*model));
            } else if (const auto* failure =
                           std::get_if<LiveAppearanceResolutionPipeline::Failed>(&outcome)) {
                ObserveFailure(*failure);
            } else {
                failed = true;
            }
        } catch (...) {
            failed = true;
        }

        ready.store(true, std::memory_order_release);
    }
};

void AppearanceReconciliationProbe::Start(const NativeFlightRegistry::RequestFactory& factory,
                                          const PostNativeTask& native,
                                          const std::shared_ptr<spdlog::logger>& logger)
{
    state = std::make_shared<State>(factory, native, logger);
    deadline = Clock::now() + observationWindow;
    nextPoll = Clock::now();
    logger->flush_on(spdlog::level::info);
    logger->info("[Temporary] [RC] probe started; nativeThread={}; readOnly=true; "
                 "live groups and copied-value controls; no package extraction or mutation",
                 GetCurrentThreadId());
}

void AppearanceReconciliationProbe::Update(ExecutionHost& host)
{
    if (!state) {
        return;
    }

    if (operation) {
        if (!state->ready.exchange(false, std::memory_order_acquire)) {
            return;
        }
        operation.reset();
    }

    const auto now = Clock::now();
    if (state->failed || state->phase == Phase::Complete || now >= deadline) {
        state->logger->info(
            "[Temporary] [RC] probe complete; worldControls={}; previewControls={}; "
            "contextComparison={}; controlsMatch={}; deadlineReached={}; failed={}",
            state->worldControls, state->previewControls, state->contextComparison,
            state->worldControls && state->previewControls && state->contextComparison &&
                !state->failed,
            now >= deadline, state->failed);
        state.reset();
        return;
    }

    if (now < nextPoll) {
        return;
    }

    nextPoll = now + observationInterval;
    state->posts->store(0);
    operation =
        host.Submit(state->pipeline, state->NextRecipe(), {},
                    [mailbox = state](auto outcome) { mailbox->Observe(std::move(outcome)); });

    if (!operation) {
        state->logger->warn("[Temporary] [RC] operation rejected");
        state.reset();
    }
}

void AppearanceReconciliationProbe::Close() noexcept
{
    if (operation) {
        operation->Cancel();
    }

    state.reset();
}

} // namespace SkinShaker
