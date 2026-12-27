#include <ironfixer/MeshResourceTrial.hpp>

#include "MeshResourceAccess.hpp"

#include <algorithm>
#include <stdexcept>

namespace IronFixer {
namespace {

using Status = MeshTrialStatus;
using WriteStatus = ComponentWriteStatus;

enum class Phase : std::uint8_t {
    Donor,
    MaskOnly,
    AwaitApply,
    AwaitFinalApply,
    Applied,
    AwaitRestore,
    AwaitFinalRestore,
    Failed
};

std::optional<std::size_t> FindUnique(const LiveAssemblySnapshot& snapshot, RED4ext::CName name)
{
    if (name.IsNone()) {
        return {};
    }

    std::optional<std::size_t> selected;
    for (std::size_t index = 0; index < snapshot.components.size(); ++index) {
        if (snapshot.components[index].descriptor.name == name) {
            if (selected) {
                return {};
            }

            selected = index;
        }
    }

    return selected;
}

Status AdapterFailure(WriteStatus status)
{
    switch (status) {
    case WriteStatus::Cancelled:
        return Status::Cancelled;
    case WriteStatus::InvalidBatch:
        return Status::PlanRejected;
    case WriteStatus::AssemblyUnavailable:
        return Status::AssemblyUnavailable;
    case WriteStatus::ObservationChanged:
        return Status::ObservationChanged;
    case WriteStatus::RefreshUnavailable:
        return Status::SignatureMismatch;
    case WriteStatus::RefreshFailed:
    case WriteStatus::UnexpectedException:
        return Status::InvocationUnconfirmed;
    case WriteStatus::Pending:
    case WriteStatus::VerificationFailed:
        return Status::EffectiveResourceNotObserved;
    case WriteStatus::Verified:
        break;
    }

    return Status::InvalidPhase;
}

// A trial has exactly one selected mesh occurrence, checked before staging.
auto& TrialMesh(auto& batch)
{
    auto& mesh = batch.baseline.components.at(batch.changes.front().occurrence).descriptor.mesh;
    if (!mesh) {
        throw std::logic_error("Trial batch has no mesh descriptor");
    }

    return *mesh;
}

// Copy only the expected mask, never replace the exact observation with a fresh baseline.
ComponentBatch WithMask(const ComponentBatch& batch, std::uint64_t mask)
{
    auto copy = batch;
    TrialMesh(copy).chunkMask = mask;
    return copy;
}

std::uint64_t OriginalMask(const MeshTrialPlan& plan)
{
    return TrialMesh(plan.mask).chunkMask;
}

void ReadTrialEvidence(const MeshTrialPlan& plan, const LifecycleToken& session,
                       MeshTrialResult& result)
{
    result.order = plan.order;
    result.originalMask = OriginalMask(plan);
    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    const auto index = plan.resource.changes.front().occurrence;
    const auto& expected = plan.resource.baseline.components.at(index);
    if (!live || live->snapshot.identity != plan.resource.baseline.identity ||
        index >= live->snapshot.components.size()) {
        return;
    }

    const auto& observed = live->snapshot.components[index];
    if (observed.id.unk00 != expected.id.unk00 ||
        observed.descriptor.name != expected.descriptor.name ||
        observed.descriptor.type != expected.descriptor.type || !observed.descriptor.mesh) {
        return;
    }

    result.observedMask = observed.descriptor.mesh->chunkMask;
    result.observedResource = observed.descriptor.mesh->mesh;
    const auto access = Detail::ReadSkinnedComponent(*live, index);
    if (access && access->component->meshHandle) {
        result.effectiveResource = access->component->meshHandle->path;
    }
}

} // namespace

std::optional<MeshTrialPlan> PlanMeshResourceTrial(ComponentBatch resource, MeshTrialOrder order)
{
    if (resource.changes.size() != 1) {
        return {};
    }

    const auto& change = resource.changes.front();
    const auto* path = std::get_if<RED4ext::ResourcePath>(&change.desired);
    if (!path || path->IsEmpty() || change.occurrence >= resource.baseline.components.size() ||
        resource.baseline.identity.context != ItemOwnerContext::World) {
        return {};
    }

    const auto& mesh = resource.baseline.components[change.occurrence].descriptor.mesh;
    if (!mesh || mesh->chunkMask == 0) {
        return {};
    }

    ComponentBatch mask{resource.baseline, {{change.occurrence, std::uint64_t{0}}}};
    if (order == MeshTrialOrder::MaskBeforeResource) {
        resource = WithMask(resource, 0);
    } else {
        TrialMesh(mask).mesh = *path;
    }

    return MeshTrialPlan{order, std::move(resource), std::move(mask)};
}

struct MeshResourceTrial::Backing {
    LifecycleToken session;
    Phase phase = Phase::Donor;
    LiveAssemblyIdentity donorIdentity;
    RED4ext::ResourcePath donorTemplate;
    ComponentDescriptor donorDescriptor;
    RED4ext::Handle<RED4ext::CMesh> donor;
    std::optional<MeshTrialPlan> plan;
    AssemblyLifetime lifetime;
    bool maskReset = false;
};

MeshResourceTrial::MeshResourceTrial() noexcept = default;
MeshResourceTrial::~MeshResourceTrial() = default;

bool MeshResourceTrial::Active() const noexcept
{
    return backing != nullptr;
}

bool MeshResourceTrial::Outstanding() const noexcept
{
    return backing && backing->plan.has_value();
}

bool MeshResourceTrial::SessionExpired() const noexcept
{
    return backing && backing->session.stop_requested();
}

void MeshResourceTrial::Close(bool nativeAccess) noexcept
{
    if (nativeAccess) {
        backing.reset();
    } else {
        [[maybe_unused]] auto* abandoned = backing.release();
    }
}

MeshTrialResult MeshResourceTrial::Execute(MeshTrialAction action, RED4ext::CName name,
                                           const LifecycleToken& session)
{
    MeshTrialResult result{Status::InvalidPhase};
    if (session.stop_requested() || (backing && backing->session != session)) {
        result.status = Status::Cancelled;
        return result;
    }

    if (action == MeshTrialAction::Discard) {
        if (!Outstanding()) {
            Close(true);
            result.status = Status::Discarded;
        }
        return result;
    }

    if (action == MeshTrialAction::Capture) {
        if (Outstanding()) {
            return result;
        }

        auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
        auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
        if (!live) {
            result.status = Status::AssemblyUnavailable;
            return result;
        }

        result.weapon = live->snapshot.identity.weapon;
        const auto index = FindUnique(live->snapshot, name);
        const auto access = index ? Detail::ReadSkinnedComponent(*live, *index) : std::nullopt;
        if (!index || !access) {
            result.status = Status::ComponentUnavailable;
            return result;
        }

        const auto& descriptor = live->snapshot.components[*index].descriptor;
        if (!descriptor.mesh ||
            !Detail::EffectiveMeshMatches(*access->component, descriptor.mesh->mesh,
                                          descriptor.mesh->appearance)) {
            result.status = Status::EffectiveResourceNotObserved;
            return result;
        }

        auto captured = std::make_unique<Backing>();
        captured->session = session;
        captured->donorIdentity = live->snapshot.identity;
        captured->donorTemplate = live->snapshot.entityTemplate;
        captured->donorDescriptor = descriptor;
        captured->donor = access->component->meshHandle;
        result.desired = captured->donor->path;
        backing = std::move(captured);
        result.status = Status::DonorCaptured;
        return result;
    }

    if (!Outstanding() || action == MeshTrialAction::Apply) {
        return result;
    }

    auto& trial = *backing;
    auto& plan = trial.plan.value();
    const bool maskFirst = plan.order == MeshTrialOrder::MaskBeforeResource;
    const auto& resource = plan.resource;
    result.weapon = resource.baseline.identity.weapon;
    result.desired = trial.donor->path;
    result.original = TrialMesh(resource).mesh;
    auto finish = [&](Status status, bool close = false) {
        result.status = status;
        ReadTrialEvidence(plan, session, result);
        result.maskReset = trial.maskReset;
        if (close) {
            Close(true);
        }

        return std::move(result);
    };

    // The mask is the only permitted alternative field. Independently validate the
    // complete assembly and effective mesh before classifying a reset as observed.
    auto verifyResource = [&](bool restoring, bool masked) {
        result.adapter =
            VerifyComponentBatch(WithMask(resource, masked ? std::uint64_t{0} : OriginalMask(plan)),
                                 restoring, session, &trial.lifetime);
        if (masked && result.adapter.value().status == WriteStatus::ObservationChanged) {
            auto alternate = WithMask(resource, OriginalMask(plan));
            auto checked = VerifyComponentBatch(alternate, restoring, session, &trial.lifetime);
            if (checked.status == WriteStatus::Verified) {
                trial.maskReset = true;
                result.adapter = std::move(checked);
                if (maskFirst) {
                    plan.resource = std::move(alternate);
                }
            } else if (checked.status == WriteStatus::Pending) {
                // The exact alternate snapshot was recognized, but the effective mesh
                // has not arrived yet. Do not label an in-flight transition as a reset.
                result.adapter = std::move(checked);
            }
        }

        return result.adapter.value().status;
    };

    if (action == MeshTrialAction::Restore) {
        // Recover the synchronous stage if no resource submission was attempted.
        if (trial.phase == Phase::MaskOnly) {
            result.maskAdapter = RestoreComponentBatch(plan.mask, session, &trial.lifetime);
            return finish(result.maskAdapter.value().status == WriteStatus::Verified
                              ? Status::MaskOnlyRestored
                              : Status::DescriptorWriteFailed,
                          result.maskAdapter.value().status == WriteStatus::Verified);
        }

        if (trial.phase != Phase::Applied) {
            return finish(Status::InvalidPhase);
        }

        if (!maskFirst) {
            const auto checked = verifyResource(false, !trial.maskReset);
            if (checked != WriteStatus::Verified) {
                return finish(AdapterFailure(checked));
            }

            result.maskAdapter = RestoreComponentBatch(plan.mask, session, &trial.lifetime);
            if (result.maskAdapter.value().status != WriteStatus::Verified) {
                trial.phase = Phase::Failed;
                return finish(Status::DescriptorWriteFailed);
            }
        }

        result.adapter = RestoreComponentBatch(resource, session, &trial.lifetime);
        if (result.adapter.value().attempted != 0) {
            trial.phase = Phase::AwaitRestore;
        } else if (!maskFirst) {
            // Mask was restored, so subsequent verification needs the unmasked baseline.
            trial.phase = Phase::Failed;
        }

        return finish(result.adapter.value().status == WriteStatus::Pending &&
                              result.adapter.value().attempted != 0
                          ? Status::RestoreSubmitted
                          : AdapterFailure(result.adapter.value().status));
    }

    if (trial.phase == Phase::MaskOnly) {
        result.maskAdapter = VerifyComponentBatch(plan.mask, false, session, &trial.lifetime);
        if (result.maskAdapter.value().status != WriteStatus::Verified) {
            return finish(Status::DescriptorWriteFailed);
        }

        result.adapter = ApplyComponentBatch(resource, session, &trial.lifetime);
        if (result.adapter.value().attempted != 0) {
            trial.phase = Phase::AwaitApply;
        }

        return finish(result.adapter.value().status == WriteStatus::Pending &&
                              result.adapter.value().attempted != 0
                          ? Status::ApplySubmitted
                          : AdapterFailure(result.adapter.value().status));
    }

    if (trial.phase == Phase::AwaitApply) {
        const auto checked = verifyResource(false, maskFirst);
        if (checked != WriteStatus::Verified) {
            return finish(AdapterFailure(checked));
        }

        if (!maskFirst) {
            result.maskAdapter = ApplyComponentBatch(plan.mask, session, &trial.lifetime);
            if (result.maskAdapter.value().status != WriteStatus::Verified) {
                trial.phase = Phase::Failed;
                return finish(Status::DescriptorWriteFailed);
            }

            trial.phase = Phase::AwaitFinalApply;
            return finish(Status::MaskApplied);
        }

        trial.phase = Phase::Applied;
        return finish(trial.maskReset ? Status::AppliedMaskReset : Status::AppliedObserved);
    }

    if (trial.phase == Phase::AwaitFinalApply || trial.phase == Phase::Applied) {
        const auto checked = verifyResource(false, !trial.maskReset);
        if (checked != WriteStatus::Verified) {
            return finish(AdapterFailure(checked));
        }

        trial.phase = Phase::Applied;
        return finish(trial.maskReset ? Status::AppliedMaskReset : Status::AppliedObserved);
    }

    if (trial.phase == Phase::AwaitRestore) {
        const auto checked = verifyResource(true, maskFirst && !trial.maskReset);
        if (checked != WriteStatus::Verified) {
            return finish(AdapterFailure(checked));
        }

        if (!maskFirst) {
            return finish(Status::RestoredObserved, true);
        }

        result.maskAdapter = RestoreComponentBatch(plan.mask, session, &trial.lifetime);
        if (result.maskAdapter.value().status != WriteStatus::Verified) {
            trial.phase = Phase::Failed;
            return finish(Status::DescriptorWriteFailed);
        }

        trial.phase = Phase::AwaitFinalRestore;
        return finish(Status::MaskRestored);
    }

    if (trial.phase == Phase::AwaitFinalRestore) {
        const auto checked = verifyResource(true, false);
        return finish(checked == WriteStatus::Verified ? Status::RestoredObserved
                                                       : AdapterFailure(checked),
                      checked == WriteStatus::Verified);
    }

    return finish(Status::InvalidPhase);
}

MeshTrialPreparation MeshResourceTrial::PrepareApply(RED4ext::CName name,
                                                     const LifecycleToken& session)
{
    MeshTrialResult result{Status::InvalidPhase};
    if (session.stop_requested() || (backing && backing->session != session)) {
        result.status = Status::Cancelled;
        return result;
    }

    if (!backing || Outstanding()) {
        return result;
    }

    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live) {
        result.status = Status::AssemblyUnavailable;
        return result;
    }

