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

struct SkinnedInspectionAccess {
    RED4ext::Handle<RED4ext::ent::IComponent> handle;
    const RED4ext::ent::SkinnedMeshComponent* component;
};

// Read-only inspection does not inherit mutation admission (enabled, stamped, exact concrete
// class). A checked SDK base of a derived component or an unstamped assembly mesh can still
// expose animation parameters, which matters when investigating conditional native geometry.
std::optional<SkinnedInspectionAccess> ReadSkinnedInspection(Detail::NativeLiveAssembly& live,
                                                             std::size_t index)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti || index >= live.snapshot.components.size()) {
        return {};
    }

    auto* entity =
        Detail::CheckedEntity(live.item, Detail::CheckedClass<RED4ext::ent::Entity>(*rtti));
    const auto* type = Detail::CheckedClass<RED4ext::ent::SkinnedMeshComponent>(*rtti);
    const auto& occurrence = live.snapshot.components[index];
    if (!entity || !type || entity->status != RED4ext::EntityStatus::Attached ||
        entity->entityID != live.snapshot.identity.weapon || index >= entity->components.Size() ||
        occurrence.ordinal != index || occurrence.ownership != ComponentOwnership::Assembly ||
        !occurrence.descriptor.mesh) {
        return {};
    }

    auto handle = entity->components[static_cast<std::uint32_t>(index)];
    auto* component = handle.GetPtr();
    const auto* concreteType = component ? component->GetType() : nullptr;
    if (!concreteType || !concreteType->IsA(type) ||
        concreteType->GetSize() < sizeof(RED4ext::ent::SkinnedMeshComponent) ||
        component->owner != entity) {
        return {};
    }

    const Detail::ComponentDescriptorReader reader(*rtti);
    ComponentDescriptor descriptor;
    if (!reader.IsValid() ||
        !reader.Read(*component, descriptor, Detail::ComponentOwnerPolicy::ObserveLive) ||
        descriptor != occurrence.descriptor) {
        return {};
    }

    return SkinnedInspectionAccess{
        std::move(handle), static_cast<const RED4ext::ent::SkinnedMeshComponent*>(component)};
}

void ReadComponentEvidence(Detail::NativeLiveAssembly& live, const LiveAssemblySnapshot& baseline,
                           std::size_t index, MeshTrialResult& result)
{
    if (index >= live.snapshot.components.size()) {
        return;
    }

    const auto& original = baseline.components[index];
    const auto& observed = live.snapshot.components[index];
    if (observed.id.unk00 != original.id.unk00 ||
        observed.descriptor.name != original.descriptor.name ||
        observed.descriptor.type != original.descriptor.type || !original.descriptor.mesh ||
        !observed.descriptor.mesh) {
        return;
    }

    const auto& old = *original.descriptor.mesh;
    const auto& now = *observed.descriptor.mesh;
    MeshTrialComponentEvidence evidence{index,
                                        observed.descriptor.name,
                                        observed.descriptor.appearancePath,
                                        old.mesh,
                                        now.mesh,
                                        {},
                                        old.appearance,
                                        now.appearance,
                                        {},
                                        old.chunkMask,
                                        now.chunkMask,
                                        original.descriptor.enabled,
                                        observed.descriptor.enabled,
                                        observed.descriptor.type,
                                        observed.descriptor.appearanceName};
    if (observed.descriptor.placement && observed.descriptor.placement->parent) {
        evidence.parentBinding = observed.descriptor.placement->parent->name;
    }

    if (observed.descriptor.skinning) {
        evidence.skinBinding = observed.descriptor.skinning->name;
    }

    const auto access = ReadSkinnedInspection(live, index);
    if (access) {
        evidence.visibilityAnimationParam = access->component->visibilityAnimationParam;
        evidence.renderingPlaneAnimationParam = access->component->renderingPlaneAnimationParam;
        if (access->component->meshHandle) {
            evidence.effectiveResource = access->component->meshHandle->path;
        }
        if (access->component->appearanceHandle) {
            evidence.effectiveAppearance = access->component->appearanceHandle->name;
        }
    }

    result.components.push_back(evidence);
}

void ReadTrialEvidence(const ComponentBatch& batch, const LifecycleToken& session,
                       MeshTrialResult& result)
{
    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live || live->snapshot.identity != batch.baseline.identity) {
        return;
    }

    for (const auto& change : batch.changes) {
        if (std::ranges::none_of(result.components, [&](const auto& evidence) {
                return evidence.occurrence == change.occurrence;
            })) {
            ReadComponentEvidence(*live, batch.baseline, change.occurrence, result);
        }
    }

    const auto resource = std::ranges::find_if(batch.changes, [](const auto& change) {
        return std::holds_alternative<RED4ext::ResourcePath>(change.desired);
    });
    if (resource != batch.changes.end()) {
        const auto evidence = std::ranges::find(result.components, resource->occurrence,
                                                &MeshTrialComponentEvidence::occurrence);
        if (evidence != result.components.end()) {
            result.original = evidence->originalResource;
            result.originalMask = evidence->originalMask;
            result.observedMask = evidence->observedMask;
            result.observedResource = evidence->observedResource;
            result.effectiveResource = evidence->effectiveResource;
        }
    }
}

// A bounded copy of named resource metadata; no render blob decoding or resource requests.
// Exceeding the diagnostic budget is explicit, rather than reporting missing names as absent.
constexpr std::size_t maxInspectionNames = 4096;
constexpr std::size_t maxInspectionAppearances = 128;

bool CopyInspectionNames(const RED4ext::DynArray<RED4ext::CName>& names,
                         std::vector<RED4ext::CName>& destination, std::size_t& remaining)
{
    if (names.Size() > remaining) {
        return false;
    }

    remaining -= names.Size();
    destination.reserve(names.Size());
    for (const auto name : names) {
        destination.push_back(name);
    }

    return true;
}

