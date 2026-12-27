#include <ironfixer/MeshResourceTrial.hpp>

#include "ComponentDescriptorReader.hpp"
#include "NativeLiveAssemblyAccess.hpp"

#include <RED4ext/Scripting/Natives/Generated/CMaterialInstance.hpp>
#include <RED4ext/Scripting/Natives/Generated/CMesh.hpp>
#include <RED4ext/Scripting/Natives/Generated/IRenderResourceBlob.hpp>
#include <RED4ext/Scripting/Natives/Generated/mesh/MeshAppearance.hpp>
#include <RED4ext/Scripting/Natives/Generated/mesh/MeshParameter.hpp>
#include <RED4ext/Scripting/Natives/Generated/red/ResourceReferenceScriptToken.hpp>

#include <algorithm>

namespace IronFixer {
namespace {

using Status = MeshTrialStatus;
using RED4ext::CMesh;
using RED4ext::ent::IComponent;
using RED4ext::ent::SkinnedMeshComponent;

enum class Phase : std::uint8_t { Donor, AwaitApply, Applied, AwaitRestore };

struct Access {
    RED4ext::Handle<IComponent> handle;
    SkinnedMeshComponent* component;
};

// Restrict the first trial to a plain skinned mesh: never infer a compatible garment,
// morph target or renderer from a base-class match.
std::optional<Access> ReadComponent(Detail::NativeLiveAssembly& live, std::size_t index)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti || index >= live.snapshot.components.size()) {
        return {};
    }

    auto* entity =
        Detail::CheckedEntity(live.item, Detail::CheckedClass<RED4ext::ent::Entity>(*rtti));
    const auto* type = Detail::CheckedClass<SkinnedMeshComponent>(*rtti);
    const auto& occurrence = live.snapshot.components[index];
    if (!entity || !type || entity->status != RED4ext::EntityStatus::Attached ||
        entity->entityID != live.snapshot.identity.weapon || index >= entity->components.Size() ||
        occurrence.ordinal != index || occurrence.ownership != ComponentOwnership::Assembly ||
        !occurrence.descriptor.enabled || !occurrence.descriptor.mesh ||
        occurrence.descriptor.appearancePath.IsEmpty() ||
        occurrence.descriptor.appearanceName.IsNone()) {
        return {};
    }

    auto handle = entity->components[static_cast<std::uint32_t>(index)];
    auto* component = handle.GetPtr();
    if (!component || component->GetType() != type || component->owner != entity) {
        return {};
    }

    const Detail::ComponentDescriptorReader reader(*rtti);
    ComponentDescriptor descriptor;
    if (!reader.IsValid() ||
        !reader.Read(*component, descriptor, Detail::ComponentOwnerPolicy::ObserveLive) ||
        descriptor != occurrence.descriptor) {
        return {};
    }

    return Access{std::move(handle), static_cast<SkinnedMeshComponent*>(component)};
}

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

bool SameSnapshot(const LiveAssemblySnapshot& expected, const LiveAssemblySnapshot& actual)
{
    return expected.identity == actual.identity &&
           expected.entityTemplate == actual.entityTemplate &&
           expected.entityAppearance == actual.entityAppearance &&
           std::ranges::equal(expected.components, actual.components,
                              [](const auto& a, const auto& b) {
                                  return a.ordinal == b.ordinal && a.id.unk00 == b.id.unk00 &&
                                         a.ownership == b.ownership && a.descriptor == b.descriptor;
                              });
}

void Describe(const SkinnedMeshComponent& component, MeshTrialResult& result)
{
    result.declared = component.mesh.path;
    if (component.meshHandle) {
        result.effective = component.meshHandle->path;
    }
    if (component.appearanceHandle) {
        result.effectiveAppearance = component.appearanceHandle->name;
    }
}

bool MatchesEffective(const SkinnedMeshComponent& component, const RED4ext::Handle<CMesh>& resource,
                      RED4ext::CName appearance)
{
    return resource && component.mesh.path == resource->path &&
           component.meshHandle.GetPtr() == resource.GetPtr() && component.appearanceHandle &&
           component.appearanceHandle->name == appearance;
}

enum class ReferenceKind : std::uint8_t { AsyncReference, ScriptToken };

struct MethodAccess {
    RED4ext::CBaseFunction* method;
    RED4ext::rtti::IType* reference;
    RED4ext::rtti::IType* boolean;
    ReferenceKind kind;
};

