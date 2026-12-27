#include <ironfixer/ComponentApplication.hpp>

#include <ironfixer/AppearanceReconciliation.hpp>

#include "ComponentDescriptorReader.hpp"
#include "MeshResourceAccess.hpp"
#include "NativeLiveAssemblyAccess.hpp"

#include <algorithm>

namespace IronFixer {

namespace {

struct MeshResourceMutation {
    ComponentBatch batch;
    std::size_t occurrence;
    RED4ext::ResourcePath desiredPath;
    RED4ext::WeakHandle<RED4ext::ent::IComponent> component;
    RED4ext::Handle<RED4ext::CMesh> original;
    RED4ext::Handle<RED4ext::CMesh> desired;
    ComponentBatchPhase phase = ComponentBatchPhase::AwaitApplyResource;
};

} // namespace

struct AssemblyLifetime::Backing {
    Detail::ScriptWeakHandle item;
    std::optional<MeshResourceMutation> resource{};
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
    } else {
        descriptor.enabled = std::get<bool>(value);
    }
}

std::vector<ComponentValue> DesiredValues(const ComponentDescriptor& current,
                                          const ComponentDescriptor& desired,
                                          ComponentDifference difference)
{
    if ((difference == ComponentDifference::MeshResourceOnly ||
         difference == ComponentDifference::MeshResourceAndChunkMask) &&
        current.mesh && desired.mesh && current.type == desired.type &&
        current.name == desired.name && current.enabled && desired.enabled &&
        current.placement == desired.placement && current.skinning == desired.skinning &&
        current.mesh->appearance == desired.mesh->appearance &&
        current.mesh->mesh != desired.mesh->mesh && !desired.mesh->mesh.IsEmpty()) {
        std::vector<ComponentValue> values{desired.mesh->mesh};
        if (current.mesh->chunkMask != desired.mesh->chunkMask &&
            difference == ComponentDifference::MeshResourceAndChunkMask) {
            values.emplace_back(desired.mesh->chunkMask);
        } else if (difference != ComponentDifference::MeshResourceOnly ||
                   current.mesh->chunkMask != desired.mesh->chunkMask) {
            return {};
        }

        return values;
    }

    if (!current.mesh || !desired.mesh || !SameMeshKey(current, desired) ||
        current.placement != desired.placement || current.skinning != desired.skinning ||
        difference == ComponentDifference::OtherFields ||
        difference == ComponentDifference::EqualValues) {
        return {};
    }

    std::vector<ComponentValue> values;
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

bool ValidBatch(const ComponentBatch& batch)
{
    if (batch.changes.empty() || batch.baseline.components.size() > 256 ||
        batch.changes.size() > 3 * batch.baseline.components.size()) {
        return false;
    }

    // MRX establishes one enabled world occurrence with an unchanged appearance.
    // Preview peers, disabled targets and resource/material combinations need their own evidence.
    if (const auto* resource = ResourceChange(batch)) {
        if (batch.baseline.identity.context != ItemOwnerContext::World ||
            std::get<RED4ext::ResourcePath>(resource->desired).IsEmpty() ||
            std::ranges::any_of(batch.changes, [&](const auto& change) {
                return change.occurrence != resource->occurrence ||
                       (&change != resource &&
                        !std::holds_alternative<std::uint64_t>(change.desired));
            })) {
            return false;
        }
    }

    for (const auto& change : batch.changes) {
        if (change.occurrence >= batch.baseline.components.size() ||
            std::ranges::count_if(batch.changes, [&](const auto& candidate) {
                return ChangeKey(candidate) == ChangeKey(change);
            }) != 1) {
            return false;
        }

        const auto& occurrence = batch.baseline.components[change.occurrence];
        const auto& descriptor = occurrence.descriptor;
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

        if (std::holds_alternative<RED4ext::ResourcePath>(change.desired) &&
            std::ranges::count_if(batch.baseline.components, [&](const auto& other) {
                return other.descriptor.mesh && other.descriptor.type == descriptor.type &&
                       other.descriptor.name == descriptor.name;
            }) != 1) {
            return false;
        }

        // A repeated key is not a permission to propagate. Each peer must be independently
        // selected by the caller and agree. Same-provider multiplicity is not supported.
        for (std::size_t index = 0; index < batch.baseline.components.size(); ++index) {
            const auto& other = batch.baseline.components[index].descriptor;
            if (index != change.occurrence && SameMeshKey(descriptor, other)) {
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

    const auto access = Detail::ReadSkinnedComponent(live, retained->occurrence);
    const auto exact = retained->component.Lock();
    return access && exact && exact.GetPtr() == access->handle.GetPtr();
}

bool SameWriteObservation(const LiveAssemblySnapshot& expected, const LiveAssemblySnapshot& actual,
                          const AssemblyLifetime* lifetime)
{
    return Detail::AssemblyLifetimeAccess::Resource(lifetime)
               ? SameResourceObservation(expected, actual)
               : SameObservation(expected, actual);
}

ComponentWriteResult WriteBatch(const ComponentBatch& batch, const LifecycleToken& token,
                                bool restore, AssemblyLifetime* capture,
                                const AssemblyLifetime* lifetime)
{
    ComponentWriteResult result{Status::InvalidBatch, 0, 0, {}};
    try {
        if (!ValidBatch(batch)) {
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
        if (!(restore ? IsRestorable(batch, initial.snapshot)
                      : SameWriteObservation(batch.baseline, initial.snapshot, lifetime)) ||
            !MatchesResourceWitness(lifetime, initial) ||
            (Detail::AssemblyLifetimeAccess::Resource(lifetime) &&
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
        for (const auto& change : batch.changes) {
            const bool willEnable =
                restore && FindChange(batch, change.occurrence, ComponentValue{false}.index());
            if (!GetRefreshAccess(initial, change, willEnable)) {
                result.status = Status::RefreshUnavailable;
                return result;
            }
        }

        // Capture the exact checked item while its native-local strong handle is still alive.
        // Never bind a new witness during restoration or when a previously bound item differs.
        if ((capture && !Detail::AssemblyLifetimeAccess::Bind(*capture, initial.item)) ||
            !Detail::AssemblyLifetimeAccess::Matches(lifetime, initial.item)) {
            result.status = Status::ObservationChanged;
            return result;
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

            // Prepare arguments before mutation; invoke only the method appropriate to the field.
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

// The descriptor stage starts from the resource-only desired snapshot. This is a
// derived value, never a newly adopted live baseline.
ComponentBatch DescriptorStage(const ComponentBatch& batch, const ComponentChange& resource)
{
    ComponentBatch stage{batch.baseline, {}};
    SetValue(stage.baseline.components[resource.occurrence].descriptor, resource.desired);
    for (const auto& change : batch.changes) {
        if (&change != &resource) {
            stage.changes.push_back(change);
        }
    }

    return stage;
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
        const auto* change = ResourceChange(batch);
        if (!ValidBatch(batch) || !change || !lifetime) {
            return result;
        }

        auto* retained = Detail::AssemblyLifetimeAccess::Resource(lifetime);
        if (retained) {
            result.phase = retained->phase;
            if (!SameResourceObservation(batch.baseline, retained->batch.baseline) ||
                batch.changes != retained->batch.changes) {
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
        const auto& originalDescriptor = batch.baseline.components[change->occurrence].descriptor;
        if (!originalDescriptor.mesh) {
            return result;
        }

        const auto originalPath = originalDescriptor.mesh->mesh;
        const auto appearance = originalDescriptor.mesh->appearance;
        const auto desiredPath = std::get<RED4ext::ResourcePath>(change->desired);
        const auto descriptors = DescriptorStage(batch, *change);
        const auto desired = DesiredSnapshot(batch);
        if (!desired) {
            return result;
        }

        const bool originalObserved = SameResourceObservation(batch.baseline, live.snapshot);
        const bool resourceObserved = SameResourceObservation(descriptors.baseline, live.snapshot);
        const bool desiredObserved = SameResourceObservation(*desired, live.snapshot);
        if (!originalObserved && !resourceObserved && !desiredObserved) {
            result.status = Status::ObservationChanged;
            return result;
        }

        const auto access = Detail::ReadSkinnedComponent(live, change->occurrence);
        if (!access) {
            result.status = Status::ObservationChanged;
            return result;
        }

        auto& component = *access->component;
        if (action == ResourceAction::Apply) {
            if (!capture || retained || !originalObserved ||
                !Detail::EffectiveMeshMatches(component, originalPath, appearance)) {
                result.status = Status::ObservationChanged;
                return result;
            }

            const auto method = Detail::FindMeshChangeMethod(component);
            if (!method || std::ranges::any_of(descriptors.changes, [&](const auto& entry) {
                    return !GetRefreshAccess(live, entry);
                })) {
                result.status = Status::RefreshUnavailable;
                return result;
            }

            if (token.stop_requested() ||
                !Detail::AssemblyLifetimeAccess::Bind(*capture, live.item)) {
                result.status =
                    token.stop_requested() ? Status::Cancelled : Status::ObservationChanged;
                return result;
            }

            Detail::AssemblyLifetimeAccess::RetainResource(
                *capture, {batch,
                           change->occurrence,
                           desiredPath,
                           RED4ext::WeakHandle<IComponent>(access->handle),
                           component.meshHandle,
                           {},
                           Phase::AwaitApplyResource});
            result.phase = Phase::AwaitApplyResource;
            ++result.attempted;
            result.status = Detail::SubmitMeshChange(component, *method, desiredPath)
                                ? Status::Pending
                                : Status::RefreshFailed;
            return result;
        }

        if (!retained || !Detail::AssemblyLifetimeAccess::Matches(lifetime, live.item) ||
            retained->occurrence != change->occurrence || !retained->original ||
            retained->original->path != originalPath || retained->desiredPath != desiredPath) {
            result.status = Status::ObservationChanged;
            return result;
        }

        const auto exact = retained->component.Lock();
        if (!exact || exact.GetPtr() != access->handle.GetPtr()) {
            result.status = Status::ObservationChanged;
            return result;
        }

        const bool resourceEffective =
            Detail::EffectiveMeshMatches(component, desiredPath, appearance) &&
            (!retained->desired || retained->desired.GetPtr() == component.meshHandle.GetPtr());
        const bool originalEffective =
            originalObserved && Detail::EffectiveMeshMatches(component, originalPath, appearance) &&
            retained->original.GetPtr() == component.meshHandle.GetPtr();
        auto phase = [&](Phase value) {
            retained->phase = value;
            result.phase = value;
        };
        auto verified = [&] {
            for (const auto& entry : batch.changes) {
                result.verifiedSteps.push_back(
                    {entry.occurrence, static_cast<ComponentProperty>(entry.desired.index())});
            }
            result.status = Status::Verified;
        };

        // Terminal observation is independent of whether the caller asks to advance
        // or performs a read-only check. Only Advance transitions pending phases.
        if (action == ResourceAction::VerifyApplied || action == ResourceAction::VerifyRestored) {
            const bool restoring = action == ResourceAction::VerifyRestored;
            if (retained->phase == (restoring ? Phase::Restored : Phase::Applied) &&
                (restoring ? originalEffective : desiredObserved && resourceEffective)) {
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
                retained->phase == Phase::AwaitRestoreResource) {
                result.status = Status::Pending;
                return result;
            }

            if (!resourceEffective || (!resourceObserved && !desiredObserved)) {
                result.status = Status::ObservationChanged;
                return result;
            }

            if (!Detail::FindMeshChangeMethod(component)) {
                result.status = Status::RefreshUnavailable;
                return result;
            }

            // The original appearance/mask must be observed before changing the resource
            // back. A failed descriptor write is not permission to submit a resource.
            if (!descriptors.changes.empty()) {
                phase(Phase::DescriptorFailure);
                MergeStage(result, WriteBatch(descriptors, token, true, nullptr, lifetime));
                if (result.status != Status::Verified) {
                    return result;
                }
            }

            // Reacquire after a descriptor refresh; never retain an old pointer across it.
            NativeLiveAssemblyRead restoredRead{LiveAssemblyFailure{}};
            if (!ReadObservation(batch, token, restoredRead, result)) {
                return result;
            }

            auto& restoredLive = std::get<NativeLiveAssembly>(restoredRead);
            const auto restoredAccess =
                Detail::ReadSkinnedComponent(restoredLive, change->occurrence);
            if (!restoredAccess ||
                !Detail::AssemblyLifetimeAccess::Matches(lifetime, restoredLive.item) ||
                !SameResourceObservation(descriptors.baseline, restoredLive.snapshot) ||
                restoredAccess->handle.GetPtr() != exact.GetPtr() ||
                !Detail::EffectiveMeshMatches(*restoredAccess->component, desiredPath,
                                              appearance) ||
                retained->desired.GetPtr() != restoredAccess->component->meshHandle.GetPtr()) {
                result.status = Status::ObservationChanged;
                return result;
            }

            const auto method = Detail::FindMeshChangeMethod(*restoredAccess->component);
            if (!method || token.stop_requested()) {
                result.status =
                    token.stop_requested() ? Status::Cancelled : Status::RefreshUnavailable;
                return result;
            }

            phase(Phase::AwaitRestoreResource);
            ++result.attempted;
            result.status =
                Detail::SubmitMeshChange(*restoredAccess->component, *method, originalPath)
                    ? Status::Pending
                    : Status::RefreshFailed;
            return result;
        }

        switch (retained->phase) {
        case Phase::AwaitApplyResource:
            if (!resourceObserved || !resourceEffective) {
                result.status = desiredObserved && !resourceObserved ? Status::ObservationChanged
                                                                     : Status::Pending;
                return result;
            }

            retained->desired = component.meshHandle;
            if (descriptors.changes.empty()) {
                phase(Phase::Applied);
                verified();
                return result;
            }

            result.verifiedSteps.push_back({change->occurrence, ComponentProperty::MeshResource});
            // Attempt once. Retain the intermediate state on failure for explicit restoration.
            phase(Phase::DescriptorFailure);
            MergeStage(result, WriteBatch(descriptors, token, false, nullptr, lifetime));
            if (result.status == Status::Verified) {
                phase(Phase::AwaitDescriptorVerification);
                result.status = Status::Pending;
            }

            return result;

        case Phase::AwaitDescriptorVerification:
            if (!desiredObserved || !resourceEffective) {
                result.status = desiredObserved ? Status::Pending : Status::VerificationFailed;
                return result;
            }

            phase(Phase::Applied);
            verified();
            return result;

        case Phase::AwaitRestoreResource:
            if (!originalEffective) {
                result.status = desiredObserved && !resourceObserved ? Status::ObservationChanged
                                                                     : Status::Pending;
                return result;
            }

            phase(Phase::Restored);
            verified();
            return result;

        case Phase::Applied:
            if (desiredObserved && resourceEffective) {
                verified();
            } else {
                result.status = Status::VerificationFailed;
            }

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

ComponentPlan PlanComponentBatch(const ResolvedAppearanceReconciliation& resolved,
                                 bool previewPeerEvidence)
{
    const auto& comparison = resolved.comparison;
    const std::size_t groups = previewPeerEvidence ? 2 : 1;
    if (!resolved.observation || resolved.targets.size() != groups ||
        comparison.comparisons.size() != groups || !comparison.neededDefinitions.empty() ||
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

    const auto& target = resolved.targets.front();
    const auto& group = comparison.comparisons.front();
    if (!target.components || group.status != ReconciliationGroupStatus::Compared ||
        !group.unmatchedCurrent.empty() || !group.unmatchedDesired.empty() ||
        !group.ambiguousCurrent.empty() || !group.ambiguousDesired.empty()) {
        return ComponentPlanStatus::UnsupportedComparison;
    }

    ComponentBatch batch{resolved.observation->assembly, {}};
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
             pair.difference == ComponentDifference::MeshResourceAndChunkMask) &&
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

    if (batch.changes.empty()) {
        return ComponentPlanStatus::NoChanges;
    }

    if (!ValidBatch(batch)) {
        return ComponentPlanStatus::InvalidBatch;
    }

    std::ranges::sort(batch.changes, {}, ChangeKey);
    return batch;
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
        if (!ValidBatch(batch) || Detail::AssemblyLifetimeAccess::Resource(lifetime)) {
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

        if (!Detail::AssemblyLifetimeAccess::Matches(lifetime,
                                                     std::get<NativeLiveAssembly>(read).item)) {
            result.status = Status::ObservationChanged;
            return result;
        }

        const auto expected = restored ? std::optional{batch.baseline} : DesiredSnapshot(batch);
        result.status =
            expected && SameObservation(*expected, std::get<NativeLiveAssembly>(read).snapshot)
                ? Status::Verified
                : Status::VerificationFailed;
    } catch (...) {
        result.status = Status::UnexpectedException;
    }

    return result;
}

} // namespace IronFixer
