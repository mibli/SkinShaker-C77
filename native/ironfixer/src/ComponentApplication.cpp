#include <ironfixer/ComponentApplication.hpp>

#include <ironfixer/AppearanceReconciliation.hpp>

#include "AppearanceReconciliationModel.hpp"
#include "ComponentDescriptorReader.hpp"
#include "MeshResourceAccess.hpp"
#include "NativeLiveAssemblyAccess.hpp"

#include <RED4ext/Scripting/Natives/Generated/Vector4.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/AppearanceProxyMeshComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/VisualControllerComponent.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace IronFixer {

namespace {

struct MeshResourceWitness {
    std::size_t occurrence;
    RED4ext::ResourcePath desiredPath;
    RED4ext::WeakHandle<RED4ext::ent::IComponent> component;
    RED4ext::Handle<RED4ext::CMesh> original;
    RED4ext::Handle<RED4ext::mesh::MeshAppearance> originalAppearance;
    RED4ext::CName originalDeclaredAppearance;
    RED4ext::CName visibilityAnimationParam;
    RED4ext::CName renderingPlaneAnimationParam;
    RED4ext::Handle<RED4ext::CMesh> desired;
    bool rigid = false;
};

struct DescriptorWitness {
    ComponentChange change;
    RED4ext::WeakHandle<RED4ext::ent::IComponent> component;
};

struct MeshResourceMutation {
    ComponentBatch batch;
    std::vector<MeshResourceWitness> resources;
    std::vector<DescriptorWitness> descriptors;
    std::vector<ComponentChange> deferredRestoration{};
    // Number of submitted apply resources (including the current pending one).
    // During restore, number of resources still to return after the pending one.
    std::size_t prefix = 0;
    ComponentBatchPhase phase = ComponentBatchPhase::AwaitApplyResource;
};

} // namespace

struct AssemblyLifetime::Backing {
    Detail::ScriptWeakHandle item;
    std::optional<MeshResourceMutation> resource{};
    std::vector<DescriptorWitness> descriptors{};
};

AssemblyLifetime::AssemblyLifetime() noexcept = default;
AssemblyLifetime::~AssemblyLifetime() = default;
AssemblyLifetime::AssemblyLifetime(AssemblyLifetime&&) noexcept = default;
AssemblyLifetime& AssemblyLifetime::operator=(AssemblyLifetime&&) noexcept = default;

AssemblyLifetimeStatus AssemblyLifetime::Status() const noexcept
{
    if (!backing) {
        return AssemblyLifetimeStatus::Untracked;
    }

    return backing->item.Expired() ? AssemblyLifetimeStatus::Expired
                                   : AssemblyLifetimeStatus::Alive;
}

bool AssemblyLifetime::Abandon() noexcept
{
    return backing.release() != nullptr;
}

struct Detail::AssemblyLifetimeAccess {
    static bool Matches(const AssemblyLifetime* lifetime, const ScriptHandle& item)
    {
        if (!lifetime) {
            return true;
        }

        if (!lifetime->backing) {
            return false;
        }

        const auto retained = lifetime->backing->item.Lock();
        return retained && retained.GetPtr() == item.GetPtr();
    }

    static MeshResourceMutation* Resource(const AssemblyLifetime* lifetime)
    {
        if (!lifetime || !lifetime->backing || !lifetime->backing->resource) {
            return nullptr;
        }

        return &*lifetime->backing->resource;
    }

    static void RetainResource(AssemblyLifetime& lifetime, MeshResourceMutation mutation)
    {
        lifetime.backing->resource.emplace(std::move(mutation));
    }

    static const std::vector<DescriptorWitness>* Descriptors(const AssemblyLifetime* lifetime)
    {
        return lifetime && lifetime->backing && !lifetime->backing->descriptors.empty()
                   ? &lifetime->backing->descriptors
                   : nullptr;
    }

    static void RetainDescriptors(AssemblyLifetime& lifetime,
                                  std::vector<DescriptorWitness> witnesses)
    {
        lifetime.backing->descriptors = std::move(witnesses);
    }

    static bool Bind(AssemblyLifetime& lifetime, const ScriptHandle& item)
    {
        if (!lifetime.backing) {
            lifetime.backing = std::make_unique<AssemblyLifetime::Backing>(
                AssemblyLifetime::Backing{ScriptWeakHandle(item)});
        }

        return Matches(&lifetime, item);
    }
};

namespace {

using Status = ComponentWriteStatus;
using Phase = ComponentBatchPhase;
using Detail::NativeLiveAssembly;
using Detail::NativeLiveAssemblyRead;
using RED4ext::ent::Entity;
using RED4ext::ent::IComponent;
using RED4ext::ent::MeshComponent;
using RED4ext::ent::SkinnedMeshComponent;

bool SameMeshKey(const ComponentDescriptor& left, const ComponentDescriptor& right)
{
    return left.type == right.type && left.name == right.name && left.mesh && right.mesh &&
           left.mesh->mesh == right.mesh->mesh;
}

const ComponentChange* FindChange(const ComponentBatch& batch, std::size_t occurrence,
                                  std::size_t property)
{
    const auto found = std::ranges::find_if(batch.changes, [&](const auto& change) {
        return change.occurrence == occurrence && change.desired.index() == property;
    });
    return found == batch.changes.end() ? nullptr : &*found;
}

auto ChangeKey(const ComponentChange& change)
{
    return std::pair{change.desired.index(), change.occurrence};
}

ComponentValue ReadValue(const ComponentDescriptor& descriptor, const ComponentValue& kind)
{
    if (!descriptor.mesh) {
        throw std::logic_error("Component batch has no mesh descriptor");
    }

    if (std::holds_alternative<RED4ext::CName>(kind)) {
        return descriptor.mesh->appearance;
    }

    if (std::holds_alternative<std::uint64_t>(kind)) {
        return descriptor.mesh->chunkMask;
    }

    if (std::holds_alternative<RED4ext::ResourcePath>(kind)) {
        return descriptor.mesh->mesh;
    }

    if (std::holds_alternative<LocalPositionBits>(kind)) {
        if (!descriptor.placement) {
            throw std::logic_error("Local position requires a placement descriptor");
        }

        return descriptor.placement->positionBits;
    }

    return descriptor.enabled;
}

void SetValue(ComponentDescriptor& descriptor, const ComponentValue& value)
{
    if (!descriptor.mesh) {
        throw std::logic_error("Component batch has no mesh descriptor");
    }

    if (const auto* appearance = std::get_if<RED4ext::CName>(&value)) {
        descriptor.mesh->appearance = *appearance;
    } else if (const auto* mask = std::get_if<std::uint64_t>(&value)) {
        descriptor.mesh->chunkMask = *mask;
    } else if (const auto* resource = std::get_if<RED4ext::ResourcePath>(&value)) {
        descriptor.mesh->mesh = *resource;
    } else if (const auto* position = std::get_if<LocalPositionBits>(&value)) {
        if (!descriptor.placement) {
            throw std::logic_error("Local position requires a placement descriptor");
        }

        descriptor.placement->positionBits = *position;
    } else {
        descriptor.enabled = std::get<bool>(value);
    }
}

std::vector<ComponentValue> DesiredValues(const ComponentDescriptor& current,
                                          const ComponentDescriptor& desired,
                                          ComponentDifference difference)
{
    if (!current.mesh || !desired.mesh || current.type != desired.type ||
        current.name != desired.name || !current.enabled ||
        current.placement != desired.placement || current.skinning != desired.skinning ||
        difference == ComponentDifference::OtherFields ||
        difference == ComponentDifference::EqualValues) {
        return {};
    }

    const bool resource = current.mesh->mesh != desired.mesh->mesh;
    if (resource && (desired.mesh->mesh.IsEmpty() ||
                     (difference != ComponentDifference::MeshResourceOnly &&
                      difference != ComponentDifference::MeshResourceAndChunkMask &&
                      difference != ComponentDifference::MeshResourceAndVisualFields))) {
        return {};
    }

    std::vector<ComponentValue> values;
    if (resource) {
        values.emplace_back(desired.mesh->mesh);
    }
    if (current.mesh->appearance != desired.mesh->appearance) {
        values.emplace_back(desired.mesh->appearance);
    }
    if (current.mesh->chunkMask != desired.mesh->chunkMask) {
        values.emplace_back(desired.mesh->chunkMask);
    }
    if (current.enabled != desired.enabled) {
        values.emplace_back(desired.enabled);
    }
    return values;
}

const ComponentChange* ResourceChange(const ComponentBatch& batch)
{
    const auto found = std::ranges::find_if(batch.changes, [](const auto& change) {
        return std::holds_alternative<RED4ext::ResourcePath>(change.desired);
    });
    return found == batch.changes.end() ? nullptr : &*found;
}

bool HasResourceChange(const ComponentBatch& batch)
{
    return ResourceChange(batch) != nullptr;
}

// Only positions which round-trip exactly via the public SDK Vector4 conversion are admitted.
std::optional<RED4ext::Vector4> PositionArgument(const LocalPositionBits& bits)
{
    RED4ext::WorldPosition position;
    position.x.Bits = bits[0];
    position.y.Bits = bits[1];
    position.z.Bits = bits[2];
    auto argument = position.AsVector4();
    constexpr double unitsPerMeter = 1U << 17U;

    if (static_cast<double>(argument.X) * unitsPerMeter != bits[0] ||
        static_cast<double>(argument.Y) * unitsPerMeter != bits[1] ||
        static_cast<double>(argument.Z) * unitsPerMeter != bits[2]) {
        return {};
    }

    return argument;
}

bool ValidBatch(const ComponentBatch& batch, std::span<const std::size_t> isolatedPeers = {})
{
    if (batch.changes.empty() || batch.baseline.components.size() > 256 ||
        batch.changes.size() > 4 * batch.baseline.components.size()) {
        return false;
    }

    // [Temporary] AXL8b. Only DMR preview disables can leave paired peers untouched.
    if (!isolatedPeers.empty() &&
        (batch.baseline.identity.context != ItemOwnerContext::InventoryPreview ||
         isolatedPeers.size() != batch.changes.size())) {
        return false;
    }

    if (batch.rigidResourceTrial &&
        (batch.allowRigidResources || batch.changes.size() != 1 || !HasResourceChange(batch))) {
        return false;
    }

    if (batch.localPositionTrial &&
        (batch.rigidResourceTrial || batch.allowRigidResources || batch.changes.size() != 1 ||
         !std::holds_alternative<LocalPositionBits>(batch.changes.front().desired) ||
         batch.baseline.identity.context != ItemOwnerContext::World)) {
        return false;
    }

    // Resource peer coordination is deliberately separate from world batches.
    if (HasResourceChange(batch) && batch.baseline.identity.context != ItemOwnerContext::World) {
        return false;
    }

    for (std::size_t step = 0; step < batch.changes.size(); ++step) {
        const auto& change = batch.changes[step];

        if (change.occurrence >= batch.baseline.components.size() ||
            std::ranges::count_if(batch.changes, [&](const auto& candidate) {
                return ChangeKey(candidate) == ChangeKey(change);
            }) != 1) {
            return false;
        }

        const auto& occurrence = batch.baseline.components[change.occurrence];
        const auto& descriptor = occurrence.descriptor;
        const auto* position = std::get_if<LocalPositionBits>(&change.desired);
        if (position &&
            (!batch.localPositionTrial || !descriptor.placement ||
             descriptor.type != RED4ext::CName(MeshComponent::NAME) ||
             !descriptor.placement->parent || descriptor.placement->parent->name.IsNone() ||
             !descriptor.placement->diagnosticVisualScale ||
             std::ranges::count_if(batch.baseline.components,
                                   [&](const auto& other) {
                                       return other.descriptor.name ==
                                              descriptor.placement->parent->name;
                                   }) != 1 ||
             !PositionArgument(*position) ||
             !PositionArgument(descriptor.placement->positionBits) ||
             std::ranges::count_if(batch.baseline.components,
                                   [&](const auto& other) {
                                       return other.descriptor.name == descriptor.name;
                                   }) != 1 ||
             std::ranges::any_of(batch.baseline.components, [&](const auto& other) {
                 const auto& value = other.descriptor;
                 return (value.placement && value.placement->parent &&
                         value.placement->parent->name == descriptor.name) ||
                        (value.skinning && value.skinning->name == descriptor.name);
             }))) {
            return false;
        }

        if (occurrence.ordinal != change.occurrence ||
            occurrence.ownership != ComponentOwnership::Assembly || descriptor.type.IsNone() ||
            descriptor.name.IsNone() || descriptor.appearancePath.IsEmpty() ||
            descriptor.appearanceName.IsNone() || !descriptor.enabled || !descriptor.mesh ||
            descriptor.mesh->mesh.IsEmpty() || descriptor.mesh->appearance.IsNone() ||
            ReadValue(descriptor, change.desired) == change.desired ||
            (std::holds_alternative<RED4ext::CName>(change.desired) &&
             std::get<RED4ext::CName>(change.desired).IsNone())) {
            return false;
        }

        if (batch.rigidResourceTrial && descriptor.type != RED4ext::CName(MeshComponent::NAME)) {
            return false;
        }

        if (std::holds_alternative<RED4ext::ResourcePath>(change.desired) &&
            (std::get<RED4ext::ResourcePath>(change.desired).IsEmpty() ||
             std::ranges::count_if(batch.baseline.components, [&](const auto& other) {
                 return other.descriptor.mesh && other.descriptor.type == descriptor.type &&
                        other.descriptor.name == descriptor.name;
             }) != 1)) {
            return false;
        }

        const auto isolatedPeer = isolatedPeers.empty() ? batch.baseline.components.size()
                                                         : isolatedPeers[step];

        if (!isolatedPeers.empty()) {
            if (change.desired != ComponentValue{false} ||
                isolatedPeer >= batch.baseline.components.size() ||
                std::ranges::count(isolatedPeers, isolatedPeer) != 1 ||
                std::ranges::find(batch.changes, isolatedPeer, &ComponentChange::occurrence) !=
                    batch.changes.end()) {
                return false;
            }

            const auto& peer = batch.baseline.components[isolatedPeer];
            if (peer.ownership != ComponentOwnership::Assembly || !peer.descriptor.enabled ||
                !SameMeshKey(descriptor, peer.descriptor) ||
                peer.descriptor.appearancePath == descriptor.appearancePath ||
                !peer.descriptor.mesh ||
                peer.descriptor.mesh->appearance != descriptor.mesh->appearance) {
                return false;
            }
        }

        // A rigid resource witness cannot verify a simultaneous descriptor transition.
        if (std::holds_alternative<RED4ext::ResourcePath>(change.desired) &&
            descriptor.type == RED4ext::CName(MeshComponent::NAME) &&
            ((!batch.rigidResourceTrial && !batch.allowRigidResources) ||
             std::ranges::count(batch.changes, change.occurrence, &ComponentChange::occurrence) !=
                 1)) {
            return false;
        }

        // A repeated key is not a permission to propagate. Each peer must be independently
        // selected by the caller and agree. Same-provider multiplicity is not supported.
        for (std::size_t index = 0; index < batch.baseline.components.size(); ++index) {
            const auto& other = batch.baseline.components[index].descriptor;
            if (index != change.occurrence && index != isolatedPeer &&
                SameMeshKey(descriptor, other)) {
                const auto* peer = FindChange(batch, index, change.desired.index());
                if (!peer || peer->desired != change.desired ||
                    other.appearancePath == descriptor.appearancePath) {
                    return false;
                }
            }
        }
    }

    return true;
}

bool SameObservation(const LiveAssemblySnapshot& expected, const LiveAssemblySnapshot& actual)
{
    return expected.identity == actual.identity &&
           expected.entityTemplate == actual.entityTemplate &&
           expected.entityAppearance == actual.entityAppearance &&
           std::ranges::equal(expected.components, actual.components,
                              [](const auto& a, const auto& b) {
                                  return a.ordinal == b.ordinal && a.ownership == b.ownership &&
                                         a.descriptor == b.descriptor;
                              });
}

std::optional<LiveAssemblySnapshot> DesiredSnapshot(const ComponentBatch& batch)
{
    auto expected = batch.baseline;
    for (const auto& change : batch.changes) {
        auto& descriptor = expected.components[change.occurrence].descriptor;
        if (!descriptor.mesh) {
            return {};
        }

        SetValue(descriptor, change.desired);
    }

    return expected;
}

bool IsRestorable(const ComponentBatch& batch, const LiveAssemblySnapshot& actual)
{
    if (actual.components.size() != batch.baseline.components.size()) {
        return false;
    }

    auto expected = batch.baseline;
    for (const auto& change : batch.changes) {
        const auto& observed = actual.components[change.occurrence].descriptor;
        auto& original = expected.components[change.occurrence].descriptor;
        if (!observed.mesh || !original.mesh) {
            return false;
        }

        const auto value = ReadValue(observed, change.desired);
        if (value != ReadValue(original, change.desired) && value != change.desired) {
            return false;
        }

        SetValue(original, value);
    }

    return SameObservation(expected, actual);
}

enum class ComponentCall : std::uint8_t { Load, Refresh, Toggle };

const char* MethodName(ComponentCall call)
{
    switch (call) {
    case ComponentCall::Load:
        return "LoadAppearance";
    case ComponentCall::Refresh:
        return "RefreshAppearance";
    case ComponentCall::Toggle:
        return "Toggle";
    }

    return "";
}

ComponentCallStatus CheckCall(ComponentCall call, const RED4ext::CBaseFunction* method,
                              const RED4ext::rtti::IType* boolean)
{
    using enum ComponentCallStatus;
    const unsigned supplied = call == ComponentCall::Refresh ? 0U : 1U;

    if (!method || method->flags.isStatic || !boolean || boolean->GetSize() != sizeof(bool) ||
        method->params.Size() < supplied) {
        return Incompatible;
    }

    if (call == ComponentCall::Toggle
            ? method->returnType != nullptr
            : !method->returnType || method->returnType->type != boolean) {
        return Incompatible;
    }

    // Only trailing optional inputs can be omitted from the positional SDK call.
    for (unsigned index = 0; index < method->params.Size(); ++index) {
        const auto* parameter = method->params[index];

        if (!parameter || !parameter->type || parameter->flags.isOut ||
            (index < supplied ? parameter->type != boolean : !parameter->flags.isOptional)) {
            return Incompatible;
        }
    }

    return method->params.Size() == supplied ? Compatible : OptionalTail;
}

std::string DescribeCall(const RED4ext::CBaseFunction* method)
{
    if (!method) {
        return "missing method";
    }

    auto typeName = [](const RED4ext::CProperty* property) {
        const auto* name =
            property && property->type ? property->type->GetName().ToString() : nullptr;
        return name ? name : "?";
    };

    std::string signature = method->flags.isStatic ? "static (" : "(";

    for (unsigned index = 0; index < method->params.Size(); ++index) {
        const auto* parameter = method->params[index];

        if (index) {
            signature += ", ";
        }

        if (parameter && parameter->flags.isOptional) {
            signature += "opt ";
        }

        if (parameter && parameter->flags.isOut) {
            signature += "out ";
        }

        signature += typeName(parameter);
    }

    return signature + ") -> " + (method->returnType ? typeName(method->returnType) : "Void");
}

struct RefreshAccess {
    RED4ext::Handle<IComponent> component;
    RED4ext::CName* appearance;
    std::uint64_t* chunkMask;
    RED4ext::CBaseFunction* method;
    RED4ext::rtti::IType* boolean;
    RED4ext::rtti::IType* positionType = nullptr;
};

std::optional<RefreshAccess> GetRefreshAccess(NativeLiveAssembly& live,
                                              const ComponentChange& change,
                                              bool allowDisabledPreflight = false)
{
    const auto index = change.occurrence;
    const bool toggle = std::holds_alternative<bool>(change.desired);
    const bool mask = std::holds_alternative<std::uint64_t>(change.desired);
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return {};
    }

