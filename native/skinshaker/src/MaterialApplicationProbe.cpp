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
using Status = MaterialWriteStatus;
using Difference = ComponentDifference;
constexpr auto observationWindow = std::chrono::minutes(8);
constexpr auto observationInterval = std::chrono::milliseconds(500);
constexpr auto visualWindow = std::chrono::seconds(15);
constexpr auto verifyDelay = std::chrono::milliseconds(750);

enum class Phase : std::uint8_t { DonorWorld, DonorPreview, TargetWorld, TargetPreview, Complete };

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
std::optional<MaterialBatch> BuildBatch(spdlog::logger& logger,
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
            logger.warn("[Temporary] [MB] selected slot provider unavailable or ambiguous; slot={}",
                        slotName);
            return {};
        }

        const auto path = *provider;
        if (std::ranges::any_of(targets, [path](const auto& existing) {
                return existing.current.provider == path;
            })) {
            logger.warn("[Temporary] [MB] repeated selected provider; slot={}", slotName);
            return {};
        }

        auto selected = GroupTarget(target, donor, path);
        if (!selected) {
            logger.warn("[Temporary] [MB] selected provider group unavailable; slot={}", slotName);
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

    MaterialBatch batch{target.assembly, {}};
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

    logger.info("[Temporary] [MB] plan; context={}; rootProvider={}; selectedChanges={}; "
                "baseChanges={}; magazineChanges={}; magazineEmptyChanges={}; "
                "coordinatedPeers={}; writes={}; workerThread={}",
                preview ? "preview" : "world", root->hash, selectedChanges, slotChanges[0],
                slotChanges[1], slotChanges[2], batch.changes.size() - selectedChanges,
                batch.changes.size(), GetCurrentThreadId());
    for (std::size_t group = 0; group < selectedSlots.size(); ++group) {
        logger.info("[Temporary] [MB] selected group; slot={}; provider={}; changes={}",
                    selectedSlots[group], targets[group].current.provider.hash, slotChanges[group]);
    }

    for (const auto& change : batch.changes) {
        const auto& component = batch.baseline.components[change.occurrence].descriptor;
        if (!component.mesh) {
            return {};
        }
        logger.info("[Temporary] [MB] planned occurrence; index={}; provider={}; name={}; "
                    "mesh={}; original={}; desired={}",
                    change.occurrence, component.appearancePath.hash, component.name.hash,
                    component.mesh->mesh.hash, component.mesh->appearance.hash,
                    change.desired.hash);
    }

    return batch;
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
    }

    return "unknown";
}

