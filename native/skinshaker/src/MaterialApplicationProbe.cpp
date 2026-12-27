#include "MaterialApplicationProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/AppearanceReconciliation.hpp>

#include <algorithm>
#include <array>
#include <atomic>

namespace SkinShaker {
namespace {

using namespace IronFixer;
using Clock = std::chrono::steady_clock;
using Status = ComponentWriteStatus;
using Difference = ComponentDifference;
constexpr auto observationWindow = std::chrono::minutes(8);
constexpr auto observationInterval = std::chrono::milliseconds(500);
constexpr auto monitorInterval = std::chrono::milliseconds(200);
constexpr auto actionWindow = std::chrono::seconds(25);
constexpr auto verifyDelay = std::chrono::milliseconds(750);

enum class Phase : std::uint8_t {
    DonorWorld,
    DonorPreview,
    TargetWorld,
    TargetPreview,
    Monitor,
    Complete
};

struct Action {
    const char* name;
    const char* instruction;
};

constexpr std::array actions{
    Action{"hold", "keep inventory open on Military Grad; inspect the modified preview"},
    Action{"inventory-close", "close inventory; keep Military Grad selected and stay in the world"},
    Action{"inventory-reopen", "reopen inventory with the same Military Grad; inspect preview"},
    Action{"switch-away", "close inventory, draw Neon Grad, open inventory on Neon Grad"},
    Action{"switch-back", "close inventory, draw the same Military Grad, reopen inventory on it; "
                          "keep inventory open until probe complete"},
};

const char* PhaseName(Phase phase)
{
    switch (phase) {
    case Phase::DonorWorld:
        return "donor-world";
    case Phase::DonorPreview:
        return "donor-preview";
    case Phase::TargetWorld:
        return "target-world";
    case Phase::TargetPreview:
        return "target-preview";
    case Phase::Monitor:
        return "monitor";
    case Phase::Complete:
        return "complete";
    }

    return "unknown";
}

bool IsPreview(Phase phase)
{
    return phase == Phase::DonorPreview || phase == Phase::TargetPreview;
}

bool SameSpecimen(const RED4ext::ItemID& left, const RED4ext::ItemID& right)
{
    return left.tdbid == right.tdbid && left.rngSeed == right.rngSeed &&
           left.uniqueCounter == right.uniqueCounter && left.structure == right.structure;
}

bool SameObservation(const LiveAssemblySnapshot& left, const LiveAssemblySnapshot& right)
{
    return left.identity == right.identity && left.entityTemplate == right.entityTemplate &&
           left.entityAppearance == right.entityAppearance &&
           std::ranges::equal(left.components, right.components, [](const auto& a, const auto& b) {
               return a.ordinal == b.ordinal && a.ownership == b.ownership &&
                      a.descriptor == b.descriptor;
           });
}

std::optional<RED4ext::ResourcePath> Provider(const ResolvedLiveAppearance& model,
                                              std::optional<RED4ext::TweakDBID> slot)
{
    if (!model.composition) {
        return {};
    }

    std::optional<RED4ext::ResourcePath> result;
    for (const auto& logical : model.logical) {
        const bool matches = !slot ? !logical.partIndex
                                   : logical.partIndex &&
                                         *logical.partIndex < model.composition->parts.size() &&
                                         model.composition->parts[*logical.partIndex].slot == *slot;
        if (!matches) {
            continue;
        }

        if (result || logical.recordIndex >= model.records.size()) {
            return {};
        }

        const auto& alias = model.records[logical.recordIndex].alias;
        if (!alias || alias->status != FactoryLookupStatus::Unique || alias->matches.size() != 1 ||
            alias->matches.front().row.resource.IsEmpty()) {
            return {};
        }
        result = alias->matches.front().row.resource;
    }

    return result;
}

const ObservedAppearanceGroup* UniqueGroup(const ResolvedLiveAppearance& model,
                                           RED4ext::ResourcePath provider)
{
    const ObservedAppearanceGroup* result = nullptr;
    for (const auto& group : model.groups) {
        if (group.provider == provider) {
            if (result || !group.ExactKey()) {
                return nullptr;
            }
            result = &group;
        }
    }

    return result;
}

std::optional<AppearanceGroupTarget> GroupTarget(const ResolvedLiveAppearance& current,
                                                 const ResolvedLiveAppearance& donor,
                                                 RED4ext::ResourcePath provider)
{
    const auto* source = UniqueGroup(current, provider);
    const auto* desired = UniqueGroup(donor, provider);
    if (!source || !desired) {
        return {};
    }

    std::vector<ComponentDescriptor> values;
    for (const auto index : desired->componentIndices) {
        if (index >= donor.assembly.components.size() ||
            donor.assembly.components[index].ownership != ComponentOwnership::Assembly) {
            return {};
        }

        values.push_back(donor.assembly.components[index].descriptor);
    }

    return AppearanceGroupTarget{*source->ExactKey(), *desired->ExactKey(), std::move(values)};
}

bool SameMeshKey(const ComponentDescriptor& left, const ComponentDescriptor& right)
{
    return left.type == right.type && left.name == right.name && left.mesh && right.mesh &&
           left.mesh->mesh == right.mesh->mesh;
}

bool SafeComparison(const AppearanceGroupComparison& comparison)
{
    return comparison.status == ReconciliationGroupStatus::Compared &&
           comparison.unmatchedCurrent.empty() && comparison.unmatchedDesired.empty() &&
           comparison.ambiguousCurrent.empty() && comparison.ambiguousDesired.empty();
}

// [Temporary] Consumer intent: select only the three explicitly chosen internal slots,
// and their independently matched root-provider peers in preview. Scope remains outside
// the request. This is diagnostic intent, not a universal part-ownership rule.
std::optional<ComponentBatch> BuildBatch(spdlog::logger& logger,
                                         const ResolvedLiveAppearance& target,
                                         const ResolvedLiveAppearance& donor)
{
    constexpr std::array selectedSlots{"AttachmentSlots.Barrel", "AttachmentSlots.Magazine",
                                       "AttachmentSlots.MagazineEmpty"};
    const auto root = Provider(target, std::nullopt);
    if (!root || Provider(donor, std::nullopt) != root ||
        target.assembly.identity.context != donor.assembly.identity.context) {
        return {};
    }

    std::vector<AppearanceGroupTarget> targets;
    for (const auto* slotName : selectedSlots) {
        const RED4ext::TweakDBID slot(slotName);
        const auto provider = Provider(target, slot);
        if (!provider || provider == root || Provider(donor, slot) != provider) {
            logger.warn("[Temporary] [MD] selected slot provider unavailable or ambiguous; slot={}",
                        slotName);
            return {};
        }

        const auto path = *provider;
        if (std::ranges::any_of(targets, [path](const auto& existing) {
                return existing.current.provider == path;
            })) {
            logger.warn("[Temporary] [MD] repeated selected provider; slot={}", slotName);
            return {};
        }

        auto selected = GroupTarget(target, donor, path);
        if (!selected) {
            logger.warn("[Temporary] [MD] selected provider group unavailable; slot={}", slotName);
            return {};
        }

        targets.push_back(std::move(*selected));
    }

    const bool preview = target.assembly.identity.context == ItemOwnerContext::InventoryPreview;
    if (preview) {
        auto rootTarget = GroupTarget(target, donor, *root);
        if (!rootTarget) {
            return {};
        }
        targets.push_back(std::move(*rootTarget));
    }

    const auto result = ReconcileAppearance(target, targets);
    if (result.identity != target.assembly.identity || !result.neededDefinitions.empty() ||
        result.comparisons.size() != targets.size() ||
        !std::ranges::all_of(result.comparisons, SafeComparison)) {
        return {};
    }

    ComponentBatch batch{target.assembly, {}};
    std::array<std::size_t, selectedSlots.size()> slotChanges{};
    std::size_t selectedChanges = 0;
    for (std::size_t group = 0; group < selectedSlots.size(); ++group) {
        const auto& desiredComponents = targets[group].components;
        if (!desiredComponents) {
            return {};
        }

        for (const auto& pair : result.comparisons[group].pairs) {
            if (pair.difference != Difference::MeshAppearanceOnly) {
                continue;
            }

            const auto& current = target.assembly.components[pair.currentIndex].descriptor;
            const auto& desired = (*desiredComponents)[pair.desiredIndex];
            if (!current.enabled || !current.mesh || !desired.mesh ||
                desired.mesh->appearance.IsNone()) {
                return {};
            }

            const auto appearance = desired.mesh->appearance;
            batch.changes.push_back({pair.currentIndex, appearance});
            ++slotChanges[group];
            ++selectedChanges;
            std::size_t peers = 0;
            for (std::size_t index = 0; index < target.assembly.components.size(); ++index) {
                const auto& other = target.assembly.components[index].descriptor;
                if (index == pair.currentIndex || !SameMeshKey(current, other)) {
                    continue;
                }

                // Repeated keys are not a propagation rule. Each peer must independently
                // match an explicitly selected root-group donor occurrence.
                if (!preview || other.appearancePath != *root) {
                    return {};
                }

                const auto& rootPairs = result.comparisons[selectedSlots.size()].pairs;
                const auto peer =
                    std::ranges::find(rootPairs, index, &ComponentCorrespondence::currentIndex);
                if (peer == rootPairs.end() || peer->difference != Difference::MeshAppearanceOnly ||
                    !other.enabled) {
                    return {};
                }

                const auto& desiredRoot = targets[selectedSlots.size()].components;
                if (!desiredRoot) {
                    return {};
                }

                const auto& peerDesired = (*desiredRoot)[peer->desiredIndex];
                if (!peerDesired.mesh || peerDesired.mesh->appearance != appearance) {
                    return {};
                }

                batch.changes.push_back({index, appearance});
                ++peers;
            }

            if (peers != (preview ? 1U : 0U)) {
                return {};
            }
        }
    }

    if (batch.changes.empty()) {
        return {};
    }

    logger.info("[Temporary] [MD] plan; context={}; rootProvider={}; selectedChanges={}; "
                "baseChanges={}; magazineChanges={}; magazineEmptyChanges={}; "
                "coordinatedPeers={}; writes={}; workerThread={}",
                preview ? "preview" : "world", root->hash, selectedChanges, slotChanges[0],
                slotChanges[1], slotChanges[2], batch.changes.size() - selectedChanges,
                batch.changes.size(), GetCurrentThreadId());
    for (std::size_t group = 0; group < selectedSlots.size(); ++group) {
        logger.info("[Temporary] [MD] selected group; slot={}; provider={}; changes={}",
                    selectedSlots[group], targets[group].current.provider.hash, slotChanges[group]);
    }

    for (const auto& change : batch.changes) {
        const auto& component = batch.baseline.components[change.occurrence].descriptor;
        if (!component.mesh) {
            return {};
        }
        logger.info("[Temporary] [MD] planned occurrence; index={}; provider={}; name={}; "
                    "mesh={}; original={}; desired={}",
                    change.occurrence, component.appearancePath.hash, component.name.hash,
                    component.mesh->mesh.hash, component.mesh->appearance.hash,
                    std::get<RED4ext::CName>(change.desired).hash);
    }

    return batch;
}

// Observation-only comparison. Across replacement assemblies, match selected occurrences
// by independently resolved provider and mesh key, never by ordinal or CRUID. The full
// ordered-layout check is additional evidence, not authority to write to a replacement.
struct LifecycleObservation {
    std::optional<LiveAssemblyIdentity> identity;
    std::optional<LiveAssemblyError> unavailable;
    std::size_t components = 0;
    std::size_t original = 0;
    std::size_t desired = 0;
    std::size_t other = 0;
    std::size_t missing = 0;
    std::size_t ambiguous = 0;
    std::size_t changedDescriptors = 0;
    bool sameSpecimen = false;
    bool sameIdentity = false;
    bool sameOrderedLayout = false;