    const auto* entityType = Detail::CheckedClass<Entity>(*rtti);
    auto* owner = Detail::CheckedEntity(live.owner, entityType);
    auto* weapon = Detail::CheckedEntity(live.item, entityType);
    if (!owner || !weapon || owner->status != RED4ext::EntityStatus::Attached ||
        weapon->status != RED4ext::EntityStatus::Attached || index >= weapon->components.Size() ||
        owner->entityID != live.snapshot.identity.owner ||
        weapon->entityID != live.snapshot.identity.weapon) {
        return {};
    }

    auto handle = weapon->components[static_cast<std::uint32_t>(index)];
    auto* component = handle.GetPtr();
    const auto* type = component ? component->GetType() : nullptr;
    if (!type || component->owner != weapon ||
        (!toggle && !component->isEnabled && !allowDisabledPreflight)) {
        return {};
    }

    const Detail::ComponentDescriptorReader reader(*rtti);
    ComponentDescriptor descriptor;
    if (!reader.IsValid() ||
        !reader.Read(*component, descriptor, Detail::ComponentOwnerPolicy::ObserveLive) ||
        descriptor != live.snapshot.components[index].descriptor) {
        return {};
    }

    if (std::holds_alternative<LocalPositionBits>(change.desired)) {
        const auto rigid = Detail::ReadRigidComponent(live, index);
        auto* method = type->GetFunction("SetLocalPosition");
        auto* vector = rtti->GetType("Vector4");
        if (!rigid || !rigid->mesh || !descriptor.mesh ||
            rigid->mesh->path != descriptor.mesh->mesh || !method || method->flags.isStatic ||
            method->returnType || !vector || vector->GetSize() != sizeof(RED4ext::Vector4) ||
            method->params.Size() != 1 || !method->params[0] || method->params[0]->type != vector ||
            method->params[0]->flags.isOut) {
            return {};
        }

        return RefreshAccess{std::move(handle), nullptr, nullptr, method, nullptr, vector};
    }

    RED4ext::CName* appearance = nullptr;
    std::uint64_t* chunkMask = nullptr;
    if (type->IsA(reader.mesh) && type->GetSize() >= sizeof(MeshComponent)) {
        appearance = &static_cast<MeshComponent&>(*component).meshAppearance;
        chunkMask = &static_cast<MeshComponent&>(*component).chunkMask;
    } else if (type->IsA(reader.skinned) && type->GetSize() >= sizeof(SkinnedMeshComponent)) {
        appearance = &static_cast<SkinnedMeshComponent&>(*component).meshAppearance;
        chunkMask = &static_cast<SkinnedMeshComponent&>(*component).chunkMask;
    }

    const auto call = toggle ? ComponentCall::Toggle
                      : mask ? ComponentCall::Refresh
                             : ComponentCall::Load;
    auto* method = type->GetFunction(MethodName(call));
    auto* boolean = rtti->GetType("Bool");

    if (!appearance || !chunkMask ||
        CheckCall(call, method, boolean) == ComponentCallStatus::Incompatible) {
        return {};
    }

    return RefreshAccess{std::move(handle), appearance, chunkMask, method, boolean};
}

bool ReadObservation(const ComponentBatch& batch, const LifecycleToken& token,
                     NativeLiveAssemblyRead& read, ComponentWriteResult& result)
{
    read = Detail::ReadNativeLiveAssembly(batch.baseline.identity.context, token);
    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
        result.assemblyFailure = *failure;
        result.status = failure->error == LiveAssemblyError::Cancelled
                            ? Status::Cancelled
                            : Status::AssemblyUnavailable;
        return false;
    }

    return true;
}

bool SameResourceObservation(const LiveAssemblySnapshot& expected,
                             const LiveAssemblySnapshot& actual)
{
    return SameObservation(expected, actual) &&
           std::ranges::equal(
               expected.components, actual.components,
               [](const auto& a, const auto& b) { return a.id.unk00 == b.id.unk00; });
}

// A resource batch also witnesses the component itself, not just its owning item.
bool MatchesResourceWitness(const AssemblyLifetime* lifetime, NativeLiveAssembly& live)
{
    const auto* retained = Detail::AssemblyLifetimeAccess::Resource(lifetime);
    if (!retained) {
        return true;
    }

    const bool resources = std::ranges::all_of(retained->resources, [&](const auto& witness) {
        const auto exact = witness.component.Lock();
        if (witness.rigid) {
            const auto access = Detail::ReadRigidComponent(live, witness.occurrence);
            return access && exact && exact.GetPtr() == access->handle.GetPtr();
        }
        const auto access = Detail::ReadSkinnedComponent(live, witness.occurrence, true);
        return access && exact && exact.GetPtr() == access->handle.GetPtr() &&
               access->component->visibilityAnimationParam == witness.visibilityAnimationParam &&
               access->component->renderingPlaneAnimationParam ==
                   witness.renderingPlaneAnimationParam;
    });
    return resources && std::ranges::all_of(retained->descriptors, [&](const auto& witness) {
               const auto access = GetRefreshAccess(live, witness.change, true);
               const auto exact = witness.component.Lock();
               return access && exact && exact.GetPtr() == access->component.GetPtr();
           });
}

bool MatchesDescriptorWitness(const AssemblyLifetime* lifetime, NativeLiveAssembly& live)
{
    const auto* retained = Detail::AssemblyLifetimeAccess::Descriptors(lifetime);
    return !retained || std::ranges::all_of(*retained, [&](const auto& witness) {
        const auto access = GetRefreshAccess(live, witness.change, true);
        const auto exact = witness.component.Lock();
        return access && exact && exact.GetPtr() == access->component.GetPtr();
    });
}

bool SameWriteObservation(const LiveAssemblySnapshot& expected, const LiveAssemblySnapshot& actual,
                          const AssemblyLifetime* lifetime)
{
    if (const auto* witnesses = Detail::AssemblyLifetimeAccess::Descriptors(lifetime)) {
        for (const auto& witness : *witnesses) {
            if (!std::holds_alternative<LocalPositionBits>(witness.change.desired)) {
                continue;
            }

            const auto index = witness.change.occurrence;
            if (index >= expected.components.size() || index >= actual.components.size()) {
                return false;
            }
            const auto& before = expected.components[index].descriptor.placement;
            const auto& after = actual.components[index].descriptor.placement;
            if (!before || !after ||
                before->diagnosticVisualScale != after->diagnosticVisualScale) {
                return false;
            }
        }
    }

    return (Detail::AssemblyLifetimeAccess::Resource(lifetime) ||
            Detail::AssemblyLifetimeAccess::Descriptors(lifetime))
               ? SameResourceObservation(expected, actual)
               : SameObservation(expected, actual);
}

ComponentWriteResult WriteBatch(const ComponentBatch& batch, const LifecycleToken& token,
                                bool restore, AssemblyLifetime* capture,
                                const AssemblyLifetime* lifetime, bool retainDescriptors = false,
                                std::span<const std::size_t> isolatedPeers = {})
{
    ComponentWriteResult result{Status::InvalidBatch, 0, 0, {}};
    try {
        if (!ValidBatch(batch, isolatedPeers)) {
            return result;
        }

        if (token.stop_requested()) {
            result.status = Status::Cancelled;
            return result;
        }

        NativeLiveAssemblyRead read{LiveAssemblyFailure{}};
        if (!ReadObservation(batch, token, read, result)) {
            return result;
        }

        auto& initial = std::get<NativeLiveAssembly>(read);
        if (batch.localPositionTrial) {
            const auto index = batch.changes.front().occurrence;
            if ((!restore && (!capture || !retainDescriptors)) ||
                (restore && !Detail::AssemblyLifetimeAccess::Descriptors(lifetime))) {
                return result;
            }
            if (index >= initial.snapshot.components.size()) {
                result.status = Status::ObservationChanged;
                return result;
            }
            const auto& before = batch.baseline.components[index].descriptor.placement;
            const auto& after = initial.snapshot.components[index].descriptor.placement;
            if (!before || !after ||
                before->diagnosticVisualScale != after->diagnosticVisualScale) {
                result.status = Status::ObservationChanged;
                return result;
            }
        }

        if (!(restore ? IsRestorable(batch, initial.snapshot)
                      : SameWriteObservation(batch.baseline, initial.snapshot, lifetime)) ||
            !MatchesResourceWitness(lifetime, initial) ||
            !MatchesDescriptorWitness(lifetime, initial) ||
            (retainDescriptors && !SameResourceObservation(batch.baseline, initial.snapshot)) ||
            ((!isolatedPeers.empty() || Detail::AssemblyLifetimeAccess::Descriptors(lifetime) ||
              Detail::AssemblyLifetimeAccess::Resource(lifetime)) &&
             !std::ranges::equal(
                 batch.baseline.components, initial.snapshot.components,
                 [](const auto& a, const auto& b) { return a.id.unk00 == b.id.unk00; }))) {
            result.status = Status::ObservationChanged;
            return result;
        }

        // Order all material changes before masks, and all masks before disabling meshes.
        // On restore, independently verify each re-enable before invoking any refresh.
        std::vector<const ComponentChange*> ordered;
        ordered.reserve(batch.changes.size());
        for (const auto& change : batch.changes) {
            ordered.push_back(&change);
        }
        std::ranges::sort(ordered, {}, [](const auto* change) { return ChangeKey(*change); });
        if (restore) {
            std::ranges::reverse(ordered);
        }
        result.verifiedSteps.reserve(ordered.size());

        // Preflight all methods, including those currently disabled but scheduled for re-enable.
        std::vector<DescriptorWitness> witnesses;
        if (retainDescriptors) {
            witnesses.reserve(batch.changes.size() + isolatedPeers.size());
        }

        for (const auto& change : batch.changes) {
            const bool willEnable =
                restore && FindChange(batch, change.occurrence, ComponentValue{false}.index());
            const auto access = GetRefreshAccess(initial, change, willEnable);
            if (!access) {
                result.status = Status::RefreshUnavailable;
                return result;
            }

            if (retainDescriptors) {
                witnesses.push_back(
                    {change, RED4ext::WeakHandle<RED4ext::ent::IComponent>(access->component)});
            }
        }

        if (retainDescriptors) {
            for (const auto index : isolatedPeers) {
                const ComponentChange peer{index, false};
                const auto access = GetRefreshAccess(initial, peer);

                if (!access || std::ranges::any_of(witnesses, [&](const auto& witness) {
                        return witness.component.Lock().GetPtr() == access->component.GetPtr();
                    })) {
                    result.status = Status::ObservationChanged;
                    return result;
                }

                witnesses.push_back({peer, RED4ext::WeakHandle<IComponent>(access->component)});
            }
        }

        // Capture the exact checked item while its native-local strong handle is still alive.
        // Never bind a new witness during restoration or when a previously bound item differs.
        if ((capture && !Detail::AssemblyLifetimeAccess::Bind(*capture, initial.item)) ||
            !Detail::AssemblyLifetimeAccess::Matches(lifetime, initial.item)) {
            result.status = Status::ObservationChanged;
            return result;
        }

        if (retainDescriptors && capture) {
            Detail::AssemblyLifetimeAccess::RetainDescriptors(*capture, std::move(witnesses));
        }

        auto expected = initial.snapshot;
        for (const auto* entry : ordered) {
            const auto& change = *entry;
            if (token.stop_requested()) {
                result.status = Status::Cancelled;
                return result;
            }

            auto& current = std::get<NativeLiveAssembly>(read);
            auto& descriptor = expected.components[change.occurrence].descriptor;
            const auto& original = batch.baseline.components[change.occurrence].descriptor;
            if (!descriptor.mesh || !original.mesh) {
                result.status = Status::ObservationChanged;
                return result;
            }

            const auto desired = restore ? ReadValue(original, change.desired) : change.desired;
            if (ReadValue(descriptor, change.desired) == desired) {
                continue;
            }

            const auto access = GetRefreshAccess(current, change);
            if (!access || token.stop_requested()) {
                result.status =
                    token.stop_requested() ? Status::Cancelled : Status::ObservationChanged;
                return result;
            }

            // LTA uses only the validated public setter, not direct writes or mesh refresh.
            if (const auto* position = std::get_if<LocalPositionBits>(&desired)) {
                auto argument = PositionArgument(*position);
                if (!argument || !access->positionType) {
                    result.status = Status::RefreshUnavailable;
                    return result;
                }
                RED4ext::StackArgs_t args;
                alignas(16) RED4ext::Vector4 vector = *argument;
                args.emplace_back(access->positionType, &vector);
                ++result.attempted;
                if (!RED4ext::ExecuteFunction(access->component.GetPtr(), access->method, nullptr,
                                              args)) {
                    result.status = Status::RefreshFailed;
                    return result;
                }
            } else {
                // Prepare arguments before mutation; invoke only the method appropriate to the
                // field.
                const bool toggle = std::holds_alternative<bool>(desired);
                const bool mask = std::holds_alternative<std::uint64_t>(desired);
                bool argument = toggle ? std::get<bool>(desired) : true;
                bool methodResult = false;
                RED4ext::StackArgs_t args;
                if (!mask) {
                    args.emplace_back(access->boolean, &argument);
                }

                ++result.attempted;
                if (mask) {
                    *access->chunkMask = std::get<std::uint64_t>(desired);
                } else if (!toggle) {
                    *access->appearance = std::get<RED4ext::CName>(desired);
                }

                if (!RED4ext::ExecuteFunction(access->component.GetPtr(), access->method,
                                              toggle ? nullptr : &methodResult, args) ||
                    (!toggle && !methodResult)) {
                    result.status = Status::RefreshFailed;
                    return result;
                }
            }

            ++result.refreshed;
            SetValue(descriptor, desired);

            // Reacquire the slot and compare every captured field after each refresh; never
            // use the old component pointer across refresh or a later callback.
            if (!ReadObservation(batch, token, read, result)) {
                return result;
            }

            auto& refreshed = std::get<NativeLiveAssembly>(read);
            if (!Detail::AssemblyLifetimeAccess::Matches(lifetime, refreshed.item) ||
                !MatchesResourceWitness(lifetime, refreshed) ||
                !MatchesDescriptorWitness(lifetime, refreshed) ||
                !SameWriteObservation(expected, refreshed.snapshot, lifetime)) {
                result.status = Status::VerificationFailed;
                return result;
            }
            result.verifiedSteps.push_back(
                {change.occurrence, static_cast<ComponentProperty>(change.desired.index())});
        }

        result.status = Status::Verified;
    } catch (...) {
        result.status = Status::UnexpectedException;
    }

    return result;
}

