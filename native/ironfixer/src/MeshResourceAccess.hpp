#pragma once

#include "ComponentDescriptorReader.hpp"
#include "NativeLiveAssemblyAccess.hpp"

#include <ironfixer/MeshResourceEvidence.hpp>

#include <RED4ext/Scripting/Natives/Generated/CMaterialInstance.hpp>
#include <RED4ext/Scripting/Natives/Generated/CMesh.hpp>
#include <RED4ext/Scripting/Natives/Generated/IRenderResourceBlob.hpp>
#include <RED4ext/Scripting/Natives/Generated/mesh/MeshAppearance.hpp>
#include <RED4ext/Scripting/Natives/Generated/mesh/MeshParameter.hpp>
#include <RED4ext/Scripting/Natives/Generated/red/ResourceReferenceScriptToken.hpp>

#include <algorithm>

namespace IronFixer::Detail {

using RED4ext::ent::IComponent;
using RED4ext::ent::SkinnedMeshComponent;

// [VerifiedEngineContext] Copy bounded owned resource metadata while the caller retains
// the mesh. Shared by the live inspection probe and asynchronous authored inspection.
[[nodiscard]] std::optional<MeshResourceSnapshot> CaptureMeshResource(const RED4ext::CMesh& mesh);

// Exact plain mesh access. Never infer compatibility for a derived renderer component.
inline RED4ext::Handle<IComponent> ReadPlainMeshComponent(NativeLiveAssembly& live,
                                                          std::size_t index,
                                                          const RED4ext::CClass* type,
                                                          bool allowDisabled = false)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti || !type || index >= live.snapshot.components.size()) {
        return {};
    }

    auto* entity = CheckedEntity(live.item, CheckedClass<RED4ext::ent::Entity>(*rtti));
    const auto& occurrence = live.snapshot.components[index];
    if (!entity || entity->status != RED4ext::EntityStatus::Attached ||
        entity->entityID != live.snapshot.identity.weapon || index >= entity->components.Size() ||
        occurrence.ordinal != index || occurrence.ownership != ComponentOwnership::Assembly ||
        (!allowDisabled && !occurrence.descriptor.enabled) || !occurrence.descriptor.mesh ||
        occurrence.descriptor.appearancePath.IsEmpty() ||
        occurrence.descriptor.appearanceName.IsNone()) {
        return {};
    }

    auto handle = entity->components[static_cast<std::uint32_t>(index)];
    auto* component = handle.GetPtr();
    if (!component || component->GetType() != type || component->owner != entity ||
        component->id.unk00 != occurrence.id.unk00) {
        return {};
    }

    const ComponentDescriptorReader reader(*rtti);
    ComponentDescriptor descriptor;
    if (!reader.IsValid() ||
        !reader.Read(*component, descriptor, ComponentOwnerPolicy::ObserveLive) ||
        descriptor != occurrence.descriptor) {
        return {};
    }

    return handle;
}

struct SkinnedAccess {
    RED4ext::Handle<IComponent> handle;
    SkinnedMeshComponent* component;
};

inline std::optional<SkinnedAccess>
ReadSkinnedComponent(NativeLiveAssembly& live, std::size_t index, bool allowDisabled = false)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return {};
    }
    auto handle = ReadPlainMeshComponent(live, index, CheckedClass<SkinnedMeshComponent>(*rtti),
                                         allowDisabled);
    auto* component = handle.GetPtr();
    if (!component) {
        return {};
    }
    return SkinnedAccess{std::move(handle), static_cast<SkinnedMeshComponent*>(component)};
}

// RRI's reflected handle contract, shared by observation and the isolated rigid trial.
using MeshHandle = RED4ext::Handle<RED4ext::CMesh>;

inline const MeshHandle* ReflectedMeshHandle(IComponent& component, const RED4ext::CClass* meshType)
{
    auto* type = component.GetType();
    const auto* property = type ? type->GetProperty(RED4ext::CName("meshResource")) : nullptr;
    const auto* propertyType = property ? property->type : nullptr;
    if (!meshType || !propertyType || propertyType->GetName() != RED4ext::CName("handle:CMesh") ||
        propertyType->GetType() != RED4ext::rtti::ERTTIType::Handle ||
        propertyType->GetSize() != sizeof(MeshHandle) ||
        propertyType->GetAlignment() != alignof(MeshHandle) ||
        static_cast<const RED4ext::CRTTIHandleType*>(propertyType)->GetInnerType() != meshType ||
        property->flags.inValueHolder || property->flags.isScripted ||
        (property->parent && !type->IsA(property->parent)) ||
        property->valueOffset % alignof(MeshHandle) != 0 ||
        property->valueOffset > type->GetSize() ||
        type->GetSize() - property->valueOffset < sizeof(MeshHandle)) {
        return nullptr;
    }
    return property->GetValuePtr<MeshHandle>(&component);
}

struct RigidAccess {
    RED4ext::Handle<IComponent> handle;
    MeshHandle mesh;
};