const RED4ext::rtti::IType* ReferenceInner(const RED4ext::rtti::IType& type)
{
    if (type.GetType() != Detail::ERTTIType::ResourceAsyncReference) {
        return nullptr;
    }

    return static_cast<const RED4ext::CRTTIResourceAsyncReferenceType&>(type).innerType;
}

MeshRttiParameter ObserveParameter(const RED4ext::CProperty* property)
{
    MeshRttiParameter result;
    if (!property) {
        return result;
    }

    result.name = property->name;
    result.optional = property->flags.isOptional;
    result.out = property->flags.isOut;
    if (const auto* type = property->type) {
        result.type = type->GetName();
        result.computedType = type->GetComputedName();
        result.size = type->GetSize();
        result.alignment = type->GetAlignment();
        result.kind = static_cast<int>(type->GetType());
        if (const auto* inner = ReferenceInner(*type)) {
            result.innerType = inner->GetName();
        }
    }

    return result;
}

template <typename T> bool Fits(const RED4ext::rtti::IType& type)
{
    const auto alignment = type.GetAlignment();
    return type.GetSize() == sizeof(T) && alignment != 0 && alignof(T) % alignment == 0;
}

bool Named(const RED4ext::rtti::IType& type, RED4ext::CName name)
{
    return type.GetName() == name || type.GetComputedName() == name;
}

bool IsBoolean(const RED4ext::rtti::IType& type)
{
    return Named(type, "Bool") && Fits<bool>(type) &&
           (type.GetType() == Detail::ERTTIType::Fundamental ||
            type.GetType() == Detail::ERTTIType::Simple);
}

std::optional<ReferenceKind> ReferenceRepresentation(const RED4ext::rtti::IType& type)
{
    // Match the declared resource type and public SDK representations, not an arbitrary
    // eight-byte value or a separately looked-up type pointer.
    const auto* inner = ReferenceInner(type);
    if (inner && inner->GetType() == Detail::ERTTIType::Class &&
        Named(*inner, RED4ext::CResource::NAME) && Fits<RED4ext::ResourceAsyncReference<>>(type)) {
        return ReferenceKind::AsyncReference;
    }

    if (type.GetType() == Detail::ERTTIType::Class &&
        (Named(type, RED4ext::ResRef::NAME) || Named(type, RED4ext::ResRef::ALIAS)) &&
        Fits<RED4ext::ResRef>(type)) {
        return ReferenceKind::ScriptToken;
    }

    return {};
}

std::optional<MethodAccess> InspectMethod(RED4ext::CBaseFunction& method,
                                          MeshMethodObservation& observation)
{
    if (method.flags.isStatic || method.params.Size() != 2 || !method.params[0] ||
        !method.params[1] || !method.params[0]->type || !method.params[1]->type ||
        method.params[0]->flags.isOut || method.params[1]->flags.isOut) {
        observation.decision = "expected two instance input parameters";
        return {};
    }

    auto* reference = method.params[0]->type;
    auto* boolean = method.params[1]->type;
    if (!IsBoolean(*boolean) || !method.returnType || !method.returnType->type ||
        !IsBoolean(*method.returnType->type)) {
        observation.decision = "expected Bool wait and Bool return";
        return {};
    }

    const auto kind = ReferenceRepresentation(*reference);
    if (!kind) {
        observation.decision = "unsupported resource reference type or layout";
        return {};
    }

    observation.decision =
        *kind == ReferenceKind::AsyncReference ? "native async reference" : "SDK ResRef token";
    return MethodAccess{&method, reference, boolean, *kind};
}