enum class ResourceAction : std::uint8_t { Apply, Advance, Restore, VerifyApplied, VerifyRestored };

// Intermediate snapshots are derived from the immutable baseline, never adopted
// from live state. Resource application follows occurrence order; restoration reverses it.
LiveAssemblySnapshot ResourceSnapshot(const MeshResourceMutation& mutation, std::size_t prefix,
                                      bool restoring = false)
{
    auto snapshot = mutation.batch.baseline;
    for (std::size_t index = 0; index < prefix; ++index) {
        const auto& witness = mutation.resources[index];
        SetValue(snapshot.components[witness.occurrence].descriptor,
                 ComponentValue{witness.desiredPath});
    }

    if (restoring) {
        for (const auto& change : mutation.deferredRestoration) {
            SetValue(snapshot.components[change.occurrence].descriptor, change.desired);
        }
    }

    return snapshot;
}

bool IsResourceAppearance(const ComponentBatch& batch, const ComponentChange& change)
{
    return std::holds_alternative<RED4ext::CName>(change.desired) &&
           FindChange(batch, change.occurrence, ComponentValue{RED4ext::ResourcePath{}}.index());
}

ComponentBatch DescriptorStage(const MeshResourceMutation& mutation)
{
    ComponentBatch stage{ResourceSnapshot(mutation, mutation.resources.size()), {}};
    for (const auto& change : mutation.batch.changes) {
        if (!std::holds_alternative<RED4ext::ResourcePath>(change.desired)) {
            stage.changes.push_back(change);
        }
    }

    return stage;
}

// Retain only already-applied, explicitly requested appearance changes. IsRestorable
// has already checked that every observed value is either original or requested.
ComponentBatch EarlyRestorationStage(MeshResourceMutation& mutation,
                                     const LiveAssemblySnapshot& observed)
{
    mutation.deferredRestoration.clear();
    ComponentBatch stage{mutation.batch.baseline, {}};
    for (const auto& change : mutation.batch.changes) {
        if (IsResourceAppearance(mutation.batch, change)) {
            if (ReadValue(observed.components[change.occurrence].descriptor, change.desired) ==
                change.desired) {
                mutation.deferredRestoration.push_back(change);
            }
        } else if (!std::holds_alternative<RED4ext::ResourcePath>(change.desired)) {
            stage.changes.push_back(change);
        }
    }

    stage.baseline = ResourceSnapshot(mutation, mutation.resources.size(), true);
    return stage;
}

// The return fallback is authorized only by a retained, validated appearance change
// on this occurrence, never by an arbitrary live declaration.
std::optional<RED4ext::CName> DeferredAppearance(const MeshResourceMutation& mutation,
                                                 std::size_t occurrence)
{
    const auto entry =
        std::ranges::find(mutation.deferredRestoration, occurrence, &ComponentChange::occurrence);
    if (entry == mutation.deferredRestoration.end()) {
        return {};
    }

    return std::get<RED4ext::CName>(entry->desired);
}

// Only classify the current effective handle, never infer a renderer state from the
// authored descriptor or choose an alternative appearance ourselves. Plain skinned
// components expose both handles through the checked SDK contract.
void ObserveEffectiveAppearances(const ComponentBatch& batch, NativeLiveAssembly& live,
                                 ComponentWriteResult& result)
{
    using State = EffectiveAppearanceState;
    for (const auto& change : batch.changes) {
        if (std::ranges::any_of(result.effectiveAppearances, [&](const auto& value) {
                return value.occurrence == change.occurrence;
            })) {
            continue;
        }

        const auto& descriptor = live.snapshot.components[change.occurrence].descriptor;
        if (!descriptor.mesh) {
            continue;
        }

        auto& observation = result.effectiveAppearances.emplace_back(
            ComponentEffectiveAppearance{change.occurrence, descriptor.mesh->appearance, {}});
        if (!descriptor.enabled) {
            observation.state = State::Disabled;
            continue;
        }

        const auto access = Detail::ReadSkinnedComponent(live, change.occurrence);
        if (!access) {
            continue;
        }

        const auto& component = *access->component;
        if (component.appearanceHandle) {
            observation.effective = component.appearanceHandle->name;
        }

        if (!component.meshHandle) {
            continue;
        }

        if (component.meshHandle->path != descriptor.mesh->mesh) {
            observation.state = State::Inconsistent;
            continue;
        }

        if (!component.appearanceHandle) {
            continue;
        }

        if (!Detail::EffectiveAppearanceInCatalogue(component)) {
            observation.state = State::Inconsistent;
            continue;
        }

        if (observation.effective == observation.declared) {
            observation.state = State::Exact;
        } else if (!Detail::CatalogueContainsAppearance(*component.meshHandle,
                                                        observation.declared)) {
            observation.state = State::NativeFallback;
        } else {
            observation.state = State::Inconsistent;
        }
    }
}

bool EffectiveResource(const MeshResourceWitness& witness, NativeLiveAssembly& live,
                       const LiveAssemblySnapshot& expected, bool desired,
                       std::optional<RED4ext::CName> returningAppearance = {},
                       bool allowDisabledRecovery = false)
{
    if (witness.rigid) {
        const auto access = Detail::ReadRigidComponent(live, witness.occurrence);
        const auto& descriptor = expected.components[witness.occurrence].descriptor;
        const auto& retained = desired ? witness.desired : witness.original;
        return access && access->mesh && descriptor.mesh &&
               access->mesh->path == descriptor.mesh->mesh &&
               (!retained || retained.GetPtr() == access->mesh.GetPtr()) &&
               Detail::RigidCatalogueMatches(*access->mesh, descriptor.mesh->appearance);
    }
    const auto access = Detail::ReadSkinnedComponent(live, witness.occurrence, true);
    const auto& descriptor = expected.components[witness.occurrence].descriptor;
    const auto& handle = desired ? witness.desired : witness.original;
    if (!access || !descriptor.mesh) {
        return false;
    }

    const auto& component = *access->component;
    const auto declared = descriptor.mesh->appearance;
    if (component.mesh.path != descriptor.mesh->mesh || component.meshAppearance != declared) {
        return false;
    }

    // MGB3/AAC: a missing retained name may resolve to a valid catalogue handle
    // on either resource transition. An explicit selection on its intended mesh
    // and the fully restored baseline still require their exact effective name.
    const auto appearanceMatches = [&] {
        if (!component.appearanceHandle) {
            return false;
        }

        if (component.appearanceHandle->name == declared) {
            // A matching name is insufficient after a resource change: the old
            // appearance handle may still be attached (RFR).
            return Detail::EffectiveAppearanceInCatalogue(component) ||
                   (!desired && declared == witness.originalDeclaredAppearance &&
                    component.appearanceHandle.GetPtr() == witness.originalAppearance.GetPtr());
        }

        const bool applying = desired && declared == witness.originalDeclaredAppearance;
        const bool returning = !desired && returningAppearance == declared &&
                               declared != witness.originalDeclaredAppearance;
        return (applying || returning) && component.meshHandle &&
               !Detail::CatalogueContainsAppearance(*component.meshHandle, declared) &&
               Detail::EffectiveAppearanceInCatalogue(component);
    };

    const bool meshMatches = component.meshHandle &&
                             component.meshHandle->path == descriptor.mesh->mesh &&
                             (!handle || handle.GetPtr() == component.meshHandle.GetPtr());
    if (allowDisabledRecovery && !descriptor.enabled) {
        // Toggle(false) may release renderer resources. This permits recovery only.
        return (!component.meshHandle || meshMatches) &&
               (!component.appearanceHandle || appearanceMatches());
    }

    return meshMatches && appearanceMatches();
}

bool EffectiveResources(const MeshResourceMutation& mutation, NativeLiveAssembly& live,
                        const LiveAssemblySnapshot& expected, std::size_t prefix,
                        std::optional<std::size_t> skip = {}, bool allowDisabledRecovery = false,
                        bool returnIntermediate = false)
{
    for (std::size_t index = 0; index < mutation.resources.size(); ++index) {
        const auto& witness = mutation.resources[index];
        const auto returningAppearance =
            returnIntermediate ? DeferredAppearance(mutation, witness.occurrence) : std::nullopt;
        if (index != skip && !EffectiveResource(witness, live, expected, index < prefix,
                                                returningAppearance, allowDisabledRecovery)) {
            return false;
        }
    }

    return true;
}

void MarkPhase(MeshResourceMutation& mutation, ComponentWriteResult& result, Phase phase)
{
    mutation.phase = phase;
    result.phase = phase;
}

// Only the currently selected pending resource is submitted. The prefix is changed before
// invocation even if the return is unconfirmed: an attempted engine call must never be replayed.
void SubmitResource(MeshResourceMutation& mutation, NativeLiveAssembly& live,
                    const LifecycleToken& token, bool restore, ComponentWriteResult& result)
{
    const auto index = restore ? mutation.prefix - 1 : mutation.prefix;
    const auto& witness = mutation.resources[index];
    RED4ext::Handle<IComponent> handle;
    if (witness.rigid) {
        if (auto access = Detail::ReadRigidComponent(live, witness.occurrence)) {
            handle = std::move(access->handle);
        }
    } else if (auto access = Detail::ReadSkinnedComponent(live, witness.occurrence)) {
        handle = std::move(access->handle);
    }
    const auto method = handle ? Detail::FindMeshChangeMethod(*handle.GetPtr()) : std::nullopt;
    if (!method || token.stop_requested()) {
        result.status = token.stop_requested() ? Status::Cancelled : Status::RefreshUnavailable;
        return;
    }

    if (restore) {
        --mutation.prefix;
        MarkPhase(mutation, result, Phase::AwaitRestoreResource);
    } else {
        ++mutation.prefix;
        MarkPhase(mutation, result, Phase::AwaitApplyResource);
    }

    ++result.attempted;
    result.status = Detail::SubmitMeshChange(*handle.GetPtr(), *method,
                                             restore ? witness.original->path : witness.desiredPath)
                        ? Status::Pending
                        : Status::RefreshFailed;
}

void MergeStage(ComponentWriteResult& result, const ComponentWriteResult& stage)
{
    result.status = stage.status;
    result.attempted += stage.attempted;
    result.refreshed += stage.refreshed;
    result.assemblyFailure = stage.assemblyFailure;
    result.verifiedSteps.insert(result.verifiedSteps.end(), stage.verifiedSteps.begin(),
                                stage.verifiedSteps.end());
}