std::optional<MeshComponentInspection>
InspectMesh(RED4ext::ent::EntityID weapon, RED4ext::ResourcePath entityTemplate,
            std::size_t occurrence, const ComponentDescriptor& descriptor,
            const RED4ext::CMesh& mesh, RED4ext::CName effectiveAppearance,
            RED4ext::CName visibility, RED4ext::CName renderingPlane)
{
    MeshComponentInspection inspection{weapon,    entityTemplate,      occurrence, descriptor,
                                       mesh.path, effectiveAppearance, visibility, renderingPlane};
    std::size_t remaining = maxInspectionNames;
    if (mesh.appearances.Size() > maxInspectionAppearances ||
        !CopyInspectionNames(mesh.boneNames, inspection.bones, remaining) ||
        !CopyInspectionNames(mesh.floatTrackNames, inspection.floatTracks, remaining) ||
        mesh.materialEntries.Size() > remaining) {
        return {};
    }

    inspection.boneRigMatrixCount = mesh.boneRigMatrices.Size();
    remaining -= mesh.materialEntries.Size();
    inspection.materialNames.reserve(mesh.materialEntries.Size());
    for (const auto& entry : mesh.materialEntries) {
        inspection.materialNames.push_back(entry.name);
    }

    inspection.appearances.reserve(mesh.appearances.Size());
    for (const auto& entry : mesh.appearances) {
        if (!entry) {
            ++inspection.nullAppearances;
            continue;
        }

        MeshAppearanceInspection appearance{entry->name, {}, {}};
        if (!CopyInspectionNames(entry->chunkMaterials, appearance.chunkMaterials, remaining) ||
            !CopyInspectionNames(entry->tags, appearance.tags, remaining)) {
            return {};
        }

        inspection.appearances.push_back(std::move(appearance));
    }

    return inspection;
}

struct TrialDonor {
    ComponentDescriptor descriptor;
    RED4ext::Handle<RED4ext::CMesh> mesh;
    RED4ext::CName targetName;
    std::size_t occurrence;
    RED4ext::CName visibilityAnimationParam;
    RED4ext::CName renderingPlaneAnimationParam;
};

} // namespace

// [Temporary] Two immutable batches isolate the compatibility experiment. The resource
// baseline differs from the original solely by the explicitly selected shared appearance.
struct CompatibleMeshBridge {
    ComponentBatch material;
    ComponentBatch resource;
    AssemblyLifetime materialLifetime;
    AssemblyLifetime resourceLifetime;
    Detail::ScriptWeakHandle item;
    RED4ext::WeakHandle<RED4ext::ent::IComponent> component;
    RED4ext::Handle<RED4ext::CMesh> originalMesh;
    MeshBridgeStage stage = MeshBridgeStage::AwaitSharedAppearance;
    bool restoringResource = false;
};

// [Temporary] An immutable original snapshot and exact native witnesses, deliberately
// separate from the strict resource adapter's completion contract.
struct FallbackMeshTrial {
    LiveAssemblySnapshot baseline;
    std::size_t occurrence;
    RED4ext::ResourcePath desired;
    Detail::ScriptWeakHandle item;
    RED4ext::WeakHandle<RED4ext::ent::IComponent> component;
    RED4ext::Handle<RED4ext::CMesh> originalMesh;
    RED4ext::Handle<RED4ext::mesh::MeshAppearance> originalAppearance;
    RED4ext::CName visibility;
    RED4ext::CName renderingPlane;
    MeshFallbackStage stage = MeshFallbackStage::AwaitDonor;
};

struct MeshResourceTrial::Backing {
    LifecycleToken session;
    LiveAssemblyIdentity donorIdentity;
    RED4ext::ResourcePath donorTemplate;
    std::vector<TrialDonor> donors;
    std::optional<ComponentBatch> batch;
    std::optional<CompatibleMeshBridge> bridge;
    std::unique_ptr<FallbackMeshTrial> fallback;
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
    return backing &&
           (backing->batch.has_value() || backing->bridge.has_value() || backing->fallback);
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

    if (action == MeshTrialAction::Map) {
        if (backing && !Outstanding() && !name.IsNone()) {
            backing->donors.back().targetName = name;
            result.status = Status::DonorTargetMapped;
        }
        return result;
    }

    if (action == MeshTrialAction::List) {
        auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
        if (auto* live = std::get_if<Detail::NativeLiveAssembly>(&read)) {
            result.weapon = live->snapshot.identity.weapon;
            for (std::size_t index = 0; index < live->snapshot.components.size(); ++index) {
                ReadComponentEvidence(*live, live->snapshot, index, result);
            }
            result.status = Status::ComponentsListed;
        } else {
            result.status = Status::AssemblyUnavailable;
        }
        return result;
    }