    bool operator==(const LifecycleObservation&) const = default;
};

LifecycleObservation CompareLifecycle(const ComponentBatch& reference,
                                      const LiveAssemblySnapshot& observed)
{
    LifecycleObservation result;
    result.identity = observed.identity;
    result.components = observed.components.size();
    result.sameSpecimen = SameSpecimen(reference.baseline.identity.item, observed.identity.item);
    result.sameIdentity = reference.baseline.identity == observed.identity;

    if (!result.sameSpecimen) {
        return result;
    }

    for (const auto& change : reference.changes) {
        const auto& original = reference.baseline.components[change.occurrence];
        const LiveComponentOccurrence* matched = nullptr;
        std::size_t matches = 0;

        for (const auto& candidate : observed.components) {
            if (candidate.descriptor.appearancePath == original.descriptor.appearancePath &&
                SameMeshKey(original.descriptor, candidate.descriptor)) {
                matched = &candidate;
                ++matches;
            }
        }

        if (matches > 1) {
            ++result.ambiguous;
            continue;
        }

        if (!matched || !matched->descriptor.mesh || !original.descriptor.mesh) {
            ++result.missing;
            continue;
        }

        const auto appearance = matched->descriptor.mesh->appearance;
        if (appearance == original.descriptor.mesh->appearance) {
            ++result.original;
        } else if (appearance == std::get<RED4ext::CName>(change.desired)) {
            ++result.desired;
        } else {
            ++result.other;
        }

        auto normalized = matched->descriptor;
        if (normalized.mesh) {
            normalized.mesh->appearance = original.descriptor.mesh->appearance;
        }
        if (normalized != original.descriptor || matched->ownership != original.ownership) {
            ++result.changedDescriptors;
        }
    }

    // Check every captured descriptor, excluding only the selected material values.
    const auto& baseline = reference.baseline;
    result.sameOrderedLayout = baseline.entityTemplate == observed.entityTemplate &&
                               baseline.entityAppearance == observed.entityAppearance &&
                               baseline.components.size() == observed.components.size();
    for (std::size_t index = 0; result.sameOrderedLayout && index < baseline.components.size();
         ++index) {
        const auto& expected = baseline.components[index];
        const auto& actual = observed.components[index];
        if (expected.ordinal != actual.ordinal || expected.ownership != actual.ownership) {
            result.sameOrderedLayout = false;
            break;
        }

        const auto selected =
            std::ranges::find(reference.changes, index, &ComponentChange::occurrence);
        if (selected == reference.changes.end()) {
            result.sameOrderedLayout = expected.descriptor == actual.descriptor;
        } else if (expected.descriptor.mesh && actual.descriptor.mesh) {
            auto normalized = actual.descriptor;
            if (normalized.mesh) {
                normalized.mesh->appearance = expected.descriptor.mesh->appearance;
            }
            result.sameOrderedLayout = expected.descriptor == normalized;
        } else {
            result.sameOrderedLayout = false;
        }
    }

    return result;
}

struct LifecycleSamples {
    std::optional<LifecycleObservation> previous;
    std::size_t reads = 0;
    std::size_t transitions = 0;
};

const char* ContextName(std::size_t index)
{
    return index == 0 ? "world" : "preview";
}

void ReportObservation(spdlog::logger& logger, const char* action, std::size_t context,
                       const LifecycleObservation& observation, const char* label)
{
    const auto& identity = observation.identity;
    if (!identity) {
        logger.info("[Temporary] [MD] {}; action={}; context={}; unavailable={}", label, action,
                    ContextName(context),
                    observation.unavailable ? static_cast<int>(*observation.unavailable) : -1);
        return;
    }

    logger.info("[Temporary] [MD] {}; action={}; context={}; owner={}; weapon={}; record={}; "
                "seed={}; counter={}; structure={}; flags={}; sameSpecimen={}; sameIdentity={}; "
                "components={}; original={}; desired={}; other={}; missing={}; ambiguous={}; "
                "changedDescriptors={}; sameOrderedLayout={}",
                label, action, ContextName(context), identity->owner.hash, identity->weapon.hash,
                identity->item.tdbid.value, identity->item.rngSeed, identity->item.uniqueCounter,
                identity->item.structure, identity->item.flags, observation.sameSpecimen,
                observation.sameIdentity, observation.components, observation.original,
                observation.desired, observation.other, observation.missing, observation.ambiguous,
                observation.changedDescriptors, observation.sameOrderedLayout);
}

bool IsWaiting(LiveAssemblyError error)
{
    using enum LiveAssemblyError;
    return error == OwnerUnavailable || error == OwnerNotAttached || error == SlotEmpty ||
           error == WeaponNotAttached || error == ChangedDuringRead || error == WrongWeaponType;
}

const char* StatusName(Status status)
{
    switch (status) {
    case Status::Verified:
        return "verified";
    case Status::InvalidBatch:
        return "invalid-batch";
    case Status::Cancelled:
        return "cancelled";
    case Status::AssemblyUnavailable:
        return "assembly-unavailable";
    case Status::ObservationChanged:
        return "observation-changed";
    case Status::RefreshUnavailable:
        return "refresh-unavailable";
    case Status::RefreshFailed:
        return "refresh-failed";
    case Status::VerificationFailed:
        return "verification-failed";
    case Status::UnexpectedException:
        return "unexpected-exception";
    case Status::Pending:
        return "pending";
    }

    return "unknown";
}

void ReportWrite(spdlog::logger& logger, const char* action, Phase phase,
                 const ComponentWriteResult& result)
{
    logger.info("[Temporary] [MD] {}; case={}; status={}; code={}; attempted={}; refreshed={}; "
                "assemblyError={}; nativeThread={}",
                action, PhaseName(phase), StatusName(result.status),
                static_cast<unsigned>(result.status), result.attempted, result.refreshed,
                result.assemblyFailure ? static_cast<int>(result.assemblyFailure->error) : -1,
                GetCurrentThreadId());
}

} // namespace

struct MaterialApplicationProbe::State {
    State(const NativeFlightRegistry::RequestFactory& factory, const PostNativeTask& native,
          std::shared_ptr<spdlog::logger> sink)
        : logger(std::move(sink)), pipeline(MakeLiveAppearanceResolutionPipeline(factory, native))
    {
    }