// Codeware owns the asynchronous engine jobs and weak refresh callback. We only own the
// native-local witness and resource handles. An observed mesh is not a job-system fence.
ComponentWriteResult RunResourceBatch(const ComponentBatch& batch, const LifecycleToken& token,
                                      ResourceAction action, AssemblyLifetime* capture,
                                      const AssemblyLifetime* lifetime)
{
    ComponentWriteResult result{Status::InvalidBatch, 0, 0, {}};
    try {
        if (!ValidBatch(batch) || !HasResourceChange(batch) || !lifetime) {
            return result;
        }

        auto* retained = Detail::AssemblyLifetimeAccess::Resource(lifetime);
        if (retained) {
            result.phase = retained->phase;
            if (!SameResourceObservation(batch.baseline, retained->batch.baseline) ||
                batch.changes != retained->batch.changes ||
                batch.rigidResourceTrial != retained->batch.rigidResourceTrial ||
                batch.allowRigidResources != retained->batch.allowRigidResources) {
                result.status = Status::ObservationChanged;
                return result;
            }
        }

        if (token.stop_requested()) {
            result.status = Status::Cancelled;
            return result;
        }

        NativeLiveAssemblyRead read{LiveAssemblyFailure{}};
        if (!ReadObservation(batch, token, read, result)) {
            return result;
        }

        auto& live = std::get<NativeLiveAssembly>(read);
        if (action == ResourceAction::Apply) {
            if (!capture || retained || !SameResourceObservation(batch.baseline, live.snapshot)) {
                result.status = Status::ObservationChanged;
                return result;
            }

            MeshResourceMutation mutation{batch, {}, {}};
            for (const auto& change : batch.changes) {
                if (const auto* path = std::get_if<RED4ext::ResourcePath>(&change.desired)) {
                    const auto& descriptor =
                        batch.baseline.components[change.occurrence].descriptor;
                    if (descriptor.type == RED4ext::CName(MeshComponent::NAME)) {
                        const auto access = Detail::ReadRigidComponent(live, change.occurrence);
                        if (!access || !access->mesh || !descriptor.mesh ||
                            access->mesh->path != descriptor.mesh->mesh ||
                            !Detail::RigidCatalogueMatches(*access->mesh,
                                                           descriptor.mesh->appearance) ||
                            !Detail::FindMeshChangeMethod(*access->handle.GetPtr())) {
                            result.status = Status::RefreshUnavailable;
                            return result;
                        }
                        mutation.resources.push_back(
                            {change.occurrence,
                             *path,
                             RED4ext::WeakHandle<IComponent>(access->handle),
                             access->mesh,
                             {},
                             descriptor.mesh->appearance,
                             {},
                             {},
                             {},
                             true});
                        continue;
                    }
                    const auto access = Detail::ReadSkinnedComponent(live, change.occurrence);
                    if (!access || !descriptor.mesh ||
                        !Detail::EffectiveMeshMatches(*access->component, descriptor.mesh->mesh,
                                                      descriptor.mesh->appearance) ||
                        !Detail::FindMeshChangeMethod(*access->component)) {
                        result.status = Status::RefreshUnavailable;
                        return result;
                    }

                    mutation.resources.push_back({change.occurrence,
                                                  *path,
                                                  RED4ext::WeakHandle<IComponent>(access->handle),
                                                  access->component->meshHandle,
                                                  access->component->appearanceHandle,
                                                  descriptor.mesh->appearance,
                                                  access->component->visibilityAnimationParam,
                                                  access->component->renderingPlaneAnimationParam,
                                                  {}});
                } else {
                    const auto access = GetRefreshAccess(live, change);
                    if (!access) {
                        result.status = Status::RefreshUnavailable;
                        return result;
                    }

                    if (std::ranges::none_of(mutation.descriptors, [&](const auto& witness) {
                            return witness.change.occurrence == change.occurrence;
                        })) {
                        mutation.descriptors.push_back(
                            {change, RED4ext::WeakHandle<IComponent>(access->component)});
                    }
                }
            }

            std::ranges::sort(mutation.resources, {}, &MeshResourceWitness::occurrence);
            if (token.stop_requested() ||
                !Detail::AssemblyLifetimeAccess::Bind(*capture, live.item)) {
                result.status =
                    token.stop_requested() ? Status::Cancelled : Status::ObservationChanged;
                return result;
            }

            Detail::AssemblyLifetimeAccess::RetainResource(*capture, std::move(mutation));
            retained = Detail::AssemblyLifetimeAccess::Resource(capture);
            SubmitResource(*retained, live, token, false, result);
            return result;
        }

        if (!retained || !Detail::AssemblyLifetimeAccess::Matches(lifetime, live.item) ||
            !MatchesResourceWitness(lifetime, live)) {
            result.status = Status::ObservationChanged;
            return result;
        }

        const auto size = retained->resources.size();
        const auto descriptors = DescriptorStage(*retained);
        const auto desired = DesiredSnapshot(batch);
        if (!desired) {
            return result;
        }

        const bool originalObserved = SameResourceObservation(batch.baseline, live.snapshot);
        const bool desiredObserved = SameResourceObservation(*desired, live.snapshot);
        const bool originalEffective =
            originalObserved && EffectiveResources(*retained, live, batch.baseline, 0);
        const bool desiredEffective =
            desiredObserved && EffectiveResources(*retained, live, *desired, size);

        const auto verified = [&] {
            for (const auto& entry : batch.changes) {
                result.verifiedSteps.push_back(
                    {entry.occurrence, static_cast<ComponentProperty>(entry.desired.index())});
            }
            ObserveEffectiveAppearances(batch, live, result);
            result.status = Status::Verified;
        };

        if (action == ResourceAction::VerifyApplied || action == ResourceAction::VerifyRestored) {
            const bool restoring = action == ResourceAction::VerifyRestored;
            if (retained->phase == (restoring ? Phase::Restored : Phase::Applied) &&
                (restoring ? originalEffective : desiredEffective)) {
                verified();
            } else {
                result.status = retained->phase == Phase::DescriptorFailure ||
                                        retained->phase == Phase::Applied ||
                                        retained->phase == Phase::Restored
                                    ? Status::VerificationFailed
                                    : Status::Pending;
            }

            return result;
        }

        if (action == ResourceAction::Restore) {
            if (retained->phase == Phase::Restored) {
                if (originalEffective) {
                    verified();
                } else {
                    result.status = Status::ObservationChanged;
                }
                return result;
            }

            if (retained->phase == Phase::AwaitApplyResource ||
                retained->phase == Phase::AwaitRestoreResource ||
                retained->phase == Phase::OriginalResourcesVerified ||
                retained->phase == Phase::AwaitRestoredAppearanceVerification) {
                result.status = Status::Pending;
                return result;
            }

            if (retained->prefix != size || !IsRestorable(descriptors, live.snapshot) ||
                !std::ranges::equal(
                    descriptors.baseline.components, live.snapshot.components,
                    [](const auto& a, const auto& b) { return a.id.unk00 == b.id.unk00; }) ||
                !EffectiveResources(*retained, live, live.snapshot, size, {}, true)) {
                result.status = Status::ObservationChanged;
                return result;
            }

            // Preflight resource methods even for components scheduled to be re-enabled.
            for (const auto& witness : retained->resources) {
                if (witness.rigid) {
                    const auto access = Detail::ReadRigidComponent(live, witness.occurrence);
                    if (!access || !Detail::FindMeshChangeMethod(*access->handle.GetPtr())) {
                        result.status = Status::RefreshUnavailable;
                        return result;
                    }
                    continue;
                }
                const auto access = Detail::ReadSkinnedComponent(live, witness.occurrence, true);
                if (!access || !Detail::FindMeshChangeMethod(*access->component)) {
                    result.status = Status::RefreshUnavailable;
                    return result;
                }
            }

            const auto early = EarlyRestorationStage(*retained, live.snapshot);
            // The original name must still be supported by its own mesh for the
            // terminal explicit restoration. The retained donor name may be absent.
            for (const auto& entry : retained->deferredRestoration) {
                const auto witness = std::ranges::find(retained->resources, entry.occurrence,
                                                       &MeshResourceWitness::occurrence);
                if (witness == retained->resources.end() || !witness->original ||
                    !Detail::CatalogueContainsAppearance(*witness->original,
                                                         witness->originalDeclaredAppearance)) {
                    result.status = Status::RefreshUnavailable;
                    return result;
                }
            }

            if (!early.changes.empty()) {
                MarkPhase(*retained, result, Phase::DescriptorFailure);
                MergeStage(result, WriteBatch(early, token, true, nullptr, lifetime));
                if (result.status != Status::Verified) {
                    return result;
                }
            }

            if (!ReadObservation(batch, token, read, result)) {
                return result;
            }

            auto& restoredLive = std::get<NativeLiveAssembly>(read);
            if (!Detail::AssemblyLifetimeAccess::Matches(lifetime, restoredLive.item) ||
                !MatchesResourceWitness(lifetime, restoredLive) ||
                !SameResourceObservation(early.baseline, restoredLive.snapshot) ||
                !EffectiveResources(*retained, restoredLive, early.baseline, size)) {
                result.status = Status::ObservationChanged;
                return result;
            }

            SubmitResource(*retained, restoredLive, token, true, result);
            return result;
        }

        switch (retained->phase) {
        case Phase::AwaitApplyResource:
        case Phase::AwaitRestoreResource: {
            const bool restoring = retained->phase == Phase::AwaitRestoreResource;
            const auto prefix = retained->prefix;
            if ((!restoring && prefix == 0) || (restoring && prefix >= size)) {
                return result;
            }

            const auto pending = restoring ? prefix : prefix - 1;
            const auto expected = ResourceSnapshot(*retained, prefix, restoring);
            const auto before =
                ResourceSnapshot(*retained, restoring ? prefix + 1 : prefix - 1, restoring);
            // The pending path can still be the original declared one, but every other
            // occurrence and descriptor must remain exactly as planned.
            const bool observed = SameResourceObservation(expected, live.snapshot);
            if ((!observed && !SameResourceObservation(before, live.snapshot)) ||
                !EffectiveResources(*retained, live, expected, prefix, pending, false, restoring)) {
                result.status = Status::ObservationChanged;
                return result;
            }

            auto& witness = retained->resources[pending];
            const auto returningAppearance =
                restoring ? DeferredAppearance(*retained, witness.occurrence) : std::nullopt;
            if (!observed ||
                !EffectiveResource(witness, live, expected, !restoring, returningAppearance)) {
                result.status = Status::Pending;
                return result;
            }

            if (!restoring) {
                if (witness.rigid) {
                    const auto access = Detail::ReadRigidComponent(live, witness.occurrence);
                    if (!access || !access->mesh) {
                        result.status = Status::ObservationChanged;
                        return result;
                    }
                    witness.desired = access->mesh;
                } else {
                    const auto access = Detail::ReadSkinnedComponent(live, witness.occurrence);
                    if (!access) {
                        result.status = Status::ObservationChanged;
                        return result;
                    }
                    witness.desired = access->component->meshHandle;
                }
            }

            result.verifiedSteps.push_back({witness.occurrence, ComponentProperty::MeshResource});
            if (restoring ? prefix > 0 : prefix < size) {
                SubmitResource(*retained, live, token, restoring, result);
                return result;
            }

            if (restoring && !retained->deferredRestoration.empty()) {
                MarkPhase(*retained, result, Phase::OriginalResourcesVerified);
                result.status = Status::Pending;
                return result;
            }

            if (restoring || descriptors.changes.empty()) {
                MarkPhase(*retained, result, restoring ? Phase::Restored : Phase::Applied);
                result.verifiedSteps.clear();
                verified();
                return result;
            }

            // Each explicit name must exist on its own mesh. Cross-catalogue
            // membership is not required: AAC observes native fallback while the
            // donor-only declared name survives the return-resource transition.
            for (const auto& entry : descriptors.changes) {
                const auto* appearance = std::get_if<RED4ext::CName>(&entry.desired);
                if (!appearance || !IsResourceAppearance(batch, entry)) {
                    continue;
                }

                const auto access = Detail::ReadSkinnedComponent(live, entry.occurrence);
                const auto witness = std::ranges::find(retained->resources, entry.occurrence,
                                                       &MeshResourceWitness::occurrence);
                if (!access || !access->component->meshHandle ||
                    witness == retained->resources.end() || !witness->original ||
                    !Detail::CatalogueContainsAppearance(*access->component->meshHandle,
                                                         *appearance) ||
                    !Detail::CatalogueContainsAppearance(*witness->original,
                                                         witness->originalDeclaredAppearance)) {
                    MarkPhase(*retained, result, Phase::DescriptorFailure);
                    result.status = Status::RefreshUnavailable;
                    return result;
                }
            }

            MarkPhase(*retained, result, Phase::DescriptorFailure);
            MergeStage(result, WriteBatch(descriptors, token, false, nullptr, lifetime));
            if (result.status == Status::Verified) {
                MarkPhase(*retained, result, Phase::AwaitDescriptorVerification);
                result.status = Status::Pending;
            }

            return result;
        }

        case Phase::AwaitDescriptorVerification:
            if (!desiredEffective) {
                result.status = desiredObserved ? Status::Pending : Status::VerificationFailed;
                return result;
            }

            MarkPhase(*retained, result, Phase::Applied);
            verified();
            return result;

        case Phase::Applied:
            if (desiredEffective) {
                verified();
            } else {
                result.status = Status::VerificationFailed;
            }
            return result;

        case Phase::OriginalResourcesVerified: {
            const auto expected = ResourceSnapshot(*retained, 0, true);
            if (!SameResourceObservation(expected, live.snapshot) ||
                !EffectiveResources(*retained, live, expected, 0, {}, false, true)) {
                result.status = Status::ObservationChanged;
                return result;
            }

            const ComponentBatch deferred{batch.baseline, retained->deferredRestoration};
            // An attempted descriptor restoration is not replayed. A later advance is
            // read-only, even if a refresh returned an uncertain result.
            MarkPhase(*retained, result, Phase::AwaitRestoredAppearanceVerification);
            MergeStage(result, WriteBatch(deferred, token, true, nullptr, lifetime));
            if (result.status == Status::Verified) {
                result.status = Status::Pending;
            }

            return result;
        }

        case Phase::AwaitRestoredAppearanceVerification:
            if (!originalEffective) {
                result.status = originalObserved ? Status::Pending : Status::VerificationFailed;
                return result;
            }

            MarkPhase(*retained, result, Phase::Restored);
            verified();
            return result;

        case Phase::Restored:
            if (originalEffective) {
                verified();
            } else {
                result.status = Status::VerificationFailed;
            }
            return result;

        case Phase::DescriptorFailure:
            result.status = Status::VerificationFailed;
            return result;

        case Phase::None:
            return result;
        }
    } catch (...) {
        result.status = Status::UnexpectedException;
    }

    return result;
}

} // namespace

std::vector<ComponentCallFinding> CheckComponentCalls()
{
    std::vector<ComponentCallFinding> findings;
    auto* rtti = RED4ext::CRTTISystem::Get();
    auto* boolean = rtti ? rtti->GetType("Bool") : nullptr;

    if (!boolean || boolean->GetSize() != sizeof(bool)) {
        return {{ComponentCallStatus::Incompatible, "RTTI", "Bool", "missing or invalid type"}};
    }

    for (const auto* name : {MeshComponent::NAME, SkinnedMeshComponent::NAME}) {
        const auto* type = rtti->GetClass(name);

        if (!type) {
            findings.push_back({ComponentCallStatus::Incompatible, name, "class", "missing"});
            continue;
        }

        if (type->GetName() == RED4ext::CName(SkinnedMeshComponent::NAME) &&
            !Detail::FindMeshChangeMethod(type)) {
            findings.push_back({ComponentCallStatus::Incompatible, name,
                                "ChangeResource(ResRef, Bool) -> Bool",
                                DescribeCall(type->GetFunction("ChangeResource"))});
        }

        for (auto call : {ComponentCall::Load, ComponentCall::Refresh, ComponentCall::Toggle}) {
            const auto* method = type->GetFunction(MethodName(call));
            const auto status = CheckCall(call, method, boolean);

            if (status != ComponentCallStatus::Compatible) {
                std::string expected = MethodName(call);
                expected += call == ComponentCall::Refresh ? "()" : "(Bool)";
                expected += call == ComponentCall::Toggle ? " -> Void" : " -> Bool";
                findings.push_back({status, name, std::move(expected), DescribeCall(method)});
            }
        }
    }

    return findings;
}

PreviewLoaderInspection InspectPreviewLoaderCapabilities()
{
    PreviewLoaderInspection result;
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return result;
    }

    result.available = true;
    // [Temporary] SDK-known loader/listener roots, observed script entry points, and
    // declarative preset payloads. This is a declaration census, not a production registry.
    constexpr const char* namedRoots[] = {
        RED4ext::ent::AppearanceProxyMeshComponent::NAME,
        RED4ext::ent::VisualControllerComponent::NAME,
        RED4ext::ent::VisualControllerDependency::NAME,
        "appearanceCookedAppearanceData",
        "EntityBuilderEvent",
        "EntityBuilderWrapper",
        "EntityBuilderTemplateWrapper",
        "EntityBuilderAppearanceWrapper",
        "entEntityParametersStorage",
        "appearanceAppearanceDefinition",
        "gameweaponObject",
        "gameItemData",
        "gameuiIUIObjectsLoaderSystem",
        "gameuiUIObjectsLoaderSystem",
        "gameuiIUIObjectsLoaderSystemListener",
        "UIObjectsLoaderSystemListener",
        "itempreviewUIObjectsLoaderSystemListener",
        "puppetpreviewPuppetPreview_UIObjectsLoaderSystemListener",
        "gameuiItemPreviewGameController",
        "gameuiPreviewGameController",
        "gameuiBaseGarmentItemPreviewGameController",
        "gameuiWardrobeSetPreviewGameController",
        "InventoryItemPreviewData",
        "ItemPreviewHelper",
        "ScriptGameInstance",
        "gameVisualTagsAppearanceNamesPreset",
        "gameVisualTagsAppearanceNamesPreset_Entity",
        "gameVisualTagsAppearanceNamesPreset_TagsAppearances",
        "gameAppearanceNameVisualTagsPreset",
        "gameAppearanceNameVisualTagsPreset_Entity",
        "gameAppearanceNameVisualTagsPreset_AppearanceTags",
        "gameEntityTemplateDefaultAppearancePreset",
        "gameDefaultAppearancePreset_Entity",
        "gameEntityTemplateToAppearancesAndColorVariantsMap",
        "gameEntityToAppearancesAndColorVariantsMapEntry",
        "gameEntityAppearanceColorVariantsArray"};
    constexpr std::size_t maximumClasses = 128;
    constexpr std::size_t maximumDeclarations = 3072;
    constexpr std::uint32_t maximumMetadataScan = 100000;
    constexpr std::size_t maximumDiscoveredTypes = 48;
    constexpr std::size_t maximumGlobalMatches = 128;
    std::vector<std::string> roots(std::begin(namedRoots), std::end(namedRoots));
    std::size_t declarations = 0;
    std::vector<const RED4ext::CClass*> visited;
    const auto nameText = [](RED4ext::CName name) -> std::string {
        if (const auto* text = name.ToString(); text && *text) {
            return text;
        }

        return std::to_string(name.hash);
    };
    const auto classText = [&](const RED4ext::CClass* type) -> std::string {
        return type ? nameText(type->GetName()) : "n/a";
    };
    const auto lower = [](std::string value) {
        std::ranges::transform(value, value.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        return value;
    };
    const auto contains = [](const std::string& value, const char* text) {
        return value.find(text) != std::string::npos;
    };
    const auto relevantName = [&](const std::string& value) {
        const auto name = lower(value);
        return contains(name, "appearancerequest") || contains(name, "appearancechange") ||
               contains(name, "itemappearance") || contains(name, "itemassembly") ||
               contains(name, "appearanceproxy") || contains(name, "visualcontroller") ||
               contains(name, "uiobjectsloader") || contains(name, "itempreview") ||
               contains(name, "puppetpreview") || contains(name, "previewrequest") ||
               contains(name, "previewresult") || contains(name, "visualtagsappearance") ||
               contains(name, "appearancenamevisualtags") ||
               contains(name, "entitytemplatedefaultappearance") ||
               contains(name, "entitytemplatetoappearances");
    };

    // Discover related names from public RTTI metadata, never from item/asset catalogues.
    RED4ext::DynArray<RED4ext::rtti::IType*> nativeTypes;
    rtti->GetNativeTypes(nativeTypes);
    result.nativeTypes = nativeTypes.Size();
    for (std::uint32_t index = 0; index < nativeTypes.Size() && index < maximumMetadataScan;
         ++index) {
        ++result.nativeTypesScanned;
        const auto* type = nativeTypes[index];
        if (!type || type->GetType() != RED4ext::rtti::ERTTIType::Class) {
            continue;
        }

        auto name = nameText(type->GetName());
        if (!relevantName(name) || std::ranges::find(roots, name) != roots.end()) {
            continue;
        }

        if (roots.size() - std::size(namedRoots) >= maximumDiscoveredTypes) {
            result.truncated = true;
            break;
        }

        roots.push_back(std::move(name));
    }

    result.truncated |= result.nativeTypesScanned < result.nativeTypes;

    // Follow only one hop from loader/listener declarations, not from arbitrary
    // preview UI classes. Unwrap public RTTI array/handle types, never instance data.
    const auto discoveredEnd = roots.size();
    constexpr std::size_t maximumReferencedTypes = 32;
    const auto captureReference = [&](const RED4ext::rtti::IType* type) {
        using Kind = RED4ext::rtti::ERTTIType;
        for (std::size_t depth = 0; type && depth < 8; ++depth) {
            switch (type->GetType()) {
            case Kind::Class: {
                auto name = nameText(type->GetName());
                if (std::ranges::find(roots, name) == roots.end()) {
                    if (roots.size() - discoveredEnd >= maximumReferencedTypes) {
                        result.truncated = true;
                    } else {
                        roots.push_back(std::move(name));
                    }
                }
                return;
            }
            case Kind::Array:
            case Kind::StaticArray:
            case Kind::NativeArray:
                type = static_cast<const RED4ext::CRTTIBaseArrayType*>(type)->GetInnerType();
                break;
            case Kind::Handle:
                type = static_cast<const RED4ext::CRTTIHandleType*>(type)->GetInnerType();
                break;
            case Kind::WeakHandle:
                type = static_cast<const RED4ext::CRTTIWeakHandleType*>(type)->GetInnerType();
                break;
            default:
                return;
            }
        }
        result.truncated |= type != nullptr;
    };
    for (std::size_t index = 0; index < discoveredEnd; ++index) {
        if (!contains(lower(roots[index]), "uiobjectsloader")) {
            continue;
        }
        const auto* type = rtti->GetClass(RED4ext::CName(roots[index].c_str()));
        if (!type) {
            continue;
        }
        const auto inspectMethodTypes = [&](const RED4ext::CClassFunction* method) {
            if (!method) {
                return;
            }
            if (method->returnType) {
                captureReference(method->returnType->type);
            }
            for (const auto* parameter : method->params) {
                if (parameter) {
                    captureReference(parameter->type);
                }
            }
        };
        for (const auto* method : type->funcs) {
            inspectMethodTypes(method);
        }
        for (const auto* method : type->staticFuncs) {
            inspectMethodTypes(method);
        }
        for (const auto* property : type->props) {
            if (property) {
                captureReference(property->type);
            }
        }
        for (const auto* property : type->overriddenProps) {
            if (property) {
                captureReference(property->type);
            }
        }
    }

    const auto describeMethod = [&](const RED4ext::CBaseFunction& method, std::string declaring) {
        std::string parameters;
        for (const auto* parameter : method.params) {
            if (!parameters.empty()) {
                parameters += ", ";
            }

            parameters += parameter ? nameText(parameter->name) : "?";
        }

        const auto& flags = method.flags;
        return CompositionMethodDeclaration{
            nameText(method.shortName), nameText(method.fullName), std::move(declaring),
            DescribeCall(&method),      std::move(parameters),     flags.isNative != 0,
            flags.isStatic != 0,        flags.isPublic != 0,       flags.isProtected != 0,
            flags.isPrivate != 0,       flags.isEvent != 0,        flags.isConst != 0};
    };

    // Global script helpers may provide a loader boundary absent from class methods.
    RED4ext::DynArray<RED4ext::CBaseFunction*> globals;
    rtti->GetGlobalFunctions(globals);
    result.globalFunctions = globals.Size();
    for (std::uint32_t index = 0; index < globals.Size() && index < maximumMetadataScan; ++index) {
        ++result.globalFunctionsScanned;
        const auto* method = globals[index];
        if (!method) {
            continue;
        }

        const auto fullName = nameText(method->fullName);
        if (!relevantName(fullName)) {
            continue;
        }

        if (result.globals.size() >= maximumGlobalMatches) {
            result.truncated = true;
            break;
        }

        result.globals.push_back(describeMethod(*method, "global"));
    }

    result.truncated |= result.globalFunctionsScanned < result.globalFunctions;
    // [Temporary] ATS2 limits the large weapon ancestry to relevant names and types.
    const auto assemblyMember = [&](const std::string& value) {
        const auto text = lower(value);
        return contains(text, "appearance") || contains(text, "assembl") ||
               contains(text, "itemdata") || contains(text, "itemid") ||
               contains(text, "visualtag") || contains(text, "entitybuilder");
    };
    const auto canCapture = [&] {
        if (declarations >= maximumDeclarations) {
            result.truncated = true;
            return false;
        }

        ++declarations;
        return true;
    };
    for (std::size_t index = 0; index < roots.size(); ++index) {
        const auto& name = roots[index];
        const auto* type = rtti->GetClass(RED4ext::CName(name.c_str()));
        result.targets.push_back({name, type != nullptr, classText(type),
                                  index < std::size(namedRoots)
                                      ? "named"
                                      : (index < discoveredEnd ? "native-type-discovery"
                                                               : "loader-declaration-reference")});
        if (!type) {
            continue;
        }

        for (auto* current = type; current; current = current->parent) {
            if (std::ranges::find(visited, current) != visited.end()) {
                break;
            }

            if (visited.size() >= maximumClasses) {
                result.truncated = true;
                break;
            }

            visited.push_back(current);
            auto& info = result.classes.emplace_back(CompositionClassDeclaration{
                classText(current),
                classText(current->parent),
                current->flags.isNative != 0,
                current->flags.isAbstract != 0,
                static_cast<std::size_t>(current->funcs.Size()) + current->staticFuncs.Size(),
                static_cast<std::size_t>(current->props.Size()) + current->overriddenProps.Size(),
                {},
                {}});
            const bool assemblyOnly = name == "gameweaponObject" || name == "gameItemData";
            const auto captureMethod = [&](const RED4ext::CClassFunction* method) {
                if (!method) {
                    ++result.missingDeclarations;
                    return;
                }

                auto declaration = describeMethod(*method, classText(method->parent));

                if (!assemblyOnly || assemblyMember(declaration.fullName) ||
                    assemblyMember(declaration.signature)) {
                    info.methods.push_back(std::move(declaration));
                }
            };
            for (const auto* method : current->funcs) {
                if (!canCapture()) {
                    break;
                }

                captureMethod(method);
            }
            for (const auto* method : current->staticFuncs) {
                if (!canCapture()) {
                    break;
                }

                captureMethod(method);
            }

            const auto captureProperty = [&](const RED4ext::CProperty* property) {
                if (!property) {
                    ++result.missingDeclarations;
                    return;
                }

                if (assemblyOnly && !assemblyMember(nameText(property->name)) &&
                    (!property->type || !assemblyMember(nameText(property->type->GetName())))) {
                    return;
                }

                const auto& flags = property->flags;
                info.properties.push_back(
                    {nameText(property->name),
                     property->type ? nameText(property->type->GetName()) : "n/a",
                     classText(property->parent), flags.isScripted != 0, flags.isPublic != 0,
                     flags.isProtected != 0, flags.isPrivate != 0, flags.notSerializable != 0,
                     flags.isOverriding != 0});
            };
            for (const auto* property : current->props) {
                if (!canCapture()) {
                    break;
                }

                captureProperty(property);
            }
            for (const auto* property : current->overriddenProps) {
                if (!canCapture()) {
                    break;
                }

                captureProperty(property);
            }
        }
    }

    return result;
}