    if (action == MeshTrialAction::Compare) {
        if (!backing || Outstanding()) {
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
        const auto access = index ? ReadSkinnedInspection(*live, *index) : std::nullopt;
        if (!index || !access) {
            result.status = Status::ComponentUnavailable;
            return result;
        }

        const auto& target = live->snapshot.components[*index].descriptor;
        const auto& donor = backing->donors.back();
        if (!target.mesh || !donor.descriptor.mesh ||
            !Detail::EffectiveMeshMatches(*access->component, target.mesh->mesh,
                                          target.mesh->appearance)) {
            result.status = Status::EffectiveResourceNotObserved;
            return result;
        }

        // The donor component is no longer needed: capture retained only its mesh and
        // scalar component state. Neither binding equality nor appearance equality gates
        // this observation; the mutation adapter is intentionally not called here.
        auto donorInspection =
            InspectMesh(backing->donorIdentity.weapon, backing->donorTemplate, donor.occurrence,
                        donor.descriptor, *donor.mesh, donor.descriptor.mesh->appearance,
                        donor.visibilityAnimationParam, donor.renderingPlaneAnimationParam);
        auto targetInspection = InspectMesh(
            live->snapshot.identity.weapon, live->snapshot.entityTemplate, *index, target,
            *access->component->meshHandle, access->component->appearanceHandle->name,
            access->component->visibilityAnimationParam,
            access->component->renderingPlaneAnimationParam);
        if (!donorInspection || !targetInspection) {
            result.status = Status::InspectionLimitExceeded;
            return result;
        }

        result.original = target.mesh->mesh;
        result.desired = donor.mesh->path;
        result.comparison.emplace(
            MeshCompatibilityEvidence{std::move(*donorInspection), std::move(*targetInspection),
                                      backing->donorIdentity == live->snapshot.identity});
        result.status = Status::ComparisonObserved;
        return result;
    }

    if (action == MeshTrialAction::Capture || action == MeshTrialAction::CaptureMore) {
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

        if (action == MeshTrialAction::CaptureMore) {
            if (!backing || backing->donorIdentity != live->snapshot.identity ||
                backing->donorTemplate != live->snapshot.entityTemplate ||
                std::ranges::any_of(backing->donors, [&](const auto& donor) {
                    return donor.descriptor.name == name;
                })) {
                result.status = Status::IncompatibleDonor;
                return result;
            }
        } else {
            auto captured = std::make_unique<Backing>();
            captured->session = session;
            captured->donorIdentity = live->snapshot.identity;
            captured->donorTemplate = live->snapshot.entityTemplate;
            backing = std::move(captured);
        }

        backing->donors.push_back({descriptor, access->component->meshHandle, name, *index,
                                   access->component->visibilityAnimationParam,
                                   access->component->renderingPlaneAnimationParam});
        result.desired = backing->donors.back().mesh->path;
        result.status = Status::DonorCaptured;
        return result;
    }

    if (action == MeshTrialAction::ApplyCompatible) {
        return BeginCompatible(name, session);
    }

    if (action == MeshTrialAction::ApplyFallback) {
        return BeginFallback(name, session);
    }

    if (backing && backing->fallback) {
        return ContinueFallback(action, session);
    }

    if (backing && backing->bridge) {
        return ContinueCompatible(action, session);
    }

    if (!Outstanding() || action == MeshTrialAction::Apply) {
        return result;
    }

    auto& trial = *backing;
    const auto& batch = trial.batch.value();
    result.weapon = batch.baseline.identity.weapon;
    result.desired = trial.donors.front().mesh->path;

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

namespace {

bool HasUniqueAppearance(const RED4ext::CMesh& mesh, RED4ext::CName name)
{
    return !name.IsNone() && std::ranges::count_if(mesh.appearances, [&](const auto& entry) {
                                 return entry && entry->name == name;
                             }) == 1;
}

// Exact weak witnesses span both adapter batches, including the gap after material refresh.
bool MatchesBridge(const CompatibleMeshBridge& bridge, Detail::NativeLiveAssembly& live)
{
    const auto item = bridge.item.Lock();
    const auto component = bridge.component.Lock();
    const auto& original = bridge.material.baseline;
    const auto access =
        Detail::ReadSkinnedComponent(live, bridge.material.changes.front().occurrence);
    return item && component && access && item.GetPtr() == live.item.GetPtr() &&
           component.GetPtr() == access->handle.GetPtr() &&
           live.snapshot.identity == original.identity &&
           live.snapshot.entityTemplate == original.entityTemplate &&
           live.snapshot.entityAppearance == original.entityAppearance &&
           std::ranges::equal(original.components, live.snapshot.components,
                              [](const auto& a, const auto& b) {
                                  return a.ordinal == b.ordinal && a.id.unk00 == b.id.unk00 &&
                                         a.ownership == b.ownership;
                              });
}

void ReadBridgeEvidence(const CompatibleMeshBridge& bridge, const LifecycleToken& session,
                        MeshTrialResult& result)
{
    result.bridgeStage = bridge.stage;
    const auto index = bridge.material.changes.front().occurrence;
    result.weapon = bridge.material.baseline.identity.weapon;
    result.original = bridge.originalMesh->path;
    result.desired = std::get<RED4ext::ResourcePath>(bridge.resource.changes.front().desired);
    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live || !MatchesBridge(bridge, *live)) {
        return;
    }

    ReadComponentEvidence(*live, bridge.material.baseline, index, result);
    if (!result.components.empty()) {
        const auto& evidence = result.components.front();
        result.originalMask = evidence.originalMask;
        result.observedMask = evidence.observedMask;
        result.observedResource = evidence.observedResource;
        result.effectiveResource = evidence.effectiveResource;
    }
}

} // namespace

MeshTrialResult MeshResourceTrial::BeginCompatible(RED4ext::CName name,
                                                   const LifecycleToken& session)
{
    MeshTrialResult result{Status::InvalidPhase};
    if (!backing || Outstanding() || backing->donors.size() != 1) {
        return result;
    }

    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live) {
        result.status = Status::AssemblyUnavailable;
        return result;
    }

    auto& trial = *backing;
    const auto& donor = trial.donors.front();
    result.weapon = live->snapshot.identity.weapon;
    result.desired = donor.mesh->path;
    if (trial.donorIdentity == live->snapshot.identity ||
        trial.donorTemplate != live->snapshot.entityTemplate) {
        result.status = Status::IncompatibleDonor;
        return result;
    }

    const auto index = FindUnique(live->snapshot, name);
    const auto access = index ? Detail::ReadSkinnedComponent(*live, *index) : std::nullopt;
    if (!index || !access) {
        result.status = Status::ComponentUnavailable;
        return result;
    }

    const auto& target = live->snapshot.components[*index].descriptor;
    if (!target.mesh || !donor.descriptor.mesh || target.type != donor.descriptor.type ||
        target.mesh->mesh == donor.mesh->path) {
        result.status = Status::IncompatibleDonor;
        return result;
    }