    std::shared_ptr<spdlog::logger> logger;
    LiveAppearanceResolutionPipeline pipeline;
    std::atomic_bool ready{false};
    Phase phase = Phase::DonorWorld;
    bool associated = false;
    bool failed = false;
    bool originalPreviewRestored = false;
    bool finalPreviewReplacementBaselineObserved = false;
    bool appliedVerified = false;
    std::size_t actionIndex = 0;
    std::size_t stagesCompleted = 0;
    Clock::time_point previewCaptureNotBefore{};
    std::size_t worldTargetSamples = 0;
    std::size_t worldTargetDesiredSamples = 0;
    std::size_t monitorContext = 0;
    std::array<std::optional<ComponentBatch>, 2> references;
    std::array<LifecycleSamples, 2> observations;
    bool restoreUnverified = false;
    std::optional<LiveAssemblySnapshot> sample;
    std::array<std::optional<ResolvedLiveAppearance>, 2> donors;
    std::optional<RED4ext::ItemID> targetItem;
    std::optional<ComponentBatch> plan;
    std::optional<LiveAssemblyError> waiting;

    LiveAppearanceRecipe NextRecipe() const
    {
        if (phase == Phase::Monitor) {
            return {monitorContext == 0 ? ItemOwnerContext::World
                                        : ItemOwnerContext::InventoryPreview,
                    LiveAppearanceDetail::ObservedOnly, std::nullopt};
        }

        return {IsPreview(phase) ? ItemOwnerContext::InventoryPreview : ItemOwnerContext::World,
                associated ? LiveAppearanceDetail::LogicalAssociations
                           : LiveAppearanceDetail::ObservedOnly,
                associated && sample ? std::optional{sample->identity} : std::nullopt};
    }