VisualDependencyMatches
VisualControllerObservation::Compare(const VisualDependency& row,
                                     const LiveAssemblySnapshot& assembly,
                                     const std::vector<LiveMeshResourceObservation>& proxies) const
{
    VisualDependencyMatches result;
    for (const auto& other : dependencies) {
        if (row.component == other.component && row.mesh == other.mesh &&
            row.appearance == other.appearance) {
            ++result.multiplicity;
        }
    }

    for (std::size_t i = 0; i < assembly.components.size(); ++i) {
        const auto& occurrence = assembly.components[i];
        const auto& descriptor = occurrence.descriptor;
        if (!descriptor.mesh || descriptor.name != row.component ||
            std::ranges::any_of(proxies, [&](const auto& proxy) {
                return proxy.occurrence == occurrence.ordinal;
            })) {
            continue;
        }

        ++result.names;
        if (descriptor.mesh->mesh != row.mesh) {
            continue;
        }

        ++result.paths;
        if (descriptor.mesh->appearance == row.appearance) {
            result.exact.push_back(i);
        }
    }

    return result;
}

LiveMeshResourceRead InspectLiveMeshResources(ItemOwnerContext context, MeshInspection selection,
                                              const LifecycleToken& token,
                                              const LiveAssemblySnapshot* expected)
{
    auto read = Detail::ReadNativeLiveAssembly(context, token);
    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
        return *failure;
    }

    auto& live = std::get<NativeLiveAssembly>(read);
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return LiveAssemblyFailure{LiveAssemblyError::EngineUnavailable, {}, {}};
    }

    auto* entity = Detail::CheckedEntity(live.item, Detail::CheckedClass<Entity>(*rtti));
    const auto* rigid = Detail::CheckedClass<MeshComponent>(*rtti);
    const auto* skinned = Detail::CheckedClass<SkinnedMeshComponent>(*rtti);
    const auto* meshType = Detail::CheckedClass<RED4ext::CMesh>(*rtti);
    const Detail::ComponentDescriptorReader reader(*rtti);
    if (!entity || !rigid || !skinned || !meshType || !reader.IsValid()) {
        return LiveAssemblyFailure{LiveAssemblyError::InvalidComponent, {}, {}};
    }

    using Proxy = RED4ext::ent::AppearanceProxyMeshComponent;
    using Controller = RED4ext::ent::VisualControllerComponent;
    const bool inspectProxies = selection == MeshInspection::AppearanceProxies;
    const auto* proxy = inspectProxies ? Detail::CheckedClass<Proxy>(*rtti) : nullptr;
    const auto* controller = inspectProxies ? Detail::CheckedClass<Controller>(*rtti) : nullptr;

    using ReadStatus = MeshResourceReadStatus;
    LiveMeshResourceInspection result{live.snapshot.identity, {}, live.snapshot.entityAppearance};

    for (const auto& occurrence : live.snapshot.components) {
        if (token.stop_requested()) {
            return LiveAssemblyFailure{LiveAssemblyError::Cancelled, {}, {}};
        }

        const auto& descriptor = occurrence.descriptor;

        if (inspectProxies && descriptor.type == RED4ext::CName(Controller::NAME)) {
            if (!controller || entity->status != RED4ext::EntityStatus::Attached ||
                entity->entityID != live.snapshot.identity.weapon ||
                entity->components.Size() != live.snapshot.components.size() ||
                occurrence.ordinal >= entity->components.Size() ||
                occurrence.ownership != ComponentOwnership::Assembly) {
                return LiveAssemblyFailure{
                    LiveAssemblyError::InvalidComponent, {}, occurrence.ordinal};
            }

            const auto handle = entity->components[occurrence.ordinal];
            if (!handle || handle->GetType() != controller || handle->owner != entity ||
                handle->id.unk00 != occurrence.id.unk00) {
                return LiveAssemblyFailure{
                    LiveAssemblyError::ChangedDuringRead, {}, occurrence.ordinal};
            }

            const auto& visual = static_cast<const Controller&>(*handle);
            const auto& dependencies = visual.appearanceDependency;
            constexpr std::size_t maximumDependencies = 256;

            if (dependencies.Size() > maximumDependencies) {
                return LiveAssemblyFailure{
                    LiveAssemblyError::LimitExceeded, {}, occurrence.ordinal};
            }

            VisualControllerObservation observation{occurrence,
                                                    visual.meshProxy.path,
                                                    visual.cookedAppearanceData.path,
                                                    visual.meshProxy.IsLoaded(),
                                                    {}};

            for (const auto& dependency : dependencies) {
                observation.dependencies.push_back(
                    {dependency.componentName, dependency.mesh.path, dependency.appearanceName});
            }

            result.controllers.push_back(std::move(observation));
            continue;
        }

        if (inspectProxies && descriptor.type != RED4ext::CName(Proxy::NAME)) {
            continue;
        }

        if (!descriptor.mesh) {
            if (inspectProxies) {
                return LiveAssemblyFailure{
                    LiveAssemblyError::InvalidComponent, {}, occurrence.ordinal};
            }

            continue;
        }

        auto& observation = result.meshes.emplace_back();

        if (inspectProxies) {
            observation.proxy = occurrence;
        }

        observation.occurrence = occurrence.ordinal;
        observation.name = descriptor.name;
        observation.type = descriptor.type;
        observation.skinned = descriptor.type == skinned->GetName();
        observation.enabled = descriptor.enabled;
        observation.declaredResource = descriptor.mesh->mesh;
        observation.declaredAppearance = descriptor.mesh->appearance;

        if (inspectProxies
                ? !proxy
                : (descriptor.type != rigid->GetName() && descriptor.type != skinned->GetName())) {
            observation.status = ReadStatus::UnsupportedClass;
            continue;
        }

        if (entity->status != RED4ext::EntityStatus::Attached ||
            entity->entityID != live.snapshot.identity.weapon ||
            entity->components.Size() != live.snapshot.components.size() ||
            occurrence.ordinal >= entity->components.Size() ||
            occurrence.ownership != ComponentOwnership::Assembly) {
            continue;
        }

        const auto handle = entity->components[occurrence.ordinal];
        auto* component = handle.GetPtr();
        auto* type = component ? component->GetType() : nullptr;
        ComponentDescriptor checked;
        if (!component ||
            type != (inspectProxies ? proxy : (observation.skinned ? skinned : rigid)) ||
            component->owner != entity || component->id.unk00 != occurrence.id.unk00 ||
            !reader.Read(*component, checked, Detail::ComponentOwnerPolicy::ObserveLive) ||
            checked != descriptor) {
            continue;
        }

        const auto* property = type->GetProperty(RED4ext::CName("meshResource"));
        if (!property) {
            observation.status = ReadStatus::MissingProperty;
            continue;
        }

        const auto* checkedHandle = Detail::ReflectedMeshHandle(*component, meshType);
        if (!checkedHandle) {
            observation.status = ReadStatus::IncompatibleProperty;
            continue;
        }
        const auto& reflected = *checkedHandle;
        const auto* skin =
            observation.skinned ? static_cast<SkinnedMeshComponent*>(component) : nullptr;
        if (skin) {
            observation.typedHandleMatches = reflected.GetPtr() == skin->meshHandle.GetPtr();
            if (!*observation.typedHandleMatches) {
                observation.status = ReadStatus::ControlMismatch;
                continue;
            }

            if (skin->appearanceHandle) {
                observation.typedAppearance = skin->appearanceHandle->name;
            }
        }

        if (!reflected) {
            observation.status = ReadStatus::MissingHandle;
            continue;
        }

        if (reflected.GetPtr()->GetType() != meshType) {
            observation.status = ReadStatus::InvalidResource;
            continue;
        }

        observation.observedResource = reflected->path;
        const auto resource = Detail::CaptureMeshResource(*reflected);
        if (!resource) {
            observation.status = ReadStatus::CatalogueLimit;
            continue;
        }

        observation.nullAppearances = resource->nullAppearances;
        for (const auto& appearance : resource->appearances) {
            observation.catalogue.push_back(appearance.name);
        }

        if (skin && skin->appearanceHandle) {
            observation.typedAppearanceInCatalogue = Detail::EffectiveAppearanceInCatalogue(*skin);
        }

        observation.status = ReadStatus::Observed;
    }

    // Reacquire the slot and compare value descriptors after the observation. No handle escapes.
    auto finalRead = Detail::ReadNativeLiveAssembly(context, token);
    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&finalRead)) {
        return *failure;
    }

    const auto& final = std::get<NativeLiveAssembly>(finalRead);
    const auto unchanged = [&](const LiveAssemblySnapshot& snapshot) {
        return snapshot.identity == live.snapshot.identity &&
               snapshot.entityTemplate == live.snapshot.entityTemplate &&
               snapshot.entityAppearance == live.snapshot.entityAppearance &&
               std::ranges::equal(live.snapshot.components, snapshot.components,
                                  [](const auto& first, const auto& second) {
                                      return first.ordinal == second.ordinal &&
                                             first.id.unk00 == second.id.unk00 &&
                                             first.ownership == second.ownership &&
                                             first.descriptor == second.descriptor;
                                  });
    };

    if (final.item.GetPtr() != live.item.GetPtr() || !unchanged(final.snapshot) ||
        (expected && !unchanged(*expected))) {
        return LiveAssemblyFailure{LiveAssemblyError::ChangedDuringRead, {}, {}};
    }

    return result;
}

DuplicateMeshRead InspectDuplicateMeshes(const ResolvedLiveAppearance& live,
                                         const LifecycleToken& token)
{
    const auto& assembly = live.assembly;
    if (assembly.identity.context != ItemOwnerContext::InventoryPreview) {
        return LiveAssemblyFailure{LiveAssemblyError::InvalidContext, {}, {}};
    }

    const auto read = InspectLiveMeshResources(assembly.identity.context,
                                               MeshInspection::AppearanceProxies, token, &assembly);
    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
        return *failure;
    }

    const auto& inspection = std::get<LiveMeshResourceInspection>(read);
    std::vector<DuplicateMeshPair> pairs;
    if (inspection.controllers.size() != 1 || !live.composition) {
        return pairs;
    }

    const auto& controller = inspection.controllers.front();
    const auto& source = controller.component.descriptor;
    if (!source.enabled || source.appearancePath.IsEmpty() || source.appearanceName.IsNone()) {
        return pairs;
    }

    // The preview root may also occur as an installed Receiver. Require a root candidate
    // on the controller side and a single installed-part candidate on the other side.
    const auto hasRole = [&](std::size_t index, bool weapon) {
        const auto& component = assembly.components[index];
        const auto& descriptor = component.descriptor;
        if (!descriptor.enabled || component.ownership != ComponentOwnership::Assembly ||
            descriptor.appearancePath.IsEmpty() || descriptor.appearanceName.IsNone() ||
            (descriptor.appearancePath == source.appearancePath) != weapon ||
            (weapon && descriptor.appearanceName != source.appearanceName)) {
            return false;
        }

        for (const auto& group : live.groups) {
            if (group.provider != descriptor.appearancePath ||
                group.definition != descriptor.appearanceName ||
                (!weapon && group.logicalCandidates.size() != 1)) {
                continue;
            }

            return std::ranges::any_of(group.logicalCandidates, [&](std::size_t candidate) {
                return candidate < live.logical.size() &&
                       live.logical[candidate].partIndex.has_value() != weapon;
            });
        }

        return false;
    };

    for (const auto& row : controller.dependencies) {
        if (row.component.IsNone() || row.mesh.IsEmpty() || row.appearance.IsNone() ||
            std::ranges::count(controller.dependencies, row.component,
                               &VisualDependency::component) != 1) {
            continue;
        }

        const auto matches = controller.Compare(row, assembly, inspection.meshes);
        if (matches.names != 2 || matches.exact.size() != 2) {
            continue;
        }

        auto weapon = matches.exact[0];
        auto part = matches.exact[1];
        if (!hasRole(weapon, true)) {
            std::swap(weapon, part);
        }

        const auto& descriptor = assembly.components[weapon].descriptor;
        if (hasRole(weapon, true) && hasRole(part, false) &&
            SameMeshKey(descriptor, assembly.components[part].descriptor) &&
            (descriptor.type == RED4ext::CName(SkinnedMeshComponent::NAME) ||
             descriptor.type == RED4ext::CName(MeshComponent::NAME))) {
            pairs.push_back({weapon, part});
        }
    }

    return pairs;
}