    result.original = target.mesh->mesh;
    const auto& component = *access->component;
    const auto shared = donor.descriptor.mesh->appearance;
    if (!Detail::EffectiveMeshMatches(component, target.mesh->mesh, target.mesh->appearance) ||
        target.mesh->appearance == shared || target.mesh->chunkMask == 0 ||
        !HasUniqueAppearance(*donor.mesh, shared) ||
        !HasUniqueAppearance(*component.meshHandle, shared) ||
        !HasUniqueAppearance(*component.meshHandle, target.mesh->appearance)) {
        result.status = Status::AppearanceMismatch;
        return result;
    }

    // Only the donor resource and selected shared appearance are projected. Target placement,
    // skinning, visibility, mask and provenance remain untouched; no donor binding equivalence
    // is required. Check the resource invocation before making even the material change.
    if (!Detail::FindMeshChangeMethod(*access->component)) {
        result.status = Status::SignatureMismatch;
        return result;
    }

    ComponentBatch material{live->snapshot, {{*index, shared}}};
    ComponentBatch resource{live->snapshot, {{*index, donor.mesh->path}}};
    auto& projected = resource.baseline.components[*index].descriptor;
    if (!projected.mesh) {
        result.status = Status::PlanRejected;
        return result;
    }

    projected.mesh->appearance = shared;
    trial.bridge.emplace(
        CompatibleMeshBridge{std::move(material),
                             std::move(resource),
                             {},
                             {},
                             Detail::ScriptWeakHandle(live->item),
                             RED4ext::WeakHandle<RED4ext::ent::IComponent>(access->handle),
                             component.meshHandle});
    auto& bridge = trial.bridge.value();
    result.adapter = ApplyComponentBatch(bridge.material, session, &bridge.materialLifetime);
    ReadBridgeEvidence(bridge, session, result);
    if (result.adapter->attempted == 0) {
        trial.bridge.reset();
        result.status = AdapterFailure(result.adapter->status);
        return result;
    }

    // A material refresh returning success is not effective appearance verification.
    result.status = result.adapter->status == WriteStatus::Verified
                        ? Status::SharedAppearanceSubmitted
                        : AdapterFailure(result.adapter->status);
    return result;
}

MeshTrialResult MeshResourceTrial::ContinueCompatible(MeshTrialAction action,
                                                      const LifecycleToken& session)
{
    using Stage = MeshBridgeStage;
    MeshTrialResult result{Status::InvalidPhase};
    if (!backing) {
        return result;
    }

    auto& pending = backing->bridge;
    if (!pending) {
        return result;
    }

    auto& bridge = *pending;
    result.bridgeStage = bridge.stage;
    result.weapon = bridge.material.baseline.identity.weapon;
    result.original = bridge.originalMesh->path;
    result.desired = std::get<RED4ext::ResourcePath>(bridge.resource.changes.front().desired);
    if (action != MeshTrialAction::Advance && action != MeshTrialAction::Verify &&
        action != MeshTrialAction::Restore) {
        return result;
    }

    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live) {
        result.status = Status::AssemblyUnavailable;
        return result;
    }

    if (!MatchesBridge(bridge, *live)) {
        result.status = Status::ObservationChanged;
        return result;
    }

    const auto index = bridge.material.changes.front().occurrence;
    const auto access = Detail::ReadSkinnedComponent(*live, index);
    if (!access) {
        result.status = Status::ObservationChanged;
        return result;
    }

    const auto& original = bridge.material.baseline.components[index].descriptor;
    if (!original.mesh) {
        return result;
    }

    const auto effectiveOriginal = [&](RED4ext::CName appearance) {
        return Detail::EffectiveMeshMatches(*access->component, bridge.originalMesh->path,
                                            appearance) &&
               access->component->meshHandle.GetPtr() == bridge.originalMesh.GetPtr();
    };
    const auto shared = std::get<RED4ext::CName>(bridge.material.changes.front().desired);
    bool release = false;

    const auto restoreMaterial = [&] {
        // Never replay the original material submission if the engine return is uncertain.
        bridge.stage = Stage::AwaitOriginalAppearance;
        result.adapter = RestoreComponentBatch(bridge.material, session, &bridge.materialLifetime);
        result.status = result.adapter->status == WriteStatus::Verified
                            ? Status::OriginalAppearanceSubmitted
                            : AdapterFailure(result.adapter->status);
        if (result.adapter->attempted == 0 && result.adapter->status != WriteStatus::Verified) {
            bridge.stage =
                bridge.restoringResource ? Stage::OriginalResource : Stage::AwaitSharedAppearance;
        }
    };

    switch (bridge.stage) {
    case Stage::AwaitSharedAppearance:
        result.adapter =
            VerifyComponentBatch(bridge.material, false, session, &bridge.materialLifetime);
        if (result.adapter->status != WriteStatus::Verified || !effectiveOriginal(shared)) {
            result.status = result.adapter->status == WriteStatus::Verified
                                ? Status::Pending
                                : AdapterFailure(result.adapter->status);
            break;
        }

        if (action == MeshTrialAction::Verify) {
            result.status = Status::SharedAppearanceSubmitted;
        } else if (action == MeshTrialAction::Restore) {
            restoreMaterial();
        } else {
            // The immutable resource baseline has the shared appearance, not the original
            // military appearance. The resource adapter can now verify every intermediate state.
            result.adapter =
                ApplyComponentBatch(bridge.resource, session, &bridge.resourceLifetime);
            if (result.adapter->attempted != 0) {
                bridge.stage = Stage::Resource;
            } else {
                bridge.resourceLifetime = AssemblyLifetime{};
            }

            result.status = result.adapter->status == WriteStatus::Pending
                                ? Status::ApplySubmitted
                                : AdapterFailure(result.adapter->status);
        }
        break;

    case Stage::Resource:
        if (action == MeshTrialAction::Restore) {
            result.adapter =
                RestoreComponentBatch(bridge.resource, session, &bridge.resourceLifetime);
        } else if (action == MeshTrialAction::Advance) {
            result.adapter =
                AdvanceComponentBatch(bridge.resource, session, bridge.resourceLifetime);
        } else {
            result.adapter = VerifyComponentBatch(bridge.resource, bridge.restoringResource,
                                                  session, &bridge.resourceLifetime);
        }

        if (result.adapter->phase == Phase::AwaitRestoreResource ||
            result.adapter->phase == Phase::Restored) {
            bridge.restoringResource = true;
        }

        if (result.adapter->status == WriteStatus::Verified) {
            if (bridge.restoringResource) {
                bridge.stage = Stage::OriginalResource;
                result.status = Status::OriginalResourceObserved;
            } else {
                result.status = Status::AppliedObserved;
            }
        } else if (result.adapter->status == WriteStatus::Pending &&
                   action == MeshTrialAction::Restore && result.adapter->attempted != 0) {
            result.status = Status::RestoreSubmitted;
        } else {
            result.status = AdapterFailure(result.adapter->status);
        }
        break;

    case Stage::OriginalResource:
        result.adapter =
            VerifyComponentBatch(bridge.resource, true, session, &bridge.resourceLifetime);
        if (result.adapter->status != WriteStatus::Verified || !effectiveOriginal(shared)) {
            result.status = Status::EffectiveResourceNotObserved;
        } else if (action == MeshTrialAction::Verify) {
            result.status = Status::OriginalResourceObserved;
        } else {
            restoreMaterial();
        }
        break;

    case Stage::AwaitOriginalAppearance:
        result.adapter =
            VerifyComponentBatch(bridge.material, true, session, &bridge.materialLifetime);
        if (result.adapter->status != WriteStatus::Verified ||
            !effectiveOriginal(original.mesh->appearance)) {
            result.status = result.adapter->status == WriteStatus::Verified
                                ? Status::Pending
                                : AdapterFailure(result.adapter->status);
        } else if (action == MeshTrialAction::Verify) {
            result.status = Status::RestoredObserved;
            release = true;
        } else {
            result.status = Status::RestoredAwaitingFinalCheck;
        }
        break;
    }

    ReadBridgeEvidence(bridge, session, result);
    if (release) {
        Close(true);
    }

    return result;
}