std::optional<MethodAccess> ChangeMethod(SkinnedMeshComponent& component,
                                         const MeshMethodObserver& observeMethod)
{
    auto* type = component.GetType();
    for (auto* current = type; current; current = current->parent) {
        std::optional<MethodAccess> selected;
        std::size_t candidates = 0;
        std::size_t compatible = 0;
        const auto inspect = [&](RED4ext::CBaseFunction* method) {
            if (!method || method->shortName != RED4ext::CName("ChangeResource")) {
                return;
            }

            ++candidates;
            MeshMethodObservation observation{.declaringClass = current->GetName(),
                                              .fullName = method->fullName,
                                              .isStatic = method->flags.isStatic != 0,
                                              .isNative = method->flags.isNative != 0};
            const auto access = InspectMethod(*method, observation);
            if (access) {
                ++compatible;
                selected = access;
            }

            if (observeMethod) {
                for (const auto* parameter : method->params) {
                    observation.parameters.push_back(ObserveParameter(parameter));
                }
                observation.result = ObserveParameter(method->returnType);
                observeMethod(observation);
            }
        };

        for (auto* method : current->funcs) {
            inspect(method);
        }

        for (auto* method : current->staticFuncs) {
            inspect(method);
        }

        // Do not bypass a nearer declaration, or select arbitrarily among compatible overloads.
        if (candidates != 0) {
            if (compatible > 1 && observeMethod) {
                observeMethod({.declaringClass = current->GetName(),
                               .decision = "ambiguous compatible overloads"});
            }

            return compatible == 1 ? selected : std::nullopt;
        }
    }

    if (observeMethod) {
        observeMethod({.declaringClass = type ? type->GetName() : RED4ext::CName{}});
    }

    return {};
}

bool SubmitChange(SkinnedMeshComponent& component, const MethodAccess& access,
                  RED4ext::ResourcePath path)
{
    RED4ext::ResourceAsyncReference<> reference(path);
    RED4ext::ResRef token{reference};
    bool wait = false;
    bool accepted = false;
    void* argument = access.kind == ReferenceKind::AsyncReference ? static_cast<void*>(&reference)
                                                                  : static_cast<void*>(&token);
    RED4ext::StackArgs_t args{{access.reference, argument}, {access.boolean, &wait}};
    return RED4ext::ExecuteFunction(&component, access.method, &accepted, args) && accepted;
}

} // namespace

struct MeshResourceTrial::Backing {
    LifecycleToken session;
    Phase phase = Phase::Donor;
    LiveAssemblyIdentity donorIdentity;
    RED4ext::ResourcePath donorTemplate;
    ComponentDescriptor donorDescriptor;
    RED4ext::Handle<CMesh> donor;
    RED4ext::Handle<CMesh> original;
    std::optional<LiveAssemblySnapshot> baseline;
    std::size_t occurrence = 0;
    Detail::ScriptWeakHandle item;
    RED4ext::WeakHandle<IComponent> component;
};

MeshResourceTrial::MeshResourceTrial() noexcept = default;
MeshResourceTrial::~MeshResourceTrial() = default;

bool MeshResourceTrial::Active() const noexcept
{
    return backing != nullptr;
}