ComponentWriteResult DuplicateMeshTrial::Hide(const ResolvedLiveAppearance& live,
                                              RED4ext::CName name, DuplicateMeshSelection selection,
                                              const LifecycleToken& token)
{
    if (!batch.changes.empty() || name.IsNone()) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    const auto read = InspectDuplicateMeshes(live, token);

    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
        return {Status::AssemblyUnavailable, 0, 0, *failure};
    }

    const auto& pairs = std::get<std::vector<DuplicateMeshPair>>(read);
    const auto& components = live.assembly.components;
    const auto anchor = std::ranges::find_if(
        pairs, [&](const auto& pair) { return components[pair.weapon].descriptor.name == name; });

    if (anchor == pairs.end()) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    batch.baseline = live.assembly;

    using Side = DuplicateMeshSelection;
    const bool group = selection == Side::Group || selection == Side::WeaponGroup ||
                       selection == Side::PartGroup;
    const auto& source = components[anchor->part].descriptor;

    for (const auto& pair : pairs) {
        const auto& part = components[pair.part].descriptor;

        if (pair.part != anchor->part && (!group || part.appearancePath != source.appearancePath ||
                                          part.appearanceName != source.appearanceName)) {
            continue;
        }

        if (selection == Side::Both || selection == Side::Group) {
            batch.changes.push_back({pair.weapon, false});
            batch.changes.push_back({pair.part, false});
        } else {
            const bool weapon = selection == Side::Weapon || selection == Side::WeaponGroup;
            batch.changes.push_back({weapon ? pair.weapon : pair.part, false});
            isolatedPeers.push_back(weapon ? pair.part : pair.weapon);
        }
    }

    return WriteBatch(batch, token, false, &lifetime, &lifetime, true, isolatedPeers);
}

DuplicateFinishRead InspectDuplicateFinishes(const ResolvedLiveAppearance& live,
                                             RED4ext::CName name, DuplicateFinishScope scope,
                                             const LifecycleToken& token)
{
    const auto read = InspectDuplicateMeshes(live, token);

    if (std::holds_alternative<LiveAssemblyFailure>(read)) {
        return Status::AssemblyUnavailable;
    }

    const auto& pairs = std::get<std::vector<DuplicateMeshPair>>(read);
    const auto& components = live.assembly.components;
    const auto anchor = std::ranges::find_if(
        pairs, [&](const auto& pair) { return components[pair.weapon].descriptor.name == name; });

    if (anchor == pairs.end()) {
        return Status::InvalidBatch;
    }

    const auto& source = components[anchor->part].descriptor;

    if (!source.mesh || source.mesh->appearance.IsNone()) {
        return Status::InvalidBatch;
    }

    const auto resources = InspectLiveMeshResources(
        live.assembly.identity.context, MeshInspection::PlainMeshes, token, &live.assembly);

    if (std::holds_alternative<LiveAssemblyFailure>(resources)) {
        return Status::AssemblyUnavailable;
    }

    const auto& meshes = std::get<LiveMeshResourceInspection>(resources).meshes;

    const auto original = source.mesh->appearance;
    DuplicateFinishes result{original, {anchor->weapon, anchor->part}, {}};

    if (scope == DuplicateFinishScope::TwoMatchingPairs) {
        for (const auto& pair : pairs) {
            const auto& part = components[pair.part].descriptor;

            if (pair.part != anchor->part && part.appearancePath == source.appearancePath &&
                part.appearanceName == source.appearanceName && part.mesh &&
                part.mesh->appearance == original) {
                result.occurrences.push_back(pair.weapon);
                result.occurrences.push_back(pair.part);
            }
        }

        if (result.occurrences.size() != 4) {
            return Status::InvalidBatch;
        }
    }

    for (auto index : result.occurrences) {
        const auto mesh =
            std::ranges::find(meshes, index, &LiveMeshResourceObservation::occurrence);

        if (mesh == meshes.end() || mesh->status != MeshResourceReadStatus::Observed ||
            !mesh->skinned || mesh->typedHandleMatches != true ||
            mesh->declaredResource != mesh->observedResource ||
            mesh->declaredAppearance != original || mesh->typedAppearance != original ||
            mesh->typedAppearanceInCatalogue != true ||
            std::ranges::count(mesh->catalogue, original) != 1) {
            return Status::RefreshUnavailable;
        }

        if (index == anchor->weapon) {
            result.alternatives = mesh->catalogue;
        }

        std::erase_if(result.alternatives, [&](RED4ext::CName candidate) {
            return candidate.IsNone() || candidate == original ||
                   std::ranges::count(mesh->catalogue, candidate) != 1;
        });
    }

    return result;
}

ComponentWriteResult
DuplicateMeshTrial::ApplyFinish(const ResolvedLiveAppearance& live, RED4ext::CName name,
                                DuplicateFinishScope scope, RED4ext::CName original,
                                RED4ext::CName desired, const LifecycleToken& token)
{
    if (!batch.changes.empty() || name.IsNone() || original.IsNone() || desired.IsNone() ||
        original == desired) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    const auto read = InspectDuplicateFinishes(live, name, scope, token);

    if (const auto* failure = std::get_if<ComponentWriteStatus>(&read)) {
        return {*failure, 0, 0, {}};
    }

    const auto& selection = std::get<DuplicateFinishes>(read);

    if (selection.original != original ||
        std::ranges::find(selection.alternatives, desired) == selection.alternatives.end()) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    ComponentBatch plan{live.assembly, {}};

    for (auto index : selection.occurrences) {
        plan.changes.push_back({index, desired});
    }

    batch = std::move(plan);
    return WriteBatch(batch, token, false, &lifetime, &lifetime, true);
}

namespace {

// [Temporary] A descriptor write alone cannot confirm which material handle was loaded.
ComponentWriteResult VerifyDuplicateFinish(const ComponentBatch& batch, bool restored,
                                           const LifecycleToken& token,
                                           const AssemblyLifetime& lifetime)
{
    auto result = VerifyComponentBatch(batch, restored, token, &lifetime);

    if (result.status == Status::Verified &&
        (result.effectiveAppearances.size() != batch.changes.size() ||
         std::ranges::any_of(result.effectiveAppearances, [](const auto& value) {
             return value.state != EffectiveAppearanceState::Exact;
         }))) {
        result.status = Status::VerificationFailed;
    }

    return result;
}

} // namespace

ComponentWriteResult DuplicateMeshTrial::Verify(const LifecycleToken& token) const
{
    if (!batch.changes.empty() &&
        std::holds_alternative<RED4ext::CName>(batch.changes.front().desired) &&
        Detail::AssemblyLifetimeAccess::Descriptors(&lifetime)) {
        return VerifyDuplicateFinish(batch, false, token, lifetime);
    }

    ComponentWriteResult result{Status::InvalidBatch, 0, 0, {}};
    NativeLiveAssemblyRead read{LiveAssemblyFailure{}};
    if (!Detail::AssemblyLifetimeAccess::Descriptors(&lifetime) ||
        !ReadObservation(batch, token, read, result)) {
        return result;
    }

    auto& live = std::get<NativeLiveAssembly>(read);
    const auto expected = DesiredSnapshot(batch);
    result.status = expected && SameResourceObservation(*expected, live.snapshot) &&
                            Detail::AssemblyLifetimeAccess::Matches(&lifetime, live.item) &&
                            MatchesDescriptorWitness(&lifetime, live)
                        ? Status::Verified
                        : Status::VerificationFailed;
    return result;
}

ComponentWriteResult DuplicateMeshTrial::Restore(const LifecycleToken& token)
{
    if (!Detail::AssemblyLifetimeAccess::Descriptors(&lifetime)) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    auto result = WriteBatch(batch, token, true, nullptr, &lifetime, false, isolatedPeers);

    if (result.status == Status::Verified &&
        std::holds_alternative<RED4ext::CName>(batch.changes.front().desired)) {
        auto check = VerifyDuplicateFinish(batch, true, token, lifetime);
        check.attempted = result.attempted;
        check.refreshed = result.refreshed;
        return check;
    }

    return result;
}

ComponentPlan PlanComponentBatch(const ResolvedAppearanceReconciliation& resolved,
                                 bool previewPeerEvidence)
{
    const auto& comparison = resolved.comparison;
    if (!resolved.observation || resolved.targets.empty() ||
        comparison.comparisons.size() != resolved.targets.size() ||
        (previewPeerEvidence && resolved.targets.size() != 2) ||
        !comparison.neededDefinitions.empty() ||
        comparison.identity != resolved.observation->assembly.identity) {
        return ComponentPlanStatus::UnsupportedComparison;
    }

    if (previewPeerEvidence &&
        (comparison.identity.context != ItemOwnerContext::InventoryPreview ||
         resolved.targets[0].current.provider == resolved.targets[1].current.provider ||
         !resolved.targets[1].components ||
         comparison.comparisons[1].status != ReconciliationGroupStatus::Compared)) {
        return ComponentPlanStatus::UnsupportedComparison;
    }

    ComponentBatch batch{resolved.observation->assembly, {}};
    const auto count = previewPeerEvidence ? std::size_t{1} : resolved.targets.size();
    for (std::size_t targetIndex = 0; targetIndex < count; ++targetIndex) {
        const auto& target = resolved.targets[targetIndex];
        const auto& group = comparison.comparisons[targetIndex];
        if (!target.components || group.status != ReconciliationGroupStatus::Compared ||
            !group.unmatchedCurrent.empty() || !group.unmatchedDesired.empty() ||
            !group.ambiguousCurrent.empty() || !group.ambiguousDesired.empty()) {
            return ComponentPlanStatus::UnsupportedComparison;
        }

        for (const auto& pair : group.pairs) {
            if (pair.difference == ComponentDifference::EqualValues) {
                continue;
            }

            if (pair.currentIndex >= batch.baseline.components.size() ||
                pair.desiredIndex >= target.components->size()) {
                return ComponentPlanStatus::UnsupportedComparison;
            }

            const auto& current = batch.baseline.components[pair.currentIndex].descriptor;
            const auto& desired = (*target.components)[pair.desiredIndex];
            if ((pair.difference == ComponentDifference::MeshResourceOnly ||
                 pair.difference == ComponentDifference::MeshResourceAndChunkMask ||
                 pair.difference == ComponentDifference::MeshResourceAndVisualFields) &&
                (!target.allowMeshResourceReplacement || previewPeerEvidence)) {
                return ComponentPlanStatus::UnsupportedComparison;
            }

            const auto values = DesiredValues(current, desired, pair.difference);
            if (values.empty()) {
                return ComponentPlanStatus::UnsupportedComparison;
            }

            for (const auto& value : values) {
                batch.changes.push_back({pair.currentIndex, value});
            }

            if (previewPeerEvidence) {
                // The second group is evidence only. Never apply its unrelated differences.
                const auto& witnesses = comparison.comparisons[1].pairs;
                const auto& witnessComponents = resolved.targets[1].components;
                if (!witnessComponents) {
                    return ComponentPlanStatus::UnsupportedComparison;
                }
                for (std::size_t index = 0; index < batch.baseline.components.size(); ++index) {
                    const auto& other = batch.baseline.components[index].descriptor;
                    if (index == pair.currentIndex || !SameMeshKey(current, other)) {
                        continue;
                    }

                    const auto match =
                        std::ranges::find(witnesses, index, &ComponentCorrespondence::currentIndex);
                    if (match == witnesses.end() || match->difference != pair.difference ||
                        match->desiredIndex >= witnessComponents->size()) {
                        return ComponentPlanStatus::UnsupportedComparison;
                    }

                    const auto& witness = (*witnessComponents)[match->desiredIndex];
                    const auto peerValues = DesiredValues(other, witness, match->difference);
                    if (peerValues != values) {
                        return ComponentPlanStatus::UnsupportedComparison;
                    }

                    for (const auto& value : peerValues) {
                        batch.changes.push_back({index, value});
                    }
                }
            }
        }
    }

    if (batch.changes.empty()) {
        return ComponentPlanStatus::NoChanges;
    }

    if (!ValidBatch(batch)) {
        return ComponentPlanStatus::InvalidBatch;
    }

    std::ranges::sort(batch.changes, {}, ChangeKey);
    return batch;
}