namespace {

// Only resource and declared mesh appearance may differ from the original occurrence.
// None of the observed fallback fields becomes a new baseline for restoration.
std::optional<Detail::SkinnedAccess> CheckFallback(FallbackMeshTrial& trial,
                                                   Detail::NativeLiveAssembly& live)
{
    const auto item = trial.item.Lock();
    const auto component = trial.component.Lock();
    const auto& original = trial.baseline;
    if (!item || !component || item.GetPtr() != live.item.GetPtr() ||
        live.snapshot.identity != original.identity ||
        live.snapshot.entityTemplate != original.entityTemplate ||
        live.snapshot.entityAppearance != original.entityAppearance ||
        live.snapshot.components.size() != original.components.size() ||
        trial.occurrence >= original.components.size()) {
        return {};
    }

    auto access = Detail::ReadSkinnedComponent(live, trial.occurrence);
    if (!access || component.GetPtr() != access->handle.GetPtr() ||
        access->component->visibilityAnimationParam != trial.visibility ||
        access->component->renderingPlaneAnimationParam != trial.renderingPlane) {
        return {};
    }

    for (std::size_t index = 0; index < original.components.size(); ++index) {
        const auto& old = original.components[index];
        const auto& observed = live.snapshot.components[index];
        if (old.ordinal != observed.ordinal || old.id.unk00 != observed.id.unk00 ||
            old.ownership != observed.ownership) {
            return {};
        }

        if (index != trial.occurrence) {
            if (old.descriptor != observed.descriptor) {
                return {};
            }
            continue;
        }

        auto expected = old.descriptor;
        if (!expected.mesh || !observed.descriptor.mesh ||
            (observed.descriptor.mesh->mesh != trial.originalMesh->path &&
             observed.descriptor.mesh->mesh != trial.desired)) {
            return {};
        }

        expected.mesh->mesh = observed.descriptor.mesh->mesh;
        expected.mesh->appearance = observed.descriptor.mesh->appearance;
        if (expected != observed.descriptor) {
            return {};
        }
    }

    return access;
}

// Same proven LoadAppearance(true) positional call as the material adapter. Used only if
// restoration needs to reload the original appearance, including a same-name stale handle.
RED4ext::CBaseFunction* CheckedFallbackLoad(RED4ext::ent::SkinnedMeshComponent& component)
{
    const auto* type = component.GetType();
    auto* method = type ? type->GetFunction("LoadAppearance") : nullptr;
    auto* rtti = RED4ext::CRTTISystem::Get();
    auto* boolean = rtti ? rtti->GetType("Bool") : nullptr;
    if (!method || method->flags.isStatic || !Detail::ReflectedBool(boolean) ||
        method->params.Size() == 0 || !method->returnType || method->returnType->type != boolean) {
        return nullptr;
    }

    for (unsigned index = 0; index < method->params.Size(); ++index) {
        const auto* parameter = method->params[index];
        if (!parameter || !parameter->type || parameter->flags.isOut ||
            (index == 0 ? parameter->type != boolean : !parameter->flags.isOptional)) {
            return nullptr;
        }
    }

    return method;
}

bool HasCatalogueHandle(const RED4ext::ent::SkinnedMeshComponent& component)
{
    return component.meshHandle && component.appearanceHandle &&
           std::ranges::any_of(component.meshHandle->appearances, [&](const auto& entry) {
               return entry && entry.GetPtr() == component.appearanceHandle.GetPtr();
           });
}

bool ReadFallbackEvidence(FallbackMeshTrial& trial, const LifecycleToken& session,
                          MeshTrialResult& result)
{
    auto& fallback = result.fallback ? *result.fallback
                                     : result.fallback.emplace(MeshFallbackEvidence{trial.stage});
    fallback.stage = trial.stage;
    result.weapon = trial.baseline.identity.weapon;
    result.original = trial.originalMesh->path;
    result.desired = trial.desired;
    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live) {
        return false;
    }

    const auto access = CheckFallback(trial, *live);
    if (!access) {
        return false;
    }