    void Retry()
    {
        associated = false;
        sample.reset();
    }

    bool AcceptSpecimen(const RED4ext::ItemID& item) const
    {
        // [Temporary] Explicit user-selected RD test fixtures, not a resolver mapping.
        // Discover the actual body/root providers and desired values from each specimen.
        const auto& donor = donors[0];
        switch (phase) {
        case Phase::DonorWorld:
            return item.tdbid == RED4ext::TweakDBID("Items.Preset_Grad_Neon");
        case Phase::DonorPreview:
            return donor && SameSpecimen(item, donor->assembly.identity.item);
        case Phase::TargetWorld:
            return item.tdbid == RED4ext::TweakDBID("Items.Preset_Grad_Military") && donor &&
                   !SameSpecimen(item, donor->assembly.identity.item);
        case Phase::TargetPreview:
            return targetItem && SameSpecimen(item, *targetItem);
        case Phase::Monitor:
        case Phase::Complete:
            return false;
        }
        return false;
    }

    void ObserveModel(ResolvedLiveAppearance model)
    {
        waiting.reset();
        const auto& identity = model.assembly.identity;
        const auto meshes =
            std::ranges::count_if(model.assembly.components, [](const auto& component) {
                return component.descriptor.mesh.has_value();
            });
        if (!meshes || !AcceptSpecimen(identity.item)) {
            Retry();
            return;
        }

        if (!associated) {
            if (sample && SameObservation(*sample, model.assembly)) {
                associated = true;
            } else {
                sample = std::move(model.assembly);
            }
            return;
        }

        if (!sample || !SameObservation(*sample, model.assembly) || !model.composition) {
            Retry();
            return;
        }

        logger->info("[Temporary] [MD] captured; case={}; owner={}; weapon={}; record={}; "
                     "seed={}; flags={}; components={}; meshes={}; workerThread={}",
                     PhaseName(phase), identity.owner.hash, identity.weapon.hash,
                     identity.item.tdbid.value, identity.item.rngSeed, identity.item.flags,
                     model.assembly.components.size(), meshes, GetCurrentThreadId());
        Retry();
        switch (phase) {
        case Phase::DonorWorld:
            donors[0] = std::move(model);
            phase = Phase::DonorPreview;
            logger->info(
                "[Temporary] [MD] donor world captured; open inventory with Neon Grad selected");
            break;
        case Phase::DonorPreview:
            donors[1] = std::move(model);
            phase = Phase::TargetWorld;
            logger->info("[Temporary] [MD] donor preview captured; close inventory, draw Military "
                         "Grad and keep it drawn until world baseline captured");
            break;
        case Phase::TargetWorld:
        case Phase::TargetPreview: {
            const auto context = IsPreview(phase) ? 1U : 0U;
            const auto& donor = donors[context];
            if (donor) {
                references[context] = BuildBatch(*logger, model, *donor);
            }
            const auto& reference = references[context];
            if (!reference) {
                logger->warn("[Temporary] [MD] plan rejected; case={}; no writes",
                             PhaseName(phase));
                failed = true;
                break;
            }

            if (phase == Phase::TargetWorld) {
                targetItem = identity.item;
                phase = Phase::TargetPreview;
                // Give the user time to open inventory without treating the timer as
                // proof of preview visibility. Attached slot observation remains the gate.
                previewCaptureNotBefore = Clock::now() + std::chrono::seconds(10);
                logger->info("[Temporary] [MD] Military world baseline captured; read-only; "
                             "open inventory now with Military Grad selected; preview capture "
                             "starts in 10 seconds; keep inventory open until action prompt");
            } else {
                plan = *reference;
            }
            break;
        }
        case Phase::Monitor:
        case Phase::Complete:
            failed = true;
            break;
        }
    }

