#include <ironfixer/MeshResourceTrial.hpp>

#include "MeshResourceAccess.hpp"

#include <algorithm>

namespace IronFixer {
namespace {

using Status = MeshTrialStatus;
using WriteStatus = ComponentWriteStatus;

using Phase = ComponentBatchPhase;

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
        return Status::Pending;
    case WriteStatus::VerificationFailed:
        return Status::EffectiveResourceNotObserved;
    case WriteStatus::Verified:
        break;
    }

    return Status::InvalidPhase;
}

void ReadTrialEvidence(const ComponentBatch& batch, const LifecycleToken& session,
                       MeshTrialResult& result)
{
    const auto index = batch.changes.front().occurrence;
    const auto& expected = batch.baseline.components.at(index);
    if (!expected.descriptor.mesh) {
        return;
    }

    result.originalMask = expected.descriptor.mesh->chunkMask;
    result.original = expected.descriptor.mesh->mesh;
    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live || live->snapshot.identity != batch.baseline.identity ||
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

struct MeshResourceTrial::Backing {
    LifecycleToken session;
    LiveAssemblyIdentity donorIdentity;
    RED4ext::ResourcePath donorTemplate;
    ComponentDescriptor donorDescriptor;
    RED4ext::Handle<RED4ext::CMesh> donor;
    std::optional<ComponentBatch> batch;
    AssemblyLifetime lifetime;
    bool restoring = false;
};

MeshResourceTrial::MeshResourceTrial() noexcept = default;
MeshResourceTrial::~MeshResourceTrial() = default;

bool MeshResourceTrial::Active() const noexcept
{
    return backing != nullptr;
}

bool MeshResourceTrial::Outstanding() const noexcept
{
    return backing && backing->batch.has_value();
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
    const auto& batch = trial.batch.value();
    result.weapon = batch.baseline.identity.weapon;
    result.desired = trial.donor->path;

    if (action == MeshTrialAction::Advance) {
        result.adapter = AdvanceComponentBatch(batch, session, trial.lifetime);
    } else if (action == MeshTrialAction::Restore) {
        result.adapter = RestoreComponentBatch(batch, session, &trial.lifetime);
    } else if (action == MeshTrialAction::Verify) {
        result.adapter = VerifyComponentBatch(batch, trial.restoring, session, &trial.lifetime);
    } else {
        return result;
    }

    const auto& adapter = result.adapter.value();
    if (adapter.phase == Phase::AwaitRestoreResource || adapter.phase == Phase::Restored) {
        trial.restoring = true;
    }

    ReadTrialEvidence(batch, session, result);
    if (adapter.status == WriteStatus::Verified) {
        if (trial.restoring && action == MeshTrialAction::Verify) {
            result.status = Status::RestoredObserved;
            Close(true);
        } else {
            result.status =
                trial.restoring ? Status::RestoredAwaitingFinalCheck : Status::AppliedObserved;
        }
    } else if (adapter.status == WriteStatus::Pending && action == MeshTrialAction::Restore &&
               adapter.phase == Phase::AwaitRestoreResource && adapter.attempted != 0) {
        result.status = Status::RestoreSubmitted;
    } else if (adapter.status == WriteStatus::Pending && action == MeshTrialAction::Advance &&
               adapter.phase == Phase::AwaitDescriptorVerification && adapter.attempted != 0) {
        result.status = Status::DescriptorVerificationPending;
    } else {
        result.status = AdapterFailure(adapter.status);
    }

    return result;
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
        donor.mesh->chunkMask != target.mesh->chunkMask || target.mesh->chunkMask == 0 ||
        donor.enabled != target.enabled) {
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
                copy.mesh->chunkMask = 0;
            }

            components.push_back(std::move(copy));
        }
    }

    auto observed = std::make_shared<const ResolvedLiveAppearance>(
        ResolvedLiveAppearance{std::move(live->snapshot), {}, {std::move(group)}, {}, {}, {}, {}});
    return AppearanceReconciliationRecipe{std::move(observed),
                                          {{key, key, std::move(components), true}}};
}

MeshTrialResult MeshResourceTrial::ApplyPrepared(ComponentBatch batch,
                                                 const LifecycleToken& session,
                                                 const LifecycleToken& relevance)
{
    MeshTrialResult result{Status::PlanRejected};
    if (session.stop_requested() || relevance.stop_requested() ||
        (backing && backing->session != session)) {
        result.status = Status::Cancelled;
        return result;
    }

    if (!backing || Outstanding() || batch.changes.size() != 2) {
        return result;
    }

    auto& trial = *backing;
    const auto resource = std::ranges::find_if(batch.changes, [](const auto& change) {
        return std::holds_alternative<RED4ext::ResourcePath>(change.desired);
    });
    if (resource == batch.changes.end() ||
        std::get<RED4ext::ResourcePath>(resource->desired) != trial.donor->path ||
        resource->occurrence >= batch.baseline.components.size() ||
        batch.baseline.identity == trial.donorIdentity ||
        batch.baseline.entityTemplate != trial.donorTemplate ||
        !std::ranges::any_of(batch.changes, [&](const auto& change) {
            return change.occurrence == resource->occurrence &&
                   change.desired == ComponentValue{std::uint64_t{0}};
        })) {
        return result;
    }

    const auto& descriptor = batch.baseline.components[resource->occurrence].descriptor;
    const auto& donor = trial.donorDescriptor;
    if (!descriptor.mesh || !donor.mesh || descriptor.type != donor.type ||
        descriptor.placement != donor.placement || descriptor.skinning != donor.skinning ||
        descriptor.mesh->appearance != donor.mesh->appearance ||
        descriptor.mesh->chunkMask != donor.mesh->chunkMask || descriptor.mesh->chunkMask == 0 ||
        descriptor.enabled != donor.enabled) {
        return result;
    }

    result.weapon = batch.baseline.identity.weapon;
    result.desired = trial.donor->path;
    trial.batch.emplace(std::move(batch));
    const auto& retained = trial.batch.value();
    result.adapter = ApplyComponentBatch(retained, relevance, &trial.lifetime);
    ReadTrialEvidence(retained, session, result);
    if (result.adapter.value().attempted == 0) {
        trial.batch.reset();
        result.status = AdapterFailure(result.adapter.value().status);
        return result;
    }

    result.status = result.adapter.value().status == WriteStatus::Pending
                        ? Status::ApplySubmitted
                        : AdapterFailure(result.adapter.value().status);
    return result;
}

} // namespace IronFixer