    ReadComponentEvidence(*live, trial.baseline, trial.occurrence, result);
    if (result.components.empty()) {
        return false;
    }

    const auto& evidence = result.components.front();
    result.originalMask = evidence.originalMask;
    result.observedMask = evidence.observedMask;
    result.observedResource = evidence.observedResource;
    result.effectiveResource = evidence.effectiveResource;
    const auto& component = *access->component;
    fallback.meshPresent = static_cast<bool>(component.meshHandle);
    fallback.appearancePresent = static_cast<bool>(component.appearanceHandle);
    fallback.originalAppearanceHandle =
        component.appearanceHandle &&
        component.appearanceHandle.GetPtr() == trial.originalAppearance.GetPtr();
    if (component.meshHandle) {
        fallback.declaredInEffectiveCatalogue =
            HasUniqueAppearance(*component.meshHandle, component.meshAppearance);
        if (component.appearanceHandle) {
            fallback.effectiveInCatalogue =
                HasUniqueAppearance(*component.meshHandle, component.appearanceHandle->name);
            fallback.effectiveCatalogueHandle = HasCatalogueHandle(component);
        }
    }
    return component.meshHandle.GetPtr() == trial.originalMesh.GetPtr() &&
           evidence.observedResource == result.original &&
           evidence.effectiveResource == result.original &&
           evidence.originalAppearance == evidence.observedAppearance &&
           evidence.originalAppearance == evidence.effectiveAppearance &&
           (fallback.effectiveCatalogueHandle || fallback.originalAppearanceHandle);
}

} // namespace

MeshTrialResult MeshResourceTrial::BeginFallback(RED4ext::CName name, const LifecycleToken& session)
{
    using Stage = MeshFallbackStage;
    MeshTrialResult result{Status::InvalidPhase};
    result.fallback.emplace(MeshFallbackEvidence{Stage::AwaitDonor});
    if (!backing || Outstanding() || backing->donors.size() != 1) {
        return result;
    }

    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live) {
        result.status = Status::AssemblyUnavailable;
        return result;
    }

    auto& backingState = *backing;
    const auto& donor = backingState.donors.front();
    result.weapon = live->snapshot.identity.weapon;
    result.desired = donor.mesh->path;
    if (backingState.donorIdentity == live->snapshot.identity ||
        backingState.donorTemplate != live->snapshot.entityTemplate) {
        result.status = Status::IncompatibleDonor;
        return result;
    }

    const auto index = FindUnique(live->snapshot, name);
    const auto access = index ? Detail::ReadSkinnedComponent(*live, *index) : std::nullopt;
    if (!index || !access) {
        result.status = Status::ComponentUnavailable;
        return result;
    }

    const auto& target = live->snapshot.components[*index].descriptor;
    if (!target.mesh || !donor.descriptor.mesh || target.type != donor.descriptor.type ||
        target.mesh->mesh == donor.mesh->path) {
        result.status = Status::IncompatibleDonor;
        return result;
    }

    auto& component = *access->component;
    result.original = target.mesh->mesh;
    const auto originalAppearance = target.mesh->appearance;
    // The test specifically requires an unsupported original appearance on the donor.
    if (!Detail::EffectiveMeshMatches(component, target.mesh->mesh, target.mesh->appearance) ||
        target.mesh->chunkMask == 0 ||
        !HasUniqueAppearance(*component.meshHandle, originalAppearance) ||
        !HasUniqueAppearance(*donor.mesh, donor.descriptor.mesh->appearance) ||
        !HasUniqueAppearance(*component.meshHandle, donor.descriptor.mesh->appearance) ||
        std::ranges::any_of(donor.mesh->appearances, [&](const auto& entry) {
            return entry && entry->name == originalAppearance;
        })) {
        result.status = Status::AppearanceMismatch;
        return result;
    }

    const auto method = Detail::FindMeshChangeMethod(component);
    if (!method || !CheckedFallbackLoad(component)) {
        result.status = Status::SignatureMismatch;
        return result;
    }

    // Retain original resources before submitting. No appearance field/refresh is touched.
    backingState.fallback = std::make_unique<FallbackMeshTrial>(FallbackMeshTrial{
        live->snapshot, *index, donor.mesh->path, Detail::ScriptWeakHandle(live->item),
        RED4ext::WeakHandle<RED4ext::ent::IComponent>(access->handle), component.meshHandle,
        component.appearanceHandle, component.visibilityAnimationParam,
        component.renderingPlaneAnimationParam});
    auto& trial = *backingState.fallback;
    if (session.stop_requested()) {
        backingState.fallback.reset();
        result.status = Status::Cancelled;
        return result;
    }

    const bool accepted = Detail::SubmitMeshChange(component, *method, trial.desired);
    result.fallback->submissionAccepted = accepted;
    result.status = accepted ? Status::ApplySubmitted : Status::InvocationUnconfirmed;
    ReadFallbackEvidence(trial, session, result);
    return result;
}