CorrespondencePlanInspection InspectCorrespondencePlan(
    const ResolvedAppearanceReconciliation& resolved, const CorrespondenceInspection& inspection,
    CorrespondencePlanningMode mode, std::span<const ResidualGroupEvidence> residual)
{
    using PairStatus = CorrespondencePlanStatus;
    CorrespondencePlanInspection result;
    const auto& comparison = resolved.comparison;
    const auto count = resolved.targets.size();
    if (!resolved.observation || count == 0 || comparison.comparisons.size() != count ||
        inspection.crossName.size() != count || inspection.combined.size() != count ||
        !comparison.neededDefinitions.empty() ||
        comparison.identity != resolved.observation->assembly.identity) {
        return result;
    }

    if (residual.size() != count) {
        return result;
    }

    const bool preview = mode == CorrespondencePlanningMode::PreviewEvidence;

    if (preview &&
        (comparison.identity.context != ItemOwnerContext::InventoryPreview || count != 2)) {
        return result;
    }

    ComponentBatch projection{resolved.observation->assembly, {}};
    bool correspondenceValid = true;
    result.complete = true;
    const auto hasAppearance = [&](RED4ext::ResourcePath path, RED4ext::CName appearance,
                                   bool singleton) {
        const auto found =
            std::ranges::find(inspection.resources, path, &MeshResourceObservation::path);
        const auto* snapshot = found == inspection.resources.end()
                                   ? nullptr
                                   : std::get_if<MeshResourceSnapshot>(&found->read);
        if (!snapshot) {
            return std::optional<bool>{};
        }

        return std::optional<bool>{
            (!singleton || (snapshot->path == path && snapshot->nullAppearances == 0 &&
                            snapshot->appearances.size() == 1)) &&
            std::ranges::count(snapshot->appearances, appearance,
                               &MeshAppearanceInspection::name) == 1};
    };
    for (std::size_t groupIndex = 0; groupIndex < count; ++groupIndex) {
        const auto& group = comparison.comparisons[groupIndex];
        const auto& target = resolved.targets[groupIndex];
        const auto& refined = inspection.combined[groupIndex];
        const auto& candidates = inspection.crossName[groupIndex].candidates;
        auto& report = result.groups.emplace_back();
        report.unmatchedCurrent = group.unmatchedCurrent;
        report.unmatchedDesired = group.unmatchedDesired;
        report.ambiguousCurrent = group.ambiguousCurrent;
        report.ambiguousDesired = group.ambiguousDesired;
        if (!target.components || group.status != ReconciliationGroupStatus::Compared) {
            result.complete = false;
            continue;
        }

        const auto planPair = [&](std::size_t currentIndex, std::size_t desiredIndex,
                                  ComponentDifference difference, const CrossNameCandidate* edge) {
            auto& pair = report.pairs.emplace_back(CorrespondencePairPlan{
                currentIndex, desiredIndex, edge != nullptr, false, PairStatus::InvalidValues});
            if (currentIndex >= projection.baseline.components.size() ||
                desiredIndex >= target.components->size()) {
                return;
            }

            const auto& current = projection.baseline.components[currentIndex].descriptor;
            const auto& desired = (*target.components)[desiredIndex];
            pair.rigidResource = current.type == RED4ext::CName(MeshComponent::NAME) &&
                                 desired.type == current.type && current.mesh && desired.mesh &&
                                 current.mesh->mesh != desired.mesh->mesh;
            auto projected = desired;
            if (edge) {
                const auto compatibleBinding = [](const CrossNameBindingEvidence& binding) {
                    return binding.reference == CrossNameReference::Neither ||
                           (binding.metadataEqual &&
                            binding.reference != CrossNameReference::Ambiguous &&
                            binding.reference != CrossNameReference::OneSided);
                };
                pair.retainedDifferentBindings =
                    current.placement != desired.placement || current.skinning != desired.skinning;
                if (current.type != desired.type || !current.mesh || !desired.mesh ||
                    !edge->sameLocalPose || !compatibleBinding(edge->parent) ||
                    !compatibleBinding(edge->skinning)) {
                    pair.status = PairStatus::UnsupportedFields;
                    return;
                }

                // Preserve identity, parent, skinning and activation metadata, as in MRB.
                // Only the four already supported property values enter the projection.
                projected = current;
                projected.mesh = desired.mesh;
                projected.enabled = desired.enabled;
                difference = Detail::CompareValues(current, projected);
            }

            if (difference == ComponentDifference::EqualValues) {
                pair.status = PairStatus::Unchanged;
                return;
            }
            if (difference == ComponentDifference::OtherFields) {
                pair.status = PairStatus::UnsupportedFields;
                return;
            }

            const auto values = DesiredValues(current, projected, difference);
            if (values.empty()) {
                return;
            }

            const bool resource = std::ranges::any_of(values, [](const auto& value) {
                return std::holds_alternative<RED4ext::ResourcePath>(value);
            });
            if (resource) {
                // RRP established the same evidence gates for both directions.
                // Only authored correspondence may opt in to mixed rigid batches.
                const bool rigid = pair.rigidResource;
                if (!target.allowMeshResourceReplacement ||
                    (!preview && comparison.identity.context != ItemOwnerContext::World) ||
                    (!rigid && current.type != RED4ext::CName(SkinnedMeshComponent::NAME))) {
                    pair.status = PairStatus::UnsupportedResourceClass;
                    return;
                }

                if (rigid && (values.size() != 1 ||
                              std::ranges::count_if(*target.components, [&](const auto& other) {
                                  return other.mesh && other.type == desired.type &&
                                         other.name == desired.name;
                              }) != 1)) {
                    pair.status = PairStatus::UnsupportedFields;
                    return;
                }

                const auto original =
                    hasAppearance(current.mesh->mesh, current.mesh->appearance, rigid);
                const auto replacement =
                    hasAppearance(projected.mesh->mesh, projected.mesh->appearance, rigid);
                if (!original || !replacement) {
                    pair.status = PairStatus::ResourceEvidenceUnavailable;
                    return;
                }
                if (!*original || !*replacement) {
                    pair.status = PairStatus::AppearanceUnavailable;
                    return;
                }

                projection.allowRigidResources |= rigid;
            }

            for (const auto& value : values) {
                projection.changes.push_back({currentIndex, value});
            }

            pair.status = PairStatus::Proposed;
        };

        for (const auto& pair : group.pairs) {
            planPair(pair.currentIndex, pair.desiredIndex, pair.difference, nullptr);
        }

        // Do not infer extra pairs by elimination or use a conflicting group's hypotheses.
        if (refined.status == CrossNameStatus::Enumerated && refined.competingProposals.empty() &&
            refined.inconsistentLinks.empty()) {
            const auto projectEdge = [&](std::size_t candidateIndex, bool residualPair) {
                if (candidateIndex >= candidates.size()) {
                    correspondenceValid = false;
                    result.complete = false;
                    return;
                }

                const auto& edge = candidates[candidateIndex];
                const auto current = std::ranges::find(report.unmatchedCurrent, edge.currentIndex);
                const auto desired = std::ranges::find(report.unmatchedDesired, edge.desiredIndex);
                if (current == report.unmatchedCurrent.end() ||
                    desired == report.unmatchedDesired.end()) {
                    correspondenceValid = false;
                    result.complete = false;
                    return;
                }

                planPair(edge.currentIndex, edge.desiredIndex, ComponentDifference::OtherFields,
                         &edge);
                report.pairs.back().residual = residualPair;
                report.unmatchedCurrent.erase(current);
                report.unmatchedDesired.erase(desired);
            };
            for (const auto& hypothesis : refined.hypotheses) {
                projectEdge(hypothesis.candidateIndex, false);
            }

            // Both planning and application consume the same disjoint, corroborated residual
            // pairs. Do not propagate additional hypotheses during projection.
            if (residual[groupIndex].status == CrossNameStatus::Enumerated) {
                for (const auto& candidate : residual[groupIndex].candidates) {
                    if (candidate.refinement.Supported()) {
                        projectEdge(candidate.candidateIndex, true);
                    }
                }
            }
        }

        result.complete =
            result.complete && report.unmatchedCurrent.empty() && report.unmatchedDesired.empty() &&
            report.ambiguousCurrent.empty() && report.ambiguousDesired.empty() &&
            std::ranges::all_of(report.pairs, [](const auto& pair) {
                return !pair.retainedDifferentBindings && (pair.status == PairStatus::Proposed ||
                                                           pair.status == PairStatus::Unchanged);
            });
    }

    result.projectionStatus = !correspondenceValid         ? ProjectionStatus::Invalid
                              : preview                    ? ProjectionStatus::EvidenceOnly
                              : projection.changes.empty() ? ProjectionStatus::NoChanges
                              : ValidBatch(projection)     ? ProjectionStatus::Valid
                                                           : ProjectionStatus::Invalid;
    result.complete = result.complete && result.projectionStatus != ProjectionStatus::Invalid;
    std::ranges::sort(projection.changes, {}, ChangeKey);
    // Incomplete authored coverage is permitted, incomplete evidence is not.
    // A truly unchanged projection requires complete coverage and never owns a batch.
    if (mode == CorrespondencePlanningMode::ExperimentalPartialBatch &&
        comparison.identity.context == ItemOwnerContext::World &&
        !inspection.resourceLimitExceeded && !inspection.requestError &&
        inspection.resources.size() == inspection.distinctPaths &&
        std::ranges::all_of(inspection.pairs,
                            [](const auto& pair) { return pair.comparison.has_value(); }) &&
        std::ranges::all_of(comparison.comparisons,
                            [](const auto& group) {
                                return group.status == ReconciliationGroupStatus::Compared &&
                                       group.ambiguousCurrent.empty() &&
                                       group.ambiguousDesired.empty();
                            }) &&
        std::ranges::all_of(
            residual,
            [](const auto& group) { return group.status == CrossNameStatus::Enumerated; }) &&
        std::ranges::all_of(inspection.combined, [](const auto& group) {
            return group.status == CrossNameStatus::Enumerated &&
                   group.competingProposals.empty() && group.inconsistentLinks.empty();
        })) {
        if (result.projectionStatus == ProjectionStatus::Valid) {
            result.admittedBatch = projection;
        } else if (result.complete && result.projectionStatus == ProjectionStatus::NoChanges) {
            result.admittedNoOp = true;
        }
    }

    result.changes = std::move(projection.changes);
    return result;
}

PreviewPeerOutcome ComparePreviewPeer(const ResolvedAppearanceReconciliation& resolved,
                                      const CorrespondencePlanInspection& projection,
                                      DuplicateMeshPair pair)
{
    using Outcome = PreviewPeerOutcome;

    if (projection.projectionStatus != ProjectionStatus::EvidenceOnly ||
        projection.groups.size() != 2 || resolved.targets.size() != 2 || !resolved.observation) {
        return Outcome::Missing;
    }

    const auto& components = resolved.observation->assembly.components;
    std::array<const ComponentDescriptor*, 2> desired{};
    bool changed = false;

    for (std::size_t side = 0; side < 2; ++side) {
        const auto index = side == 0 ? pair.part : pair.weapon;
        const auto& pairs = projection.groups[side].pairs;
        const auto match = std::ranges::find(pairs, index, &CorrespondencePairPlan::current);
        const auto& target = resolved.targets[side];

        if (index >= components.size() || match == pairs.end() || !target.components ||
            match->desired >= target.components->size() ||
            std::ranges::count(pairs, index, &CorrespondencePairPlan::current) != 1) {
            return Outcome::Missing;
        }

        const auto& current = components[index].descriptor;

        if (current.appearancePath != target.current.provider ||
            current.appearanceName != target.current.definition ||
            (match->status != CorrespondencePlanStatus::Unchanged &&
             match->status != CorrespondencePlanStatus::Proposed)) {
            return Outcome::Unsupported;
        }

        desired[side] = &(*target.components)[match->desired];
        changed |= match->status == CorrespondencePlanStatus::Proposed;
    }

    const auto& part = *desired[0];
    const auto& weapon = *desired[1];

    if (!SameMeshKey(components[pair.part].descriptor, components[pair.weapon].descriptor) ||
        !part.mesh || part.type != weapon.type || part.mesh != weapon.mesh ||
        part.enabled != weapon.enabled) {
        return Outcome::Different;
    }

    return changed ? Outcome::Agreed : Outcome::Unchanged;
}

std::vector<AuthoredTransformPairEvidence>
InspectAuthoredTransforms(const ResolvedAppearanceReconciliation& resolved,
                          const CorrespondencePlanInspection& projection)
{
    std::vector<AuthoredTransformPairEvidence> result;
    if (!resolved.observation || projection.groups.size() != resolved.targets.size()) {
        return result;
    }

    const auto& assembly = resolved.observation->assembly.components;
    const auto finite = [](const auto& values) {
        return std::ranges::all_of(values, [](float value) { return std::isfinite(value); });
    };
    for (std::size_t target = 0; target < projection.groups.size(); ++target) {
        const auto& definition = resolved.targets[target].components;
        if (!definition) {
            continue;
        }

        for (const auto& pair : projection.groups[target].pairs) {
            if (pair.current >= assembly.size() || pair.desired >= definition->size()) {
                continue;
            }

            const auto& current = assembly[pair.current].descriptor;
            const auto& desired = (*definition)[pair.desired];
            auto& evidence = result.emplace_back(
                AuthoredTransformPairEvidence{target,
                                              pair,
                                              current.name,
                                              desired.name,
                                              current.placement,
                                              desired.placement,
                                              {},
                                              {},
                                              {},
                                              {},
                                              current.skinning == desired.skinning});
            if (!current.placement || !desired.placement) {
                continue;
            }

            const auto& left = *current.placement;
            const auto& right = *desired.placement;
            evidence.samePosition = left.positionBits == right.positionBits;
            evidence.sameParent = left.parent == right.parent;
            if (finite(left.rotation) && finite(right.rotation)) {
                evidence.sameRotation = left.rotation == right.rotation;
            }

            if (left.diagnosticVisualScale && right.diagnosticVisualScale &&
                finite(*left.diagnosticVisualScale) && finite(*right.diagnosticVisualScale)) {
                evidence.sameVisualScale =
                    left.diagnosticVisualScale == right.diagnosticVisualScale;
            }
        }
    }

    return result;
}

std::vector<UnmatchedComponentEvidence>
InspectUnmatchedComponents(const ResolvedAppearanceReconciliation& resolved,
                           const CorrespondenceInspection& inspection,
                           const CorrespondencePlanInspection& projection)
{
    std::vector<UnmatchedComponentEvidence> result;
    const auto count = resolved.targets.size();
    if (!resolved.observation || projection.groups.size() != count ||
        inspection.crossName.size() != count || resolved.comparison.comparisons.size() != count) {
        return result;
    }

    const auto& assembly = resolved.observation->assembly.components;
    for (std::size_t target = 0; target < count; ++target) {
        const auto& report = projection.groups[target];
        const auto& original = inspection.crossName[target];
        const auto& definition = resolved.targets[target].components;
        if (!definition) {
            continue;
        }

        const auto& comparison = resolved.comparison.comparisons[target];
        const auto* group = comparison.observedGroupIndex && *comparison.observedGroupIndex <
                                                                 resolved.observation->groups.size()
                                ? &resolved.observation->groups[*comparison.observedGroupIndex]
                                : nullptr;
        const auto inspect = [&](std::size_t index, bool desired, bool ambiguous) {
            const auto size = desired ? definition->size() : assembly.size();
            if (index >= size) {
                return;
            }

            const auto descriptorAt = [&](std::size_t occurrence) -> const ComponentDescriptor& {
                return desired ? (*definition)[occurrence] : assembly[occurrence].descriptor;
            };
            const auto& descriptor = descriptorAt(index);
            const auto kind = !descriptor.mesh ? UnmatchedComponentKind::NonMesh
                              : descriptor.type == RED4ext::CName(SkinnedMeshComponent::NAME)
                                  ? UnmatchedComponentKind::SkinnedMesh
                              : descriptor.type == RED4ext::CName(MeshComponent::NAME)
                                  ? UnmatchedComponentKind::RigidMesh
                                  : UnmatchedComponentKind::OtherMesh;
            auto& evidence = result.emplace_back(UnmatchedComponentEvidence{
                target,
                index,
                desired,
                UnmatchedDisposition::EvidenceUnavailable,
                kind,
                desired ? std::nullopt : std::optional{assembly[index].ownership},
                descriptor.enabled,
                descriptor.mesh ? std::optional{descriptor.mesh->chunkMask} : std::nullopt,
                0,
                0,
                0,
                std::nullopt,
                std::nullopt,
                {}});
            const auto& opposite = desired ? report.unmatchedCurrent : report.unmatchedDesired;
            const auto& oppositeAmbiguous =
                desired ? report.ambiguousCurrent : report.ambiguousDesired;
            for (const auto& candidate : original.candidates) {
                if ((desired ? candidate.desiredIndex : candidate.currentIndex) != index) {
                    continue;
                }

                ++evidence.originalCandidates;
                const auto other = desired ? candidate.currentIndex : candidate.desiredIndex;
                if (std::ranges::find(opposite, other) != opposite.end() ||
                    std::ranges::find(oppositeAmbiguous, other) != oppositeAmbiguous.end()) {
                    ++evidence.remainingCandidates;
                }
            }

            if (ambiguous) {
                evidence.disposition = UnmatchedDisposition::Ambiguous;
            } else if (original.status == CrossNameStatus::Enumerated &&
                       projection.projectionStatus != ProjectionStatus::Invalid &&
                       projection.projectionStatus != ProjectionStatus::Unavailable) {
                evidence.disposition = evidence.originalCandidates == 0
                                           ? UnmatchedDisposition::NoOriginalCandidates
                                       : evidence.remainingCandidates == 0
                                           ? UnmatchedDisposition::AlternativesConsumed
                                           : UnmatchedDisposition::UnresolvedAlternatives;
            }

            const auto countNames = [&](RED4ext::CName name) {
                std::size_t matches = 0;
                if (!name.IsNone()) {
                    for (std::size_t other = 0; other < size; ++other) {
                        matches += descriptorAt(other).name == name;
                    }
                }
                return matches;
            };
            evidence.nameMatches = countNames(descriptor.name);
            if (descriptor.placement && descriptor.placement->parent) {
                evidence.parentTargets = countNames(descriptor.placement->parent->name);
            }
            if (descriptor.skinning) {
                evidence.skinningTargets = countNames(descriptor.skinning->name);
            }

            if (descriptor.name.IsNone()) {
                return;
            }
            for (std::size_t other = 0; other < size; ++other) {
                if (other == index) {
                    continue;
                }
                const auto& referrer = descriptorAt(other);
                const bool parent = referrer.placement && referrer.placement->parent &&
                                    referrer.placement->parent->name == descriptor.name;
                const bool skinning =
                    referrer.skinning && referrer.skinning->name == descriptor.name;
                if (parent || skinning) {
                    const bool outside = !desired && group &&
                                         std::ranges::find(group->componentIndices, other) ==
                                             group->componentIndices.end();
                    evidence.referrers.push_back({other, parent, skinning, outside});
                }
            }
        };
        for (auto index : report.unmatchedCurrent) {
            inspect(index, false, false);
        }
        for (auto index : report.unmatchedDesired) {
            inspect(index, true, false);
        }
        for (auto index : report.ambiguousCurrent) {
            inspect(index, false, true);
        }
        for (auto index : report.ambiguousDesired) {
            inspect(index, true, true);
        }
    }

    return result;
}