void ReportWrite(spdlog::logger& logger, const char* action, Phase phase,
                 const MaterialWriteResult& result)
{
    logger.info("[Temporary] [MB] {}; case={}; status={}; code={}; attempted={}; refreshed={}; "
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
    bool worldRestored = false;
    bool previewRestored = false;
    bool restoreUnverified = false;
    std::optional<LiveAssemblySnapshot> sample;
    std::array<std::optional<ResolvedLiveAppearance>, 2> donors;
    std::optional<RED4ext::ItemID> targetItem;
    std::optional<MaterialBatch> plan;
    std::optional<LiveAssemblyError> waiting;

    LiveAppearanceRecipe NextRecipe() const
    {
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

        logger->info("[Temporary] [MB] captured; case={}; owner={}; weapon={}; record={}; "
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
                "[Temporary] [MB] donor world captured; open inventory with Neon Grad selected");
            break;
        case Phase::DonorPreview:
            donors[1] = std::move(model);
            phase = Phase::TargetWorld;
            logger->info(
                "[Temporary] [MB] donor preview captured; close inventory and draw Military Grad");
            break;
        case Phase::TargetWorld:
        case Phase::TargetPreview: {
            const auto& donor = donors[IsPreview(phase) ? 1 : 0];
            if (phase == Phase::TargetWorld) {
                targetItem = identity.item;
            }
            if (donor) {
                plan = BuildBatch(*logger, model, *donor);
            }
            if (!plan) {
                logger->warn("[Temporary] [MB] plan rejected; case={}; no writes",
                             PhaseName(phase));
                failed = true;
            }
            break;
        }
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
                logger->info("[Temporary] [MB] waiting; case={}; code={}", PhaseName(phase),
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

        logger->warn("[Temporary] [MB] resolution failure; case={}; stage={}", PhaseName(phase),
                     failure.stageIndex);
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

void MaterialApplicationProbe::Start(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native,
                                     const std::shared_ptr<spdlog::logger>& logger)
{
    state = std::make_shared<State>(factory, native, logger);
    deadline = Clock::now() + observationWindow;
    nextPoll = Clock::now();
    logger->flush_on(spdlog::level::info);
    logger->info(
        "[Temporary] [MB] probe started; nativeThread={}; draw Neon Grad FIRST; "
        "donor read-only; Military Barrel/Magazine/MagazineEmpty only; 15s automatic restore; "
        "do not switch or close context until restored",
        GetCurrentThreadId());
}

void MaterialApplicationProbe::BeginBatch()
{
    auto& owner = *state;
    active = std::move(owner.plan);
    owner.plan.reset();
    const auto& donor = owner.donors[IsPreview(owner.phase) ? 1 : 0];
    if (!active || !donor) {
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
    const auto rejected = [&](const char* label, const MaterialWriteResult& result,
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
    if (!rejected("cancelled control", ApplyMaterialBatch(batch, cancelled.get_token()),
                  Status::Cancelled)) {
        return;
    }

    // Negative control: an observed donor identity cannot authorize a target write.
    auto stale = batch;
    stale.baseline.identity = donor->assembly.identity;
    if (!rejected("stale identity control", ApplyMaterialBatch(stale, lifetime.get_token()),
                  Status::ObservationChanged)) {
        return;
    }

    // Negative control: removing one independently selected overlapping peer is invalid.
    if (IsPreview(owner.phase)) {
        auto incomplete = batch;
        incomplete.changes.pop_back();
        if (!rejected("incomplete peer control",
                      ApplyMaterialBatch(incomplete, lifetime.get_token()), Status::InvalidBatch)) {
            return;
        }
    }

    const auto started = Clock::now();
    const auto applied = ApplyMaterialBatch(batch, lifetime.get_token());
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
    owner.logger->info("[Temporary] [MB] apply duration; us={}", elapsed.count());

    writePhase = WritePhase::CheckApplied;
    restoreAt = Clock::now() + visualWindow;
    nextAction = Clock::now() + verifyDelay;
    owner.logger->info("[Temporary] [MB] material applied; case={}; inspect for 15 seconds; "
                       "KEEP this weapon/context until restored",
                       PhaseName(owner.phase));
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
        const auto checked = VerifyMaterialBatch(*active, false, token);
        ReportWrite(*owner.logger, "delayed applied verification", owner.phase, checked);
        if (checked.status != Status::Verified) {
            owner.failed = true;
        }
        writePhase = WritePhase::Restore;
        nextAction = owner.failed ? Clock::now() : restoreAt;
        break;
    }
    case WritePhase::Restore: {
        const auto restored = RestoreMaterialBatch(*active, token);
        ReportWrite(*owner.logger, "restore", owner.phase, restored);
        if (restored.status != Status::Verified) {
            owner.failed = true;
            owner.logger->warn("[Temporary] [MB] restoration unverified; no further writes");
            active.reset();
            return;
        }
        writePhase = WritePhase::CheckRestored;
        nextAction = Clock::now() + verifyDelay;
        break;
    }
    case WritePhase::CheckRestored: {
        const auto checked = VerifyMaterialBatch(*active, true, token);
        ReportWrite(*owner.logger, "delayed restored verification", owner.phase, checked);
        owner.restoreUnverified = checked.status != Status::Verified;
        active.reset();
        if (owner.restoreUnverified) {
            owner.failed = true;
            return;
        }

        if (owner.phase == Phase::TargetWorld) {
            owner.worldRestored = true;
            if (!owner.failed) {
                owner.phase = Phase::TargetPreview;
                owner.logger->info("[Temporary] [MB] world restored; now open inventory with "
                                   "Military Grad selected");
            }
        } else {
            owner.previewRestored = true;
            owner.phase = Phase::Complete;
            owner.logger->info("[Temporary] [MB] preview restored");
        }
        nextPoll = Clock::now() + observationInterval;
        break;
    }
    }
}

void MaterialApplicationProbe::Finish(bool timedOut)
{
    state->logger->info("[Temporary] [MB] probe complete; worldRestored={}; previewRestored={}; "
                        "controlsMatch={}; deadlineReached={}; failed={}; restorationUnverified={}",
                        state->worldRestored, state->previewRestored,
                        state->worldRestored && state->previewRestored && !state->failed &&
                            !state->restoreUnverified,
                        timedOut, state->failed, state->restoreUnverified);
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
    }

    if (active) {
        AdvanceBatch();
        return;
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

    if (now < nextPoll) {
        return;
    }

    nextPoll = now + observationInterval;
    operation =
        host.Submit(state->pipeline, state->NextRecipe(), {},
                    [mailbox = state](auto outcome) { mailbox->Observe(std::move(outcome)); });
    if (!operation) {
        state->logger->warn("[Temporary] [MB] observation rejected");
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
                "[Temporary] [MB] exited before restoration verified; no exit-time writes");
        }
    } catch (...) {
        OutputDebugStringA("[Temporary] [MB] Could not log restoration warning during teardown.\n");
    }
    active.reset();
    state.reset();
}

} // namespace SkinShaker