// A pending transition may have no loaded mesh. Retain the component identity independently.
inline std::optional<RigidAccess> ReadRigidComponent(NativeLiveAssembly& live, std::size_t index)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return {};
    }
    auto handle =
        ReadPlainMeshComponent(live, index, CheckedClass<RED4ext::ent::MeshComponent>(*rtti));
    auto* component = handle.GetPtr();
    const auto* meshType = CheckedClass<RED4ext::CMesh>(*rtti);
    const auto* mesh = component ? ReflectedMeshHandle(*component, meshType) : nullptr;
    if (!mesh || (*mesh && mesh->GetPtr()->GetType() != meshType)) {
        return {};
    }
    return RigidAccess{std::move(handle), *mesh};
}

// The isolated first trial admits only a single, matching declared appearance on each mesh.
// This is catalogue evidence, not an effective renderer appearance observation.
inline bool RigidCatalogueMatches(const RED4ext::CMesh& mesh, RED4ext::CName name)
{
    return !name.IsNone() && mesh.appearances.Size() == 1 && mesh.appearances[0] &&
           mesh.appearances[0]->name == name;
}

inline bool EffectiveMeshMatches(const SkinnedMeshComponent& component, RED4ext::ResourcePath path,
                                 RED4ext::CName appearance)
{
    return component.mesh.path == path && component.meshHandle &&
           component.meshHandle->path == path && component.appearanceHandle &&
           component.appearanceHandle->name == appearance;
}

// Catalogue membership is based on the actual effective handle, not merely its name.
inline bool CatalogueContainsAppearance(const RED4ext::CMesh& mesh, RED4ext::CName name)
{
    return !name.IsNone() && std::ranges::any_of(mesh.appearances, [&](const auto& entry) {
        return entry && entry->name == name;
    });
}

inline bool EffectiveAppearanceInCatalogue(const SkinnedMeshComponent& component)
{
    return component.meshHandle && component.appearanceHandle &&
           !component.appearanceHandle->name.IsNone() &&
           std::ranges::any_of(component.meshHandle->appearances, [&](const auto& entry) {
               return entry && entry.GetPtr() == component.appearanceHandle.GetPtr();
           });
}

// Validated MR3 signature. Use the actual reflected argument types, not a separately
// registered raRef pointer. Only the SDK ResRef representation was confirmed in-game.
struct MeshChangeMethod {
    RED4ext::CBaseFunction* method;
    RED4ext::rtti::IType* reference;
    RED4ext::rtti::IType* boolean;
};

inline bool ReflectedBool(const RED4ext::rtti::IType* type)
{
    return type && type->GetName() == RED4ext::CName("Bool") && type->GetSize() == sizeof(bool) &&
           type->GetAlignment() == alignof(bool) && type->GetType() == ERTTIType::Fundamental;
}

inline std::optional<MeshChangeMethod> FindMeshChangeMethod(const RED4ext::CClass* type)
{
    for (auto* current = type; current; current = current->parent) {
        std::optional<MeshChangeMethod> selected;
        std::size_t declarations = 0;
        std::size_t compatible = 0;
        const auto inspect = [&](RED4ext::CBaseFunction* method) {
            if (!method || method->shortName != RED4ext::CName("ChangeResource")) {
                return;
            }

            ++declarations;
            if (method->flags.isStatic || !method->flags.isNative || method->params.Size() != 2 ||
                !method->params[0] || !method->params[1] || method->params[0]->flags.isOut ||
                method->params[1]->flags.isOut) {
                return;
            }

            auto* reference = method->params[0]->type;
            auto* boolean = method->params[1]->type;
            if (!reference || reference->GetName() != RED4ext::CName(RED4ext::ResRef::NAME) ||
                reference->GetType() != ERTTIType::Class ||
                reference->GetSize() != sizeof(RED4ext::ResRef) ||
                reference->GetAlignment() != alignof(RED4ext::ResRef) || !ReflectedBool(boolean) ||
                !method->returnType || !ReflectedBool(method->returnType->type)) {
                return;
            }

            ++compatible;
            selected = MeshChangeMethod{method, reference, boolean};
        };

        for (auto* method : current->funcs) {
            inspect(method);
        }

        for (auto* method : current->staticFuncs) {
            inspect(method);
        }

        if (declarations != 0) {
            return compatible == 1 ? selected : std::nullopt;
        }
    }

    return {};
}

inline std::optional<MeshChangeMethod> FindMeshChangeMethod(IComponent& component)
{
    return FindMeshChangeMethod(component.GetType());
}

inline bool SubmitMeshChange(IComponent& component, const MeshChangeMethod& method,
                             RED4ext::ResourcePath path)
{
    RED4ext::ResRef reference{RED4ext::ResourceAsyncReference<>(path)};
    bool wait = false;
    bool accepted = false;
    RED4ext::StackArgs_t args{{method.reference, &reference}, {method.boolean, &wait}};
    return RED4ext::ExecuteFunction(&component, method.method, &accepted, args) && accepted;
}

} // namespace IronFixer::Detail
