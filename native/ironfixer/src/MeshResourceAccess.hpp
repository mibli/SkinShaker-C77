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

struct SkinnedAccess {
    RED4ext::Handle<IComponent> handle;
    SkinnedMeshComponent* component;
};

// Restrict the first trial to a plain skinned mesh: never infer a compatible garment,
// morph target or renderer from a base-class match.
inline std::optional<SkinnedAccess>
ReadSkinnedComponent(NativeLiveAssembly& live, std::size_t index, bool allowDisabled = false)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti || index >= live.snapshot.components.size()) {
        return {};
    }

    auto* entity = CheckedEntity(live.item, CheckedClass<RED4ext::ent::Entity>(*rtti));
    const auto* type = CheckedClass<SkinnedMeshComponent>(*rtti);
    const auto& occurrence = live.snapshot.components[index];
    if (!entity || !type || entity->status != RED4ext::EntityStatus::Attached ||
        entity->entityID != live.snapshot.identity.weapon || index >= entity->components.Size() ||
        occurrence.ordinal != index || occurrence.ownership != ComponentOwnership::Assembly ||
        (!allowDisabled && !occurrence.descriptor.enabled) || !occurrence.descriptor.mesh ||
        occurrence.descriptor.appearancePath.IsEmpty() ||
        occurrence.descriptor.appearanceName.IsNone()) {
        return {};
    }

    auto handle = entity->components[static_cast<std::uint32_t>(index)];
    auto* component = handle.GetPtr();
    if (!component || component->GetType() != type || component->owner != entity) {
        return {};
    }

    const ComponentDescriptorReader reader(*rtti);
    ComponentDescriptor descriptor;
    if (!reader.IsValid() ||
        !reader.Read(*component, descriptor, ComponentOwnerPolicy::ObserveLive) ||
        descriptor != occurrence.descriptor) {
        return {};
    }

    return SkinnedAccess{std::move(handle), static_cast<SkinnedMeshComponent*>(component)};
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

inline std::optional<MeshChangeMethod> FindMeshChangeMethod(SkinnedMeshComponent& component)
{
    return FindMeshChangeMethod(component.GetType());
}

inline bool SubmitMeshChange(SkinnedMeshComponent& component, const MeshChangeMethod& method,
                             RED4ext::ResourcePath path)
{
    RED4ext::ResRef reference{RED4ext::ResourceAsyncReference<>(path)};
    bool wait = false;
    bool accepted = false;
    RED4ext::StackArgs_t args{{method.reference, &reference}, {method.boolean, &wait}};
    return RED4ext::ExecuteFunction(&component, method.method, &accepted, args) && accepted;
}

} // namespace IronFixer::Detail