    auto& trial = *backing;
    result.weapon = live->snapshot.identity.weapon;
    result.desired = trial.donor->path;
    const auto index = FindUnique(live->snapshot, name);
    const auto access = index ? Detail::ReadSkinnedComponent(*live, *index) : std::nullopt;
    if (!index || !access) {
        result.status = Status::ComponentUnavailable;
        return result;
    }

    const auto& target = live->snapshot.components[*index].descriptor;
    const auto& donor = trial.donorDescriptor;
    if (!target.mesh || !donor.mesh || trial.donorIdentity == live->snapshot.identity ||
        trial.donorTemplate != live->snapshot.entityTemplate || donor.type != target.type ||
        donor.mesh->mesh == target.mesh->mesh) {
        result.status = Status::IncompatibleDonor;
        return result;
    }

    result.original = target.mesh->mesh;
    if (donor.placement != target.placement || donor.skinning != target.skinning) {
        result.status = Status::BindingMismatch;
        return result;
    }

    if (donor.mesh->appearance != target.mesh->appearance ||
        donor.mesh->chunkMask != target.mesh->chunkMask || donor.enabled != target.enabled) {
        result.status = Status::AppearanceMismatch;
        return result;
    }

    if (!Detail::EffectiveMeshMatches(*access->component, target.mesh->mesh,
                                      target.mesh->appearance)) {
        result.status = Status::EffectiveResourceNotObserved;
        return result;
    }

