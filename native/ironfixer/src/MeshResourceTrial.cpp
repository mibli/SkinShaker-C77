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
            if (result.fallback) {
                const auto access = Detail::ReadSkinnedComponent(*live, resource->occurrence, true);
                if (access) {
                    const auto& component = *access->component;
                    auto& fallback = *result.fallback;
                    fallback.meshPresent = static_cast<bool>(component.meshHandle);
                    fallback.appearancePresent = static_cast<bool>(component.appearanceHandle);
                    if (component.meshHandle) {
                        fallback.declaredInEffectiveCatalogue = Detail::CatalogueContainsAppearance(
                            *component.meshHandle, component.meshAppearance);
                        fallback.effectiveInCatalogue =
                            component.appearanceHandle &&
                            Detail::CatalogueContainsAppearance(*component.meshHandle,
                                                                component.appearanceHandle->name);
                        fallback.effectiveCatalogueHandle =
                            Detail::EffectiveAppearanceInCatalogue(component);
                    }
                }
            }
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

// [Temporary] AAC: four immutable forward operations, with exact witnesses spanning
// the entire round trip. No change to common mixed-batch compatibility admission.
struct AsymmetricOperation {
    ComponentBatch batch;
    AssemblyLifetime lifetime{};
};

struct AsymmetricTrial {
    AsymmetricOperation donorResource;
    AsymmetricOperation donorAppearance;
    AsymmetricOperation originalResource;
    AsymmetricOperation originalAppearance;
    Detail::ScriptWeakHandle item;
    RED4ext::WeakHandle<RED4ext::ent::IComponent> component;
    RED4ext::Handle<RED4ext::CMesh> originalMesh;
    RED4ext::Handle<RED4ext::CMesh> donorMesh;
    RED4ext::Handle<RED4ext::mesh::MeshAppearance> originalAppearanceHandle;
    RED4ext::CName originalName;
    RED4ext::CName donorName;
    RED4ext::CName visibility;
    RED4ext::CName renderingPlane;
    std::size_t occurrence;
    MeshAsymmetricStage stage = MeshAsymmetricStage::AwaitDonorResource;
};

struct MeshResourceTrial::Backing {
    LifecycleToken session;
    LiveAssemblyIdentity donorIdentity;
    RED4ext::ResourcePath donorTemplate;
    std::vector<TrialDonor> donors;
    std::optional<ComponentBatch> batch;
    std::optional<CompatibleMeshBridge> bridge;
    bool resourceFirst = false;
    std::unique_ptr<AsymmetricTrial> asymmetric;
    bool fallback = false;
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
           (backing->batch.has_value() || backing->bridge.has_value() || backing->asymmetric);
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

    if (action == MeshTrialAction::ApplyFallback || action == MeshTrialAction::ApplyFallbackMask) {
        return BeginFallback(name, session, action == MeshTrialAction::ApplyFallbackMask);
    }

    if (action == MeshTrialAction::ApplyResourceFirst ||
        action == MeshTrialAction::ApplyResourceFirstMask) {
        return BeginResourceFirst(name, session, action == MeshTrialAction::ApplyResourceFirstMask);
    }

    if (action == MeshTrialAction::ApplyAsymmetric) {
        return BeginAsymmetric(name, session);
    }

    if (backing && backing->asymmetric) {
        return ContinueAsymmetric(action, session);
    }

    if (backing && backing->bridge) {
        return ContinueCompatible(action, session);
    }

    if (!Outstanding() || action == MeshTrialAction::Apply) {
        return result;
    }