std::vector<ComponentSubtreeEvidence>
InspectComponentSubtrees(const ResolvedAppearanceReconciliation& resolved,
                         const CorrespondencePlanInspection& projection,
                         std::span<const UnmatchedComponentEvidence> unmatched)
{
    std::vector<ComponentSubtreeEvidence> result;
    if (!resolved.observation || projection.groups.size() != resolved.targets.size() ||
        resolved.comparison.comparisons.size() != resolved.targets.size()) {
        return result;
    }

    const auto& assembly = resolved.observation->assembly.components;
    for (std::size_t target = 0; target < resolved.targets.size(); ++target) {
        const auto& definition = resolved.targets[target].components;
        if (!definition) {
            continue;
        }

        const auto& groupPlan = projection.groups[target];
        const auto& comparison = resolved.comparison.comparisons[target];
        const auto* group = comparison.observedGroupIndex && *comparison.observedGroupIndex <
                                                                 resolved.observation->groups.size()
                                ? &resolved.observation->groups[*comparison.observedGroupIndex]
                                : nullptr;
        for (const bool desired : {false, true}) {
            const auto size = desired ? definition->size() : assembly.size();
            const auto descriptorAt = [&](std::size_t index) -> const ComponentDescriptor& {
                return desired ? (*definition)[index] : assembly[index].descriptor;
            };
            std::vector<const UnmatchedComponentEvidence*> endpoints(size, nullptr);
            for (const auto& entry : unmatched) {
                if (entry.target == target && entry.desired == desired && entry.occurrence < size) {
                    endpoints[entry.occurrence] = &entry;
                }
            }

            const auto boundaryKind = [&](std::size_t index) {
                if (!desired && group &&
                    std::ranges::find(group->componentIndices, index) ==
                        group->componentIndices.end()) {
                    return ComponentSubtreeLinkKind::OutsideGroup;
                }

                for (const auto& pair : groupPlan.pairs) {
                    if ((desired ? pair.desired : pair.current) == index) {
                        return pair.status == CorrespondencePlanStatus::Unchanged ||
                                       pair.status == CorrespondencePlanStatus::Proposed
                                   ? ComponentSubtreeLinkKind::Matched
                                   : ComponentSubtreeLinkKind::UnsupportedPair;
                    }
                }

                return ComponentSubtreeLinkKind::Unclassified;
            };

            std::vector<std::vector<std::size_t>> neighbours(size);
            std::vector<std::vector<ComponentSubtreeLink>> links(size);
            std::vector<std::size_t> internalParents(size);
            for (std::size_t index = 0; index < size; ++index) {
                if (!endpoints[index]) {
                    continue;
                }

                const auto& descriptor = descriptorAt(index);
                const auto parent = descriptor.placement && descriptor.placement->parent
                                        ? descriptor.placement->parent->name
                                        : RED4ext::CName{};
                const auto skinning =
                    descriptor.skinning ? descriptor.skinning->name : RED4ext::CName{};
                // Enumerate all declared targets, including duplicate names and self-links.
                for (const auto name : {parent, skinning == parent ? RED4ext::CName{} : skinning}) {
                    if (name.IsNone()) {
                        continue;
                    }

                    bool found = false;
                    for (std::size_t anchor = 0; anchor < size; ++anchor) {
                        if (descriptorAt(anchor).name != name) {
                            continue;
                        }

                        found = true;
                        const bool internal = endpoints[anchor] != nullptr;
                        links[index].push_back(
                            {index, anchor, name, name == parent, name == skinning,
                             internal ? ComponentSubtreeLinkKind::Internal : boundaryKind(anchor),
                             false});
                        if (internal) {
                            neighbours[index].push_back(anchor);
                            neighbours[anchor].push_back(index);
                            ++internalParents[index];
                        }
                    }

                    if (!found) {
                        links[index].push_back({index, std::nullopt, name, name == parent,
                                                name == skinning,
                                                ComponentSubtreeLinkKind::Unrepresented, false});
                    }
                }

                for (const auto& reference : endpoints[index]->referrers) {
                    if (!endpoints[reference.occurrence]) {
                        links[index].push_back({reference.occurrence, index, descriptor.name,
                                                reference.parent, reference.skinning,
                                                boundaryKind(reference.occurrence), true});
                    }
                }
            }

            std::vector<bool> visited(size);
            for (std::size_t index = 0; index < size; ++index) {
                if (!endpoints[index] || visited[index]) {
                    continue;
                }

                ComponentSubtreeEvidence region{
                    target, desired, ComponentSubtreeShape::Complex, {index}, {}, {}, 0, 0};
                visited[index] = true;
                std::size_t internalLinks = 0;
                bool multipleParents = false;
                for (std::size_t member = 0; member < region.members.size(); ++member) {
                    const auto occurrence = region.members[member];
                    const auto& entry = *endpoints[occurrence];
                    region.nonMesh += entry.kind == UnmatchedComponentKind::NonMesh;
                    region.uncertain +=
                        entry.nameMatches != 1 || entry.parentTargets.value_or(0) > 1 ||
                        entry.skinningTargets.value_or(0) > 1 ||
                        entry.disposition == UnmatchedDisposition::Ambiguous ||
                        entry.disposition == UnmatchedDisposition::EvidenceUnavailable;
                    multipleParents |= internalParents[occurrence] > 1;
                    if (internalParents[occurrence] == 0) {
                        region.roots.push_back(occurrence);
                    }

                    for (const auto& link : links[occurrence]) {
                        internalLinks += link.kind == ComponentSubtreeLinkKind::Internal;
                        region.links.push_back(link);
                    }

                    for (const auto neighbour : neighbours[occurrence]) {
                        if (!visited[neighbour]) {
                            visited[neighbour] = true;
                            region.members.push_back(neighbour);
                        }
                    }
                }

                if (!region.uncertain && !multipleParents && region.roots.size() == 1 &&
                    internalLinks == region.members.size() - 1) {
                    region.shape = region.members.size() == 1 ? ComponentSubtreeShape::Singleton
                                                              : ComponentSubtreeShape::Tree;
                }

                std::ranges::sort(region.members);
                result.push_back(std::move(region));
            }
        }
    }

    return result;
}

AuthoredCompositionDelta
InspectAuthoredCompositionDelta(const ResolvedAppearanceReconciliation& resolved,
                                const CorrespondencePlanInspection& projection,
                                std::span<const UnmatchedComponentEvidence> unmatched,
                                std::span<const ComponentSubtreeEvidence> regions)
{
    AuthoredCompositionDelta result;
    result.complete = projection.complete;
    if (!resolved.observation || projection.groups.size() != resolved.targets.size() ||
        resolved.comparison.comparisons.size() != resolved.targets.size() ||
        (projection.projectionStatus != ProjectionStatus::Valid &&
         projection.projectionStatus != ProjectionStatus::NoChanges)) {
        return result;
    }

    result.accounted = true;
    const auto& assembly = resolved.observation->assembly.components;
    std::size_t expectedEndpoints = 0;
    std::vector<std::size_t> stepUses(projection.changes.size());
    for (std::size_t target = 0; target < projection.groups.size(); ++target) {
        const auto& group = projection.groups[target];
        const auto& definition = resolved.targets[target].components;
        if (!definition ||
            resolved.comparison.comparisons[target].status != ReconciliationGroupStatus::Compared) {
            result.accounted = false;
            continue;
        }

        expectedEndpoints += group.unmatchedCurrent.size() + group.unmatchedDesired.size() +
                             group.ambiguousCurrent.size() + group.ambiguousDesired.size();
        for (const auto& pair : group.pairs) {
            if (pair.current >= assembly.size() || pair.desired >= definition->size()) {
                result.accounted = false;
                continue;
            }

            if (pair.status == CorrespondencePlanStatus::Unchanged &&
                !pair.retainedDifferentBindings) {
                ++result.unchanged;
                continue;
            }

            const auto& current = assembly[pair.current].descriptor;
            const auto& desired = (*definition)[pair.desired];
            const bool resourceDifference =
                current.mesh && desired.mesh && current.mesh->mesh != desired.mesh->mesh;
            auto& delta = result.pairs.emplace_back(CompositionPairDelta{
                target, pair, CompositionPairKind::Unsupported, 0, resourceDifference,
                current.placement != desired.placement, current.skinning != desired.skinning});
            if (pair.status == CorrespondencePlanStatus::Unchanged) {
                delta.kind = CompositionPairKind::RetainedBinding;
            } else if (pair.status == CorrespondencePlanStatus::Proposed) {
                delta.kind = CompositionPairKind::PropertyOnly;
                for (std::size_t step = 0; step < projection.changes.size(); ++step) {
                    const auto& change = projection.changes[step];
                    if (change.occurrence != pair.current) {
                        continue;
                    }

                    ++delta.steps;
                    ++stepUses[step];
                    if (std::holds_alternative<RED4ext::ResourcePath>(change.desired)) {
                        delta.kind = CompositionPairKind::ResourceBearing;
                    }
                }

                result.accounted &= delta.steps != 0;
            }
        }
    }

    std::vector<std::size_t> endpointUses(unmatched.size());
    for (std::size_t index = 0; index < regions.size(); ++index) {
        const auto& region = regions[index];
        auto& delta = result.regions.emplace_back(
            CompositionRegionDelta{index, CompositionRegionKind::Auxiliary, 0, 0, 0, 0, 0, 0});
        std::size_t visual = 0;
        std::size_t auxiliary = 0;
        for (const auto occurrence : region.members) {
            const auto entry = std::ranges::find_if(unmatched, [&](const auto& candidate) {
                return candidate.target == region.target && candidate.desired == region.desired &&
                       candidate.occurrence == occurrence;
            });
            if (entry == unmatched.end()) {
                result.accounted = false;
                continue;
            }

            ++endpointUses[static_cast<std::size_t>(entry - unmatched.begin())];
            if (entry->kind == UnmatchedComponentKind::SkinnedMesh ||
                entry->kind == UnmatchedComponentKind::RigidMesh) {
                ++visual;
            } else {
                ++auxiliary;
            }

            switch (entry->disposition) {
            case UnmatchedDisposition::NoOriginalCandidates:
                ++delta.noOriginal;
                break;
            case UnmatchedDisposition::AlternativesConsumed:
                ++delta.consumed;
                break;
            case UnmatchedDisposition::UnresolvedAlternatives:
                ++delta.competing;
                break;
            case UnmatchedDisposition::Ambiguous:
            case UnmatchedDisposition::EvidenceUnavailable:
                ++delta.uncertain;
                break;
            }
        }

        delta.kind = visual == 0      ? CompositionRegionKind::Auxiliary
                     : auxiliary == 0 ? CompositionRegionKind::Visual
                                      : CompositionRegionKind::Mixed;
        for (const auto& link : region.links) {
            delta.incoming += link.incoming;
            delta.nonMatchedBoundary += link.kind != ComponentSubtreeLinkKind::Internal &&
                                        link.kind != ComponentSubtreeLinkKind::Matched;
        }
    }

    result.accounted &= expectedEndpoints == unmatched.size() &&
                        std::ranges::all_of(endpointUses, [](auto uses) { return uses == 1; }) &&
                        std::ranges::all_of(stepUses, [](auto uses) { return uses == 1; });
    return result;
}

ComponentWriteResult ApplyComponentBatch(const ComponentBatch& batch, const LifecycleToken& token,
                                         AssemblyLifetime* lifetime)
{
    if (HasResourceChange(batch)) {
        return RunResourceBatch(batch, token, ResourceAction::Apply, lifetime, lifetime);
    }

    if (Detail::AssemblyLifetimeAccess::Resource(lifetime)) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    return WriteBatch(batch, token, false, lifetime, lifetime);
}

ComponentWriteResult AdvanceComponentBatch(const ComponentBatch& batch, const LifecycleToken& token,
                                           AssemblyLifetime& lifetime)
{
    return RunResourceBatch(batch, token, ResourceAction::Advance, nullptr, &lifetime);
}

ComponentWriteResult RestoreComponentBatch(const ComponentBatch& batch, const LifecycleToken& token,
                                           const AssemblyLifetime* lifetime)
{
    if (HasResourceChange(batch)) {
        return RunResourceBatch(batch, token, ResourceAction::Restore, nullptr, lifetime);
    }

    if (Detail::AssemblyLifetimeAccess::Resource(lifetime)) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    return WriteBatch(batch, token, true, nullptr, lifetime);
}

ComponentWriteResult VerifyComponentBatch(const ComponentBatch& batch, bool restored,
                                          const LifecycleToken& token,
                                          const AssemblyLifetime* lifetime)
{
    if (HasResourceChange(batch)) {
        return RunResourceBatch(
            batch, token, restored ? ResourceAction::VerifyRestored : ResourceAction::VerifyApplied,
            nullptr, lifetime);
    }

    ComponentWriteResult result{Status::InvalidBatch, 0, 0, {}};
    try {
        if (!ValidBatch(batch) || Detail::AssemblyLifetimeAccess::Resource(lifetime) ||
            (batch.localPositionTrial && !Detail::AssemblyLifetimeAccess::Descriptors(lifetime))) {
            return result;
        }

        if (token.stop_requested()) {
            result.status = Status::Cancelled;
            return result;
        }

        NativeLiveAssemblyRead read{LiveAssemblyFailure{}};
        if (!ReadObservation(batch, token, read, result)) {
            return result;
        }

        auto& live = std::get<NativeLiveAssembly>(read);
        if (!Detail::AssemblyLifetimeAccess::Matches(lifetime, live.item) ||
            !MatchesDescriptorWitness(lifetime, live)) {
            result.status = Status::ObservationChanged;
            return result;
        }

        const auto expected = restored ? std::optional{batch.baseline} : DesiredSnapshot(batch);
        result.status = expected && SameWriteObservation(*expected, live.snapshot, lifetime)
                            ? Status::Verified
                            : Status::VerificationFailed;
        if (result.status == Status::Verified &&
            Detail::AssemblyLifetimeAccess::Descriptors(lifetime)) {
            for (const auto& change : batch.changes) {
                result.verifiedSteps.push_back(
                    {change.occurrence, static_cast<ComponentProperty>(change.desired.index())});
            }

            ObserveEffectiveAppearances(batch, live, result);
        }
    } catch (...) {
        result.status = Status::UnexpectedException;
    }

    return result;
}

ComponentBatchExecution::ComponentBatchExecution(ComponentBatch batch, LifecycleToken session)
    : batch(std::move(batch)), session(std::move(session))
{
}

ComponentWriteResult ComponentBatchExecution::Apply(const LifecycleToken& relevance)
{
    if (started || !ValidBatch(batch)) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    if (session.stop_requested() || relevance.stop_requested()) {
        return {Status::Cancelled, 0, 0, {}};
    }

    started = true;
    auto result = HasResourceChange(batch)
                      ? ApplyComponentBatch(batch, relevance, &lifetime)
                      : WriteBatch(batch, relevance, false, &lifetime, &lifetime, true);
    if (!HasResourceChange(batch)) {
        if (result.status == Status::Verified) {
            result.status = Status::Pending;
            result.phase = Phase::AwaitDescriptorVerification;
        } else if (result.attempted != 0) {
            result.phase = Phase::DescriptorFailure;
        }
    }
    phase = result.phase;
    return result;
}

ComponentWriteResult ComponentBatchExecution::Advance()
{
    if (!started) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    if (!HasResourceChange(batch)) {
        if (phase != Phase::AwaitDescriptorVerification &&
            phase != Phase::AwaitRestoredAppearanceVerification) {
            return {Status::InvalidBatch, 0, 0, {}};
        }

        auto result = VerifyComponentBatch(batch, Restoring(), session, &lifetime);
        if (result.status == Status::Verified) {
            phase = Restoring() ? Phase::Restored : Phase::Applied;
        }
        result.phase = phase;
        return result;
    }

    auto result = AdvanceComponentBatch(batch, session, lifetime);
    if (result.phase != Phase::None) {
        phase = result.phase;
    }

    return result;
}

ComponentWriteResult ComponentBatchExecution::Restore()
{
    if (!started) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    if (!HasResourceChange(batch)) {
        if (phase != Phase::Applied) {
            return {Status::InvalidBatch, 0, 0, {}};
        }

        const auto check = Verify();
        if (check.status != Status::Verified) {
            return check;
        }
    }

    auto result = RestoreComponentBatch(batch, session, &lifetime);
    if (!HasResourceChange(batch)) {
        if (result.status == Status::Verified) {
            result.status = Status::Pending;
            result.phase = Phase::AwaitRestoredAppearanceVerification;
        } else if (result.attempted != 0) {
            result.phase = Phase::DescriptorFailure;
        }
    }
    if (result.phase != Phase::None) {
        phase = result.phase;
    }

    return result;
}

bool ComponentBatchExecution::Restoring() const noexcept
{
    return phase == Phase::AwaitRestoreResource || phase == Phase::Restored ||
           phase == Phase::OriginalResourcesVerified ||
           phase == Phase::AwaitRestoredAppearanceVerification;
}

ComponentWriteResult ComponentBatchExecution::Verify() const
{
    if (!started) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    if (!HasResourceChange(batch) && (phase == Phase::None || phase == Phase::DescriptorFailure)) {
        return {Status::InvalidBatch, 0, 0, {}};
    }

    auto result = VerifyComponentBatch(batch, Restoring(), session, &lifetime);
    if (!HasResourceChange(batch)) {
        result.phase = phase;
        if (result.status == Status::Verified &&
            (phase == Phase::AwaitDescriptorVerification ||
             phase == Phase::AwaitRestoredAppearanceVerification)) {
            result.status = Status::Pending;
        }
    }
    return result;
}

} // namespace IronFixer