    // Explicit projection: keep the target occurrence's name, stamp and all other fields.
    // The test does not infer a correspondence between two differently named donor components.
    const AppearanceDefinitionKey key{target.appearancePath, target.appearanceName};
    ObservedAppearanceGroup group{key.provider, key.definition, {}, {}};
    std::vector<ComponentDescriptor> components;
    for (std::size_t ordinal = 0; ordinal < live->snapshot.components.size(); ++ordinal) {
        const auto& descriptor = live->snapshot.components[ordinal].descriptor;
        if (descriptor.appearancePath == key.provider &&
            descriptor.appearanceName == key.definition) {
            group.componentIndices.push_back(ordinal);
            auto copy = descriptor;
            if (ordinal == *index) {
                if (!copy.mesh) {
                    result.status = Status::ComponentUnavailable;
                    return result;
                }

                copy.mesh->mesh = trial.donor->path;
            }

            components.push_back(std::move(copy));
        }
    }

    auto observed = std::make_shared<const ResolvedLiveAppearance>(
        ResolvedLiveAppearance{std::move(live->snapshot), {}, {std::move(group)}, {}, {}, {}, {}});
    return AppearanceReconciliationRecipe{std::move(observed),
                                          {{key, key, std::move(components), true}}};
}

MeshTrialResult MeshResourceTrial::ApplyPrepared(MeshTrialPlan plan, const LifecycleToken& session,
                                                 const LifecycleToken& relevance)
{
    MeshTrialResult result{Status::PlanRejected};
    if (session.stop_requested() || relevance.stop_requested() ||
        (backing && backing->session != session)) {
        result.status = Status::Cancelled;
        return result;
    }

    if (!backing || Outstanding() || plan.resource.changes.size() != 1 ||
        plan.mask.changes.size() != 1) {
        return result;
    }

    const bool maskFirst = plan.order == MeshTrialOrder::MaskBeforeResource;
    auto& trial = *backing;
    const auto& change = plan.resource.changes.front();
    const auto* path = std::get_if<RED4ext::ResourcePath>(&change.desired);
    const auto& baseline = maskFirst ? plan.mask.baseline : plan.resource.baseline;
    if (!path || *path != trial.donor->path || change.occurrence >= baseline.components.size() ||
        baseline.identity == trial.donorIdentity ||
        baseline.entityTemplate != trial.donorTemplate ||
        plan.mask.changes.front().occurrence != change.occurrence ||
        plan.mask.changes.front().desired != ComponentValue{std::uint64_t{0}}) {
        return result;
    }

    const auto& descriptor = baseline.components[change.occurrence].descriptor;
    const auto& donor = trial.donorDescriptor;
    if (!descriptor.mesh || !donor.mesh || descriptor.type != donor.type ||
        descriptor.placement != donor.placement || descriptor.skinning != donor.skinning ||
        descriptor.mesh->appearance != donor.mesh->appearance ||
        descriptor.mesh->chunkMask != donor.mesh->chunkMask || descriptor.mesh->chunkMask == 0 ||
        descriptor.enabled != donor.enabled) {
        return result;
    }

    result.weapon = baseline.identity.weapon;
    result.original = descriptor.mesh->mesh;
    result.desired = *path;
    trial.plan.emplace(std::move(plan));
    auto& retained = trial.plan.value();
    if (maskFirst) {
        result.maskAdapter = ApplyComponentBatch(retained.mask, relevance, &trial.lifetime);
        if (result.maskAdapter.value().status != WriteStatus::Verified) {
            result.status = Status::DescriptorWriteFailed;
            ReadTrialEvidence(retained, session, result);
            if (result.maskAdapter.value().attempted != 0) {
                trial.phase = Phase::Failed;
            } else {
                trial.plan.reset();
            }

            return result;
        }

        trial.phase = Phase::MaskOnly;
        ReadTrialEvidence(retained, session, result);
        result.status = Status::MaskFirstApplied;
        return result;
    }

    result.adapter = ApplyComponentBatch(retained.resource, relevance, &trial.lifetime);
    ReadTrialEvidence(retained, session, result);
    if (result.adapter.value().attempted == 0) {
        trial.plan.reset();
        result.status = AdapterFailure(result.adapter.value().status);
        return result;
    }

    trial.phase = Phase::AwaitApply;
    result.status = result.adapter.value().status == WriteStatus::Pending
                        ? Status::ApplySubmitted
                        : AdapterFailure(result.adapter.value().status);
    return result;
}

} // namespace IronFixer