    auto& trial = *backing;
    const auto& batch = trial.batch.value();
    if (trial.fallback) {
        result.fallback.emplace();
    }
    result.resourceFirst = trial.resourceFirst;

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
    if (adapter.phase == Phase::AwaitRestoreResource || adapter.phase == Phase::Restored ||
        adapter.phase == Phase::OriginalResourcesVerified ||
        adapter.phase == Phase::AwaitRestoredAppearanceVerification) {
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
    } else if (adapter.status == WriteStatus::Pending &&
               adapter.phase == Phase::OriginalResourcesVerified) {
        result.status = Status::OriginalResourceObserved;
    } else if (adapter.status == WriteStatus::Pending &&
               adapter.phase == Phase::AwaitRestoredAppearanceVerification &&
               adapter.attempted != 0) {
        result.status = Status::DeferredAppearanceSubmitted;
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

MeshTrialResult MeshResourceTrial::BeginResourceFirst(RED4ext::CName name,
                                                      const LifecycleToken& session,
                                                      bool changeMask)
{
    MeshTrialResult result{Status::InvalidPhase};
    result.resourceFirst = true;
    result.fallback.emplace();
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

    const auto& component = *access->component;
    const auto originalPath = target.mesh->mesh;
    const auto originalName = target.mesh->appearance;
    const auto shared = donor.descriptor.mesh->appearance;
    result.original = originalPath;
    // Isolate exactly the confirmed MGB/MFI case: the original request is missing on
    // the donor, while the donor's effective selection also exists on the original.
    if (!Detail::EffectiveMeshMatches(component, originalPath, originalName) ||
        target.mesh->chunkMask == 0 || !HasUniqueAppearance(*component.meshHandle, originalName) ||
        !HasUniqueAppearance(*component.meshHandle, shared) ||
        !HasUniqueAppearance(*donor.mesh, shared) ||
        Detail::CatalogueContainsAppearance(*donor.mesh, originalName)) {
        result.status = Status::AppearanceMismatch;
        return result;
    }

    if (!Detail::FindMeshChangeMethod(*access->component)) {
        result.status = Status::SignatureMismatch;
        return result;
    }

    // One immutable mixed batch exercises the common adapter rather than the RFR
    // probe's four independently orchestrated operations.
    backingState.batch.emplace(
        ComponentBatch{std::move(live->snapshot), {{*index, donor.mesh->path}, {*index, shared}}});
    if (changeMask) {
        backingState.batch->changes.push_back({*index, ComponentValue{std::uint64_t{0}}});
    }

    backingState.resourceFirst = true;
    backingState.fallback = true;
    const auto& batch = *backingState.batch;
    result.adapter = ApplyComponentBatch(batch, session, &backingState.lifetime);
    ReadTrialEvidence(batch, session, result);
    if (result.adapter->attempted == 0) {
        backingState.batch.reset();
        backingState.lifetime = AssemblyLifetime{};
        backingState.resourceFirst = false;
        backingState.fallback = false;
    }

    result.status = result.adapter->status == WriteStatus::Pending && result.adapter->attempted
                        ? Status::ApplySubmitted
                        : AdapterFailure(result.adapter->status);
    return result;
}

namespace {

// Read the same component, preserve every original field except the two explicitly
// projected properties, and require the expected stage snapshot before advancing.
std::optional<Detail::SkinnedAccess> CheckAsymmetric(AsymmetricTrial& trial,
                                                     Detail::NativeLiveAssembly& live)
{
    const auto& original = trial.donorResource.batch.baseline;
    const auto item = trial.item.Lock();
    const auto component = trial.component.Lock();
    auto access = Detail::ReadSkinnedComponent(live, trial.occurrence);
    if (!item || !component || !access || item.GetPtr() != live.item.GetPtr() ||
        component.GetPtr() != access->handle.GetPtr() ||
        live.snapshot.identity != original.identity ||
        live.snapshot.entityTemplate != original.entityTemplate ||
        live.snapshot.entityAppearance != original.entityAppearance ||
        live.snapshot.components.size() != original.components.size() ||
        access->component->visibilityAnimationParam != trial.visibility ||
        access->component->renderingPlaneAnimationParam != trial.renderingPlane) {
        return {};
    }

    for (std::size_t index = 0; index < original.components.size(); ++index) {
        const auto& before = original.components[index];
        const auto& now = live.snapshot.components[index];
        if (before.ordinal != now.ordinal || before.ownership != now.ownership ||
            before.id.unk00 != now.id.unk00) {
            return {};
        }

        auto expected = before.descriptor;
        if (index == trial.occurrence) {
            if (!expected.mesh || !now.descriptor.mesh) {
                return {};
            }

            expected.mesh->mesh = now.descriptor.mesh->mesh;
            expected.mesh->appearance = now.descriptor.mesh->appearance;
        }

        if (now.descriptor != expected) {
            return {};
        }
    }

    return access;
}

void ReadAsymmetricEvidence(AsymmetricTrial& trial, const LifecycleToken& session,
                            MeshTrialResult& result)
{
    result.asymmetricStage = trial.stage;
    result.weapon = trial.donorResource.batch.baseline.identity.weapon;
    result.original = trial.originalMesh->path;
    result.desired =
        std::get<RED4ext::ResourcePath>(trial.donorResource.batch.changes.front().desired);
    result.fallback.emplace();
    ReadTrialEvidence(trial.donorResource.batch, session, result);
}

// After every adapter observation, independently require its declared/effective state
// on the exact retained item/component. A synchronous material refresh is not a fence.
bool EffectiveAsymmetric(AsymmetricTrial& trial, const LifecycleToken& session,
                         RED4ext::ResourcePath path, RED4ext::CName declared,
                         std::optional<RED4ext::CName> effective)
{
    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    const auto access = live ? CheckAsymmetric(trial, *live) : std::nullopt;
    if (!access) {
        return false;
    }

    const auto& component = *access->component;
    const auto& mesh = path == trial.originalMesh->path ? trial.originalMesh : trial.donorMesh;
    if (component.meshAppearance != declared || component.mesh.path != path ||
        !component.meshHandle || component.meshHandle->path != path ||
        component.meshHandle.GetPtr() != mesh.GetPtr() || !component.appearanceHandle) {
        return false;
    }

    if (!effective) {
        // A stale same-name or foreign appearance object is not proof of fallback.
        return !Detail::CatalogueContainsAppearance(*mesh, declared) &&
               component.appearanceHandle->name != declared &&
               Detail::EffectiveAppearanceInCatalogue(component);
    }

    return component.appearanceHandle->name == *effective &&
           (Detail::EffectiveAppearanceInCatalogue(component) ||
            (path == trial.originalMesh->path && *effective == trial.originalName &&
             component.appearanceHandle.GetPtr() == trial.originalAppearanceHandle.GetPtr()));
}

} // namespace

MeshTrialResult MeshResourceTrial::BeginAsymmetric(RED4ext::CName name,
                                                   const LifecycleToken& session)
{
    MeshTrialResult result{Status::InvalidPhase};
    result.asymmetricStage = MeshAsymmetricStage::AwaitDonorResource;
    result.fallback.emplace();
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

    const auto& component = *access->component;
    const auto originalPath = target.mesh->mesh;
    const auto originalName = target.mesh->appearance;
    const auto donorName = donor.descriptor.mesh->appearance;
    result.original = originalPath;
    // Isolate the opposite of RFR: the original name is shared, but the
    // explicit donor name does not exist on the return mesh.
    if (!Detail::EffectiveMeshMatches(component, originalPath, originalName) ||
        target.mesh->chunkMask == 0 || !HasUniqueAppearance(*component.meshHandle, originalName) ||
        !HasUniqueAppearance(*donor.mesh, originalName) ||
        !HasUniqueAppearance(*donor.mesh, donorName) ||
        Detail::CatalogueContainsAppearance(*component.meshHandle, donorName)) {
        result.status = Status::AppearanceMismatch;
        return result;
    }

    if (!Detail::FindMeshChangeMethod(*access->component)) {
        result.status = Status::SignatureMismatch;
        return result;
    }

    // Derive all intermediate baselines before making any change. Nothing observed
    // after a submission becomes a baseline, and only the selected occurrence changes.
    ComponentBatch donorResource{live->snapshot, {{*index, donor.mesh->path}}};
    auto projected = live->snapshot;
    auto& projectedMesh = projected.components[*index].descriptor.mesh;
    if (!projectedMesh) {
        result.status = Status::PlanRejected;
        return result;
    }

    projectedMesh->mesh = donor.mesh->path;
    ComponentBatch donorAppearance{projected, {{*index, donorName}}};
    projectedMesh->appearance = donorName;
    ComponentBatch originalResource{projected, {{*index, originalPath}}};
    projectedMesh->mesh = originalPath;
    ComponentBatch originalAppearance{std::move(projected), {{*index, originalName}}};

    backingState.asymmetric = std::make_unique<AsymmetricTrial>(
        AsymmetricTrial{{std::move(donorResource)},
                        {std::move(donorAppearance)},
                        {std::move(originalResource)},
                        {std::move(originalAppearance)},
                        Detail::ScriptWeakHandle(live->item),
                        RED4ext::WeakHandle<RED4ext::ent::IComponent>(access->handle),
                        component.meshHandle,
                        donor.mesh,
                        component.appearanceHandle,
                        originalName,
                        donorName,
                        component.visibilityAnimationParam,
                        component.renderingPlaneAnimationParam,
                        *index});
    auto& trial = *backingState.asymmetric;
    result.adapter =
        ApplyComponentBatch(trial.donorResource.batch, session, &trial.donorResource.lifetime);
    ReadAsymmetricEvidence(trial, session, result);
    if (!result.adapter->attempted) {
        backingState.asymmetric.reset();
    }

    result.status = result.adapter->status == WriteStatus::Pending && result.adapter->attempted
                        ? Status::ApplySubmitted
                        : AdapterFailure(result.adapter->status);
    return result;
}

MeshTrialResult MeshResourceTrial::ContinueAsymmetric(MeshTrialAction action,
                                                      const LifecycleToken& session)
{
    using Stage = MeshAsymmetricStage;
    MeshTrialResult result{Status::InvalidPhase};
    if (!backing || !backing->asymmetric) {
        return result;
    }

    auto& trial = *backing->asymmetric;
    result.asymmetricStage = trial.stage;
    result.fallback.emplace();
    const auto donor =
        std::get<RED4ext::ResourcePath>(trial.donorResource.batch.changes.front().desired);
    const auto original = trial.originalMesh->path;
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

    if (!CheckAsymmetric(trial, *live)) {
        result.status = Status::ObservationChanged;
        return result;
    }

    const auto verify = [&](AsymmetricOperation& operation, bool advance) {
        result.adapter =
            advance ? AdvanceComponentBatch(operation.batch, session, operation.lifetime)
                    : VerifyComponentBatch(operation.batch, false, session, &operation.lifetime);
        result.status = AdapterFailure(result.adapter->status);
        return result.adapter->status == WriteStatus::Verified;
    };

    const auto effective = [&](RED4ext::ResourcePath path, RED4ext::CName declared,
                               std::optional<RED4ext::CName> observed) {
        if (!EffectiveAsymmetric(trial, session, path, declared, observed)) {
            result.status = Status::Pending;
            return false;
        }

        return true;
    };

    const auto submit = [&](AsymmetricOperation& operation, Stage next, Status submitted,
                            WriteStatus expected) {
        // Never replay an attempted mutation. Verify the resulting phase on a later
        // invocation even when the SDK submission returns an uncertain result.
        trial.stage = next;
        result.adapter = ApplyComponentBatch(operation.batch, session, &operation.lifetime);
        result.status = result.adapter->status == expected && result.adapter->attempted
                            ? submitted
                            : AdapterFailure(result.adapter->status);
    };

    bool release = false;
    switch (trial.stage) {
    case Stage::AwaitDonorResource:
        if (action != MeshTrialAction::Restore &&
            verify(trial.donorResource, action == MeshTrialAction::Advance) &&
            effective(donor, trial.originalName, trial.originalName)) {
            trial.stage = Stage::DonorResourceObserved;
            result.status = Status::DonorResourceObserved;
        }
        break;

    case Stage::DonorResourceObserved:
        if (action != MeshTrialAction::Restore && verify(trial.donorResource, false) &&
            effective(donor, trial.originalName, trial.originalName)) {
            result.status = Status::DonorResourceObserved;
            if (action == MeshTrialAction::Advance) {
                submit(trial.donorAppearance, Stage::AwaitDonorAppearance,
                       Status::DonorAppearanceSubmitted, WriteStatus::Verified);
            }
        }
        break;

    case Stage::AwaitDonorAppearance:
    case Stage::Applied:
        if ((trial.stage == Stage::Applied || action != MeshTrialAction::Restore) &&
            verify(trial.donorAppearance, false) &&
            effective(donor, trial.donorName, trial.donorName)) {
            trial.stage = Stage::Applied;
            result.status = Status::AppliedObserved;
            if (action == MeshTrialAction::Restore) {
                submit(trial.originalResource, Stage::AwaitOriginalResource,
                       Status::RestoreSubmitted, WriteStatus::Pending);
            }
        }
        break;

    case Stage::AwaitOriginalResource:
        if (action != MeshTrialAction::Restore &&
            verify(trial.originalResource, action == MeshTrialAction::Advance) &&
            effective(original, trial.donorName, std::nullopt)) {
            trial.stage = Stage::OriginalResourceObserved;
            result.status = Status::OriginalResourceFallbackObserved;
        }
        break;

    case Stage::OriginalResourceObserved:
        if (action != MeshTrialAction::Restore && verify(trial.originalResource, false) &&
            effective(original, trial.donorName, std::nullopt)) {
            result.status = Status::OriginalResourceFallbackObserved;
            if (action == MeshTrialAction::Advance) {
                submit(trial.originalAppearance, Stage::AwaitOriginalAppearance,
                       Status::OriginalAppearanceSubmitted, WriteStatus::Verified);
            }
        }
        break;

    case Stage::AwaitOriginalAppearance:
        if (action != MeshTrialAction::Restore && verify(trial.originalAppearance, false) &&
            effective(original, trial.originalName, trial.originalName)) {
            release = action == MeshTrialAction::Verify;
            result.status = release ? Status::RestoredObserved : Status::RestoredAwaitingFinalCheck;
        }
        break;
    }

    ReadAsymmetricEvidence(trial, session, result);
    if (release) {
        // Last read must still prove the exact original object and original properties.
        if (!result.components.empty() &&
            EffectiveAsymmetric(trial, session, original, trial.originalName, trial.originalName)) {
            Close(true);
        } else {
            result.status = Status::ObservationChanged;
        }
    }

    return result;
}

MeshTrialResult MeshResourceTrial::BeginFallback(RED4ext::CName name, const LifecycleToken& session,
                                                 bool changeMask)
{
    MeshTrialResult result{Status::InvalidPhase};
    result.fallback.emplace();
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

    // Explicit, single-component diagnostic recipe; all admission, submission,
    // lifetime, phase and restoration logic now belongs to the reusable adapter.
    backingState.batch.emplace(
        ComponentBatch{std::move(live->snapshot), {{*index, ComponentValue{donor.mesh->path}}}});
    if (changeMask) {
        backingState.batch->changes.push_back({*index, ComponentValue{std::uint64_t{0}}});
    }

    backingState.fallback = true;
    const auto& batch = *backingState.batch;
    result.adapter = ApplyComponentBatch(batch, session, &backingState.lifetime);
    ReadTrialEvidence(batch, session, result);
    if (result.adapter->attempted == 0) {
        backingState.batch.reset();
        backingState.lifetime = AssemblyLifetime{};
        backingState.fallback = false;
    }

    result.status = result.adapter->status == WriteStatus::Pending && result.adapter->attempted
                        ? Status::ApplySubmitted
                        : AdapterFailure(result.adapter->status);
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