    void ObserveFailure(const LiveAppearanceResolutionPipeline::Failed& failure)
    {
        const auto* reason = std::get_if<LiveAppearanceFailure>(&failure.reason);
        const auto* assembly = reason ? std::get_if<LiveAssemblyFailure>(reason) : nullptr;
        const auto* domain = reason ? std::get_if<LiveAppearanceError>(reason) : nullptr;
        if (assembly && IsWaiting(assembly->error)) {
            if (waiting != assembly->error) {
                logger->info("[Temporary] [MD] waiting; case={}; code={}", PhaseName(phase),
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

        logger->warn("[Temporary] [MD] resolution failure; case={}; stage={}", PhaseName(phase),
                     failure.stageIndex);
        failed = true;
    }

    void StartAction()
    {
        observations = {};
        logger->info("[Temporary] [MD] action; stage={}/{}; name={}; seconds={}; {}",
                     actionIndex + 1, actions.size(), actions[actionIndex].name,
                     actionWindow.count(), actions[actionIndex].instruction);
    }

    void RecordObservation(LifecycleObservation observation)
    {
        auto& samples = observations[monitorContext];
        ++samples.reads;
        if (monitorContext == 0 && observation.sameSpecimen) {
            ++worldTargetSamples;
            if (observation.desired != 0) {
                ++worldTargetDesiredSamples;
            }
        }

        if (samples.previous != observation) {
            ++samples.transitions;
            if (samples.transitions <= 16) {
                ReportObservation(*logger, actions[actionIndex].name, monitorContext, observation,
                                  "observation");
            }
            samples.previous = observation;
        }
    }

    void EndAction()
    {
        for (std::size_t context = 0; context < observations.size(); ++context) {
            const auto& samples = observations[context];
            logger->info("[Temporary] [MD] stage summary; name={}; context={}; samples={}; "
                         "transitions={}; suppressed={}",
                         actions[actionIndex].name, ContextName(context), samples.reads,
                         samples.transitions,
                         samples.transitions > 16 ? samples.transitions - 16 : 0);
            if (samples.previous) {
                ReportObservation(*logger, actions[actionIndex].name, context, *samples.previous,
                                  "stage final observation");
            }
        }
        if (actionIndex + 1 == actions.size()) {
            const auto& preview = observations[1].previous;
            const auto& reference = references[1];
            // Report the last sampled replacement separately from cleanup of the
            // original attachment. This cannot prove the old preview was destroyed.
            finalPreviewReplacementBaselineObserved =
                preview && reference && preview->sameSpecimen && !preview->sameIdentity &&
                preview->sameOrderedLayout && preview->changedDescriptors == 0 &&
                preview->original == reference->changes.size();
        }

        ++stagesCompleted;
    }

    void ObserveLifecycle(const LiveAppearanceResolutionPipeline::Outcome& outcome)
    {
        if (const auto* model = std::get_if<ResolvedLiveAppearance>(&outcome)) {
            const auto& reference = references[monitorContext];
            if (reference) {
                RecordObservation(CompareLifecycle(*reference, model->assembly));
                return;
            }
        } else if (const auto* failure =
                       std::get_if<LiveAppearanceResolutionPipeline::Failed>(&outcome)) {
            const auto* reason = std::get_if<LiveAppearanceFailure>(&failure->reason);
            const auto* assembly = reason ? std::get_if<LiveAssemblyFailure>(reason) : nullptr;
            if (assembly && IsWaiting(assembly->error)) {
                LifecycleObservation observation;
                observation.unavailable = assembly->error;
                RecordObservation(observation);
                return;
            }

            logger->warn("[Temporary] [MD] monitor failure; context={}; stage={}; assemblyCode={}",
                         ContextName(monitorContext), failure->stageIndex,
                         assembly ? static_cast<int>(assembly->error) : -1);
        }

        logger->warn("[Temporary] [MD] unexpected monitor outcome; requesting guarded cleanup");
        failed = true;
    }

    void Observe(LiveAppearanceResolutionPipeline::Outcome outcome) noexcept
    {
        try {
            if (phase == Phase::Monitor) {
                ObserveLifecycle(outcome);
            } else if (auto* model = std::get_if<ResolvedLiveAppearance>(&outcome)) {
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

void MaterialApplicationProbe::Start(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native,
                                     const std::shared_ptr<spdlog::logger>& logger)
{
    state = std::make_shared<State>(factory, native, logger);
    deadline = Clock::now() + observationWindow;
    nextPoll = Clock::now();
    logger->flush_on(spdlog::level::info);
    logger->info(
        "[Temporary] [MD] probe started; nativeThread={}; draw Neon Grad FIRST; "
        "donors and world read-only; single Military preview Barrel/Magazine/MagazineEmpty "
        "application with coordinated peers; follow action prompts; no automatic reapplication; "
        "guarded cleanup only",
        GetCurrentThreadId());
}

void MaterialApplicationProbe::BeginBatch()
{
    auto& owner = *state;
    active = std::move(owner.plan);
    owner.plan.reset();
    const auto& donor = owner.donors[1];
    if (!active || !donor ||
        active->baseline.identity.context != ItemOwnerContext::InventoryPreview ||
        donor->assembly.identity.context != ItemOwnerContext::InventoryPreview) {
        owner.failed = true;
        active.reset();
        return;
    }
    const auto& batch = *active;

    // Record the recovery baseline and fail-safe next action before any native call
    // (including the negative controls). An unexpected partial write must not lose recovery.
    owner.restoreUnverified = true;
    writePhase = WritePhase::Restore;
    nextAction = Clock::now();
    const auto rejected = [&](const char* label, const ComponentWriteResult& result,
                              Status expected) {
        const bool passed = result.status == expected && result.attempted == 0;
        if (!passed) {
            owner.failed = true;
            if (result.attempted == 0) {
                owner.restoreUnverified = false;
                active.reset();
            }
        }
        ReportWrite(*owner.logger, label, owner.phase, result);
        return passed;
    };

    // Negative control: cancellation cannot reach the first write.
    std::stop_source cancelled;
    cancelled.request_stop();
    if (!rejected("cancelled control", ApplyComponentBatch(batch, cancelled.get_token()),
                  Status::Cancelled)) {
        return;
    }

    // Negative control: an observed donor identity cannot authorize a target write.
    auto stale = batch;
    stale.baseline.identity = donor->assembly.identity;
    if (!rejected("stale identity control", ApplyComponentBatch(stale, lifetime.get_token()),
                  Status::ObservationChanged)) {
        return;
    }

    // Negative control: dropping one independently matched root peer is invalid.
    auto incomplete = batch;
    incomplete.changes.pop_back();
    if (!rejected("incomplete peer control", ApplyComponentBatch(incomplete, lifetime.get_token()),
                  Status::InvalidBatch)) {
        return;
    }

    const auto started = Clock::now();
    const auto applied = ApplyComponentBatch(batch, lifetime.get_token());
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started);
    if (applied.status != Status::Verified || applied.attempted != batch.changes.size() ||
        applied.refreshed != batch.changes.size()) {
        owner.failed = true;
        if (!applied.attempted) {
            owner.restoreUnverified = false;
            active.reset();
        }

        ReportWrite(*owner.logger, "apply", owner.phase, applied);
        return;
    }

    ReportWrite(*owner.logger, "apply", owner.phase, applied);
    owner.logger->info("[Temporary] [MD] apply duration; us={}", elapsed.count());

    writePhase = WritePhase::CheckApplied;
    nextAction = Clock::now() + verifyDelay;
    owner.logger->info("[Temporary] [MD] material applied to preview only; keep inventory open "
                       "on Military Grad until first action prompt");
}

void MaterialApplicationProbe::AdvanceBatch()
{
    auto& owner = *state;
    if (!active || Clock::now() < nextAction) {
        return;
    }

    const auto token = lifetime.get_token();
    switch (writePhase) {
    case WritePhase::CheckApplied: {
        const auto checked = VerifyComponentBatch(*active, false, token);
        ReportWrite(*owner.logger, "delayed applied verification", owner.phase, checked);
        if (checked.status != Status::Verified) {
            owner.failed = true;
            writePhase = WritePhase::Restore;
            nextAction = Clock::now();
        } else {
            owner.appliedVerified = true;
            owner.phase = Phase::Monitor;
            writePhase = WritePhase::Monitor;
            owner.StartAction();
            nextAction = Clock::now() + actionWindow;
            nextPoll = Clock::now();
        }
        break;
    }
    case WritePhase::Monitor:
        break;
    case WritePhase::Restore: {
        const auto restored = RestoreComponentBatch(*active, token);
        ReportWrite(*owner.logger, "restore", owner.phase, restored);
        if (restored.status != Status::Verified) {
            if (restored.attempted != 0 || (restored.status != Status::ObservationChanged &&
                                            restored.status != Status::AssemblyUnavailable)) {
                owner.failed = true;
            }
            owner.logger->warn("[Temporary] [MD] original preview restoration unverified; "
                               "no replacement or detached writes; reload test save or exit");
            owner.phase = Phase::Complete;
            active.reset();
            return;
        }
        writePhase = WritePhase::CheckRestored;
        nextAction = Clock::now() + verifyDelay;
        break;
    }
    case WritePhase::CheckRestored: {
        const auto checked = VerifyComponentBatch(*active, true, token);
        ReportWrite(*owner.logger, "delayed restored verification", owner.phase, checked);
        owner.restoreUnverified = checked.status != Status::Verified;
        active.reset();
        if (owner.restoreUnverified) {
            owner.failed = true;
            return;
        }

        owner.originalPreviewRestored = true;
        owner.phase = Phase::Complete;
        owner.logger->info("[Temporary] [MD] original preview assembly restored and verified");
        break;
    }
    }
}

void MaterialApplicationProbe::AdvanceMonitor()
{
    auto& owner = *state;
    const auto now = Clock::now();
    if (owner.failed || now >= deadline) {
        writePhase = WritePhase::Restore;
        nextAction = now;
        return;
    }

    if (now < nextAction) {
        return;
    }

    owner.EndAction();
    if (owner.actionIndex + 1 == actions.size()) {
        owner.logger->info("[Temporary] [MD] observation sequence finished; attempting guarded "
                           "restoration of original preview assembly only");
        writePhase = WritePhase::Restore;
        nextAction = now;
        return;
    }

    ++owner.actionIndex;
    owner.StartAction();
    nextAction = now + actionWindow;
}

void MaterialApplicationProbe::Finish(bool timedOut)
{
    state->logger->info("[Temporary] [MD] probe complete; appliedVerified={}; "
                        "stagesCompleted={}/{}; originalPreviewRestored={}; "
                        "finalPreviewReplacementBaselineObserved={}; worldWrites=0; "
                        "worldTargetSamples={}; worldTargetDesiredSamples={}; "
                        "deadlineReached={}; failed={}; restorationUnverified={}",
                        state->appliedVerified, state->stagesCompleted, actions.size(),
                        state->originalPreviewRestored,
                        state->finalPreviewReplacementBaselineObserved, state->worldTargetSamples,
                        state->worldTargetDesiredSamples, timedOut, state->failed,
                        state->restoreUnverified);
    state.reset();
}

void MaterialApplicationProbe::Update(ExecutionHost& host)
{
    if (!state) {
        return;
    }

    if (operation) {
        if (!state->ready.exchange(false, std::memory_order_acquire)) {
            return;
        }
        operation.reset();
        if (state->phase == Phase::Monitor) {
            state->monitorContext = 1 - state->monitorContext;
        }
    }

    if (active) {
        if (writePhase == WritePhase::Monitor) {
            AdvanceMonitor();
        }

        if (writePhase != WritePhase::Monitor) {
            AdvanceBatch();
            return;
        }
    }

    const auto now = Clock::now();
    if (state->failed || state->phase == Phase::Complete || now >= deadline) {
        Finish(now >= deadline);
        return;
    }

    if (state->plan) {
        BeginBatch();
        return;
    }

    if (now < nextPoll ||
        (state->phase == Phase::TargetPreview && now < state->previewCaptureNotBefore)) {
        return;
    }

    nextPoll = now + (state->phase == Phase::Monitor ? monitorInterval : observationInterval);
    operation =
        host.Submit(state->pipeline, state->NextRecipe(), {},
                    [mailbox = state](auto outcome) { mailbox->Observe(std::move(outcome)); });
    if (!operation) {
        state->logger->warn("[Temporary] [MD] observation rejected");
        state->failed = true;
    }
}

void MaterialApplicationProbe::Close() noexcept
{
    lifetime.request_stop();
    if (operation) {
        operation->Cancel();
    }

    // Exit/unload are not established mutation contexts. Never attempt a detached refresh.
    try {
        if (active && state) {
            state->logger->warn(
                "[Temporary] [MD] exited before restoration verified; no exit-time writes");
        }
    } catch (...) {
        OutputDebugStringA("[Temporary] [MD] Could not log restoration warning during teardown.\n");
    }
    active.reset();
    state.reset();
}

} // namespace SkinShaker