bool MeshResourceTrial::Outstanding() const noexcept
{
    return backing && backing->phase != Phase::Donor;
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
                                           const LifecycleToken& session,
                                           const MeshBoneObserver& observeBones,
                                           const MeshMethodObserver& observeMethod)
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

    if ((action == MeshTrialAction::Capture && Outstanding()) ||
        (action == MeshTrialAction::Apply && (!backing || backing->phase != Phase::Donor)) ||
        (action == MeshTrialAction::Verify && !Outstanding()) ||
        (action == MeshTrialAction::Restore && (!backing || backing->phase != Phase::Applied))) {
        return result;
    }

    auto read = Detail::ReadNativeLiveAssembly(ItemOwnerContext::World, session);
    auto* live = std::get_if<Detail::NativeLiveAssembly>(&read);
    if (!live) {
        result.status = Status::AssemblyUnavailable;
        return result;
    }

    result.weapon = live->snapshot.identity.weapon;
    if (action == MeshTrialAction::Verify || action == MeshTrialAction::Restore) {
        const auto retained = backing->item.Lock();
        const auto& baseline = backing->baseline;
        if (!baseline || baseline->identity != live->snapshot.identity || !retained ||
            retained.GetPtr() != live->item.GetPtr()) {
            result.status = Status::ObservationChanged;
            return result;
        }
    }
    const auto index = action == MeshTrialAction::Capture || action == MeshTrialAction::Apply
                           ? FindUnique(live->snapshot, name)
                           : std::optional{backing->occurrence};
    if (index && *index < live->snapshot.components.size()) {
        result.componentType = live->snapshot.components[*index].descriptor.type;
    }
    const auto access = index ? ReadComponent(*live, *index) : std::nullopt;
    if (!access || !index) {
        result.status = Status::ComponentUnavailable;
        return result;
    }

    auto& component = *access->component;
    const auto& descriptor = live->snapshot.components[*index].descriptor;
    if (!descriptor.mesh || descriptor.mesh->mesh.IsEmpty() ||
        descriptor.mesh->appearance.IsNone()) {
        result.status = Status::ComponentUnavailable;
        return result;
    }

    Describe(component, result);
    if (action == MeshTrialAction::Capture) {
        if (!MatchesEffective(component, component.meshHandle, descriptor.mesh->appearance)) {
            result.status = Status::EffectiveResourceNotObserved;
            return result;
        }

        auto captured = std::make_unique<Backing>();
        captured->session = session;
        captured->donorIdentity = live->snapshot.identity;
        captured->donorTemplate = live->snapshot.entityTemplate;
        captured->donorDescriptor = descriptor;
        captured->donor = component.meshHandle;
        result.desired = captured->donor->path;
        backing = std::move(captured);
        result.status = Status::DonorCaptured;
        return result;
    }

    auto& trial = *backing;
    result.desired = trial.donor->path;
    if (action == MeshTrialAction::Apply) {
        const auto& donor = trial.donorDescriptor;
        if (!donor.mesh || trial.donorIdentity == live->snapshot.identity ||
            trial.donorTemplate != live->snapshot.entityTemplate || donor.type != descriptor.type ||
            donor.mesh->mesh == descriptor.mesh->mesh) {
            result.status = Status::IncompatibleDonor;
            return result;
        }

        if (donor.skinning != descriptor.skinning || donor.placement != descriptor.placement) {
            result.status = Status::BindingMismatch;
            return result;
        }

        if (donor.mesh->appearance != descriptor.mesh->appearance ||
            donor.mesh->chunkMask != descriptor.mesh->chunkMask) {
            result.status = Status::AppearanceMismatch;
            return result;
        }

        if (!MatchesEffective(component, component.meshHandle, descriptor.mesh->appearance)) {
            result.status = Status::EffectiveResourceNotObserved;
            return result;
        }

        // MR2: exact bone-array equality is an observation, not an admission criterion.
        // Report before the async resource change, using copied names rather than SDK handles.
        if (observeBones) {
            const auto& donorBones = trial.donor->boneNames;
            const auto& originalBones = component.meshHandle->boneNames;
            observeBones({.donor = {donorBones.begin(), donorBones.end()},
                          .original = {originalBones.begin(), originalBones.end()}});
        }

        const auto method = ChangeMethod(component, observeMethod);
        if (!method) {
            result.status = Status::SignatureMismatch;
            return result;
        }

        trial.original = component.meshHandle;
        result.original = trial.original->path;
        trial.baseline = live->snapshot;
        trial.occurrence = *index;
        trial.item = Detail::ScriptWeakHandle(live->item);
        trial.component = RED4ext::WeakHandle<IComponent>(access->handle);
        // Retain the baseline before invoking the asynchronous engine operation.
        trial.phase = Phase::AwaitApply;
        result.status = SubmitChange(component, *method, result.desired)
                            ? Status::ApplySubmitted
                            : Status::InvocationUnconfirmed;
        return result;
    }

    const auto retainedComponent = trial.component.Lock();
    if (!trial.baseline || !retainedComponent ||
        retainedComponent.GetPtr() != access->handle.GetPtr()) {
        result.status = Status::ObservationChanged;
        return result;
    }

    result.original = trial.original->path;
    auto expected = *trial.baseline;
    auto& target = expected.components[trial.occurrence].descriptor;
    if (!target.mesh) {
        result.status = Status::ObservationChanged;
        return result;
    }

    const bool restoring = trial.phase == Phase::AwaitRestore;
    const auto& resource = restoring ? trial.original : trial.donor;
    target.mesh->mesh = resource->path;
    if (!SameSnapshot(expected, live->snapshot)) {
        result.status = Status::ObservationChanged;
        return result;
    }

    if (!MatchesEffective(component, resource, target.mesh->appearance)) {
        result.status = Status::EffectiveResourceNotObserved;
        return result;
    }

    if (action == MeshTrialAction::Verify) {
        if (restoring) {
            result.status = Status::RestoredObserved;
            Close(true);
        } else {
            trial.phase = Phase::Applied;
            result.status = Status::AppliedObserved;
        }
        return result;
    }

    const auto method = ChangeMethod(component, observeMethod);
    if (!method) {
        result.status = Status::SignatureMismatch;
        return result;
    }

    trial.phase = Phase::AwaitRestore;
    result.status = SubmitChange(component, *method, result.original)
                        ? Status::RestoreSubmitted
                        : Status::InvocationUnconfirmed;
    return result;
}

} // namespace IronFixer