MeshTrialResult MeshResourceTrial::ContinueFallback(MeshTrialAction action,
                                                    const LifecycleToken& session)
{
    using Stage = MeshFallbackStage;
    MeshTrialResult result{Status::InvalidPhase};
    if (!backing || !backing->fallback) {
        return result;
    }

    auto& trial = *backing->fallback;
    result.fallback.emplace(MeshFallbackEvidence{trial.stage});
    result.weapon = trial.baseline.identity.weapon;
    result.original = trial.originalMesh->path;
    result.desired = trial.desired;
    if (action != MeshTrialAction::Advance && action != MeshTrialAction::Verify &&
        action != MeshTrialAction::Restore) {
        return result;
    }

    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live) {
        result.status = Status::AssemblyUnavailable;
        return result;
    }

    const auto access = CheckFallback(trial, *live);
    if (!access) {
        result.status = Status::ObservationChanged;
        return result;
    }

    auto& component = *access->component;
    const auto& original = trial.baseline.components[trial.occurrence].descriptor;
    if (!original.mesh) {
        return result;
    }

    const bool donorEffective = component.mesh.path == trial.desired && component.meshHandle &&
                                component.meshHandle->path == trial.desired;
    const bool originalResource = component.mesh.path == trial.originalMesh->path &&
                                  component.meshHandle.GetPtr() == trial.originalMesh.GetPtr();
    const bool originalComplete =
        originalResource && component.meshAppearance == original.mesh->appearance &&
        component.appearanceHandle &&
        component.appearanceHandle->name == original.mesh->appearance &&
        (HasCatalogueHandle(component) ||
         component.appearanceHandle.GetPtr() == trial.originalAppearance.GetPtr());
    bool release = false;

    switch (trial.stage) {
    case Stage::AwaitDonor:
    case Stage::DonorObserved:
        if (!donorEffective) {
            result.status = Status::Pending;
            break;
        }

        if (action != MeshTrialAction::Restore) {
            // Effective mesh observed, even if appearance is missing, stale or substituted.
            trial.stage = Stage::DonorObserved;
            result.status = Status::FallbackObserved;
            break;
        }

        if (trial.stage != Stage::DonorObserved) {
            result.status = Status::Pending;
            break;
        }

        if (const auto method = Detail::FindMeshChangeMethod(component);
            method && !session.stop_requested()) {
            trial.stage = Stage::AwaitOriginalResource;
            const bool accepted =
                Detail::SubmitMeshChange(component, *method, trial.originalMesh->path);
            result.fallback->submissionAccepted = accepted;
            result.status = accepted ? Status::RestoreSubmitted : Status::InvocationUnconfirmed;
        } else {
            result.status =
                session.stop_requested() ? Status::Cancelled : Status::SignatureMismatch;
        }
        break;

    case Stage::AwaitOriginalResource:
    case Stage::AwaitOriginalAppearance:
        if (!originalResource) {
            result.status = Status::Pending;
            break;
        }

        if (originalComplete) {
            if (action == MeshTrialAction::Verify) {
                result.status = Status::RestoredObserved;
                release = true;
            } else {
                result.status = Status::RestoredAwaitingFinalCheck;
            }
            break;
        }

        if (trial.stage == Stage::AwaitOriginalAppearance) {
            // An attempted recovery is never replayed, even if the return was uncertain.
            result.status = Status::Pending;
            break;
        }

        result.status = Status::FallbackRecoveryRequired;
        if (action == MeshTrialAction::Advance) {
            auto* method = CheckedFallbackLoad(component);
            if (!method || session.stop_requested() ||
                !HasUniqueAppearance(*trial.originalMesh, original.mesh->appearance)) {
                result.status =
                    session.stop_requested() ? Status::Cancelled : Status::SignatureMismatch;
                break;
            }

            // Same SDK field and typed invocation used by the proven material adapter.
            // No fallback appearance is written; only the captured original is reasserted.
            trial.stage = Stage::AwaitOriginalAppearance;
            bool force = true;
            bool returned = false;
            RED4ext::StackArgs_t args{{method->params[0]->type, &force}};
            component.meshAppearance = original.mesh->appearance;
            const bool accepted =
                RED4ext::ExecuteFunction(&component, method, &returned, args) && returned;
            result.fallback->submissionAccepted = accepted;
            result.status =
                accepted ? Status::OriginalAppearanceSubmitted : Status::InvocationUnconfirmed;
        }
        break;
    }

    const bool restored = ReadFallbackEvidence(trial, session, result);
    if (release && restored) {
        Close(true);
    } else if (release) {
        result.status = Status::ObservationChanged;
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
    result.desired = trial.donors.front().mesh->path;
    if (trial.donorIdentity == live->snapshot.identity ||
        trial.donorTemplate != live->snapshot.entityTemplate) {
        result.status = Status::IncompatibleDonor;
        return result;
    }

    // Explicit donor projection retains the target name, placement, skinning and provenance.
    // Diagnostic companions use actual loaded mesh appearance names, not guessed CNames.
    std::vector<std::pair<std::size_t, ComponentDescriptor>> projections;
    for (std::size_t ordinal = 0; ordinal < trial.donors.size(); ++ordinal) {
        const auto& donor = trial.donors[ordinal];
        const auto targetName = ordinal == 0 && !name.IsNone() ? name : donor.targetName;
        const auto index = FindUnique(live->snapshot, targetName);
        const auto access = index ? Detail::ReadSkinnedComponent(*live, *index) : std::nullopt;
        if (!index || !access || std::ranges::any_of(projections, [&](const auto& entry) {
                return entry.first == *index;
            })) {
            result.status = Status::ComponentUnavailable;
            return result;
        }

        const auto& target = live->snapshot.components[*index].descriptor;
        if (!target.mesh || !donor.descriptor.mesh || target.type != donor.descriptor.type ||
            target.mesh->mesh == donor.mesh->path) {
            result.status = Status::IncompatibleDonor;
            return result;
        }

        if (target.placement != donor.descriptor.placement ||
            target.skinning != donor.descriptor.skinning) {
            result.status = Status::BindingMismatch;
            return result;
        }

        if (target.mesh->appearance != donor.descriptor.mesh->appearance ||
            target.mesh->chunkMask == 0 ||
            !Detail::EffectiveMeshMatches(*access->component, target.mesh->mesh,
                                          target.mesh->appearance)) {
            result.status = Status::AppearanceMismatch;
            return result;
        }

        auto copy = target;
        copy.mesh->mesh = donor.mesh->path;
        copy.mesh->chunkMask = 0;
        // If a captured donor declares another appearance, also exercise resource+appearance
        // on this exact occurrence. The adapter verifies its availability again after load.
        for (const auto& appearance : donor.mesh->appearances) {
            if (appearance && !appearance->name.IsNone() &&
                appearance->name != target.mesh->appearance) {
                copy.mesh->appearance = appearance->name;
                break;
            }
        }

        projections.emplace_back(*index, std::move(copy));
    }

    const auto eligible = [&](std::size_t index) {
        const auto& descriptor = live->snapshot.components[index].descriptor;
        return descriptor.mesh && descriptor.enabled && !descriptor.appearancePath.IsEmpty() &&
               !descriptor.appearanceName.IsNone() && FindUnique(live->snapshot, descriptor.name) &&
               std::ranges::none_of(projections,
                                    [&](const auto& entry) { return entry.first == index; });
    };

    // Exercise material and enabled changes even when the decal has only one appearance.
    // Prefer a distinct component for disabling so the alternative material remains visible.
    bool material = std::ranges::any_of(projections, [&](const auto& entry) {
        return entry.second.mesh->appearance !=
               live->snapshot.components[entry.first].descriptor.mesh->appearance;
    });
    for (std::size_t index = 0; !material && index < live->snapshot.components.size(); ++index) {
        if (!eligible(index)) {
            continue;
        }

        const auto access = Detail::ReadSkinnedComponent(*live, index);
        const auto& descriptor = live->snapshot.components[index].descriptor;
        if (!access || !Detail::EffectiveMeshMatches(*access->component, descriptor.mesh->mesh,
                                                     descriptor.mesh->appearance)) {
            continue;
        }

        for (const auto& appearance : access->component->meshHandle->appearances) {
            if (appearance && !appearance->name.IsNone() &&
                appearance->name != descriptor.mesh->appearance) {
                auto copy = descriptor;
                copy.mesh->appearance = appearance->name;
                projections.emplace_back(index, std::move(copy));
                material = true;
                break;
            }
        }
    }

    bool enabled = false;
    for (std::size_t index = 0; !enabled && index < live->snapshot.components.size(); ++index) {
        if (!eligible(index) || !Detail::ReadSkinnedComponent(*live, index)) {
            continue;
        }

        auto copy = live->snapshot.components[index].descriptor;
        copy.enabled = false;
        projections.emplace_back(index, std::move(copy));
        enabled = true;
    }

    if (!material || !enabled) {
        result.status = Status::ComponentUnavailable;
        return result;
    }

    std::vector<ObservedAppearanceGroup> groups;
    std::vector<AppearanceGroupTarget> targets;
    for (const auto& projection : projections) {
        const auto& descriptor = projection.second;
        const AppearanceDefinitionKey key{descriptor.appearancePath, descriptor.appearanceName};
        if (std::ranges::any_of(targets,
                                [&](const auto& target) { return target.current == key; })) {
            continue;
        }

        ObservedAppearanceGroup group{key.provider, key.definition, {}, {}};
        std::vector<ComponentDescriptor> components;
        for (std::size_t ordinal = 0; ordinal < live->snapshot.components.size(); ++ordinal) {
            const auto& current = live->snapshot.components[ordinal].descriptor;
            if (current.appearancePath != key.provider ||
                current.appearanceName != key.definition) {
                continue;
            }

            group.componentIndices.push_back(ordinal);
            const auto projected = std::ranges::find_if(
                projections, [&](const auto& entry) { return entry.first == ordinal; });
            components.push_back(projected == projections.end() ? current : projected->second);
        }

        groups.push_back(std::move(group));
        targets.push_back({key, key, std::move(components), true});
    }

    auto observed = std::make_shared<const ResolvedLiveAppearance>(
        ResolvedLiveAppearance{std::move(live->snapshot), {}, std::move(groups), {}, {}, {}, {}});
    return AppearanceReconciliationRecipe{std::move(observed), std::move(targets)};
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

    if (!backing || Outstanding()) {
        return result;
    }

    auto& trial = *backing;
    const auto resources = std::ranges::count_if(batch.changes, [](const auto& change) {
        return std::holds_alternative<RED4ext::ResourcePath>(change.desired);
    });
    if (static_cast<std::size_t>(resources) != trial.donors.size() ||
        batch.baseline.identity == trial.donorIdentity ||
        batch.baseline.entityTemplate != trial.donorTemplate ||
        !std::ranges::any_of(batch.changes,
                             [](const auto& change) {
                                 return std::holds_alternative<RED4ext::CName>(change.desired);
                             }) ||
        !std::ranges::any_of(batch.changes, [](const auto& change) {
            return change.desired == ComponentValue{false};
        })) {
        return result;
    }

    for (const auto& change : batch.changes) {
        const auto* path = std::get_if<RED4ext::ResourcePath>(&change.desired);
        if (!path) {
            continue;
        }

        if (change.occurrence >= batch.baseline.components.size() ||
            !std::ranges::any_of(trial.donors,
                                 [&](const auto& donor) {
                                     const auto& descriptor =
                                         batch.baseline.components[change.occurrence].descriptor;
                                     return donor.mesh->path == *path && descriptor.mesh &&
                                            descriptor.type == donor.descriptor.type &&
                                            descriptor.placement == donor.descriptor.placement &&
                                            descriptor.skinning == donor.descriptor.skinning &&
                                            descriptor.mesh->appearance ==
                                                donor.descriptor.mesh->appearance;
                                 }) ||
            !std::ranges::any_of(batch.changes, [&](const auto& entry) {
                return entry.occurrence == change.occurrence &&
                       entry.desired == ComponentValue{std::uint64_t{0}};
            })) {
            return result;
        }
    }

    result.weapon = batch.baseline.identity.weapon;
    result.desired = trial.donors.front().mesh->path;
    trial.batch.emplace(std::move(batch));
    const auto& retained = trial.batch.value();
    result.adapter = ApplyComponentBatch(retained, relevance, &trial.lifetime);
    ReadTrialEvidence(retained, session, result);
    if (result.adapter.value().attempted == 0) {
        trial.batch.reset();
        trial.lifetime = AssemblyLifetime{};
        result.status = AdapterFailure(result.adapter.value().status);
        return result;
    }

    result.status = result.adapter.value().status == WriteStatus::Pending
                        ? Status::ApplySubmitted
                        : AdapterFailure(result.adapter.value().status);
    return result;
}

} // namespace IronFixer
