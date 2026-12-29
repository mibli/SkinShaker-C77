#pragma once

#include <ironfixer/ComponentDescriptor.hpp>

#include <RED4ext/RTTISystem.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/HardTransformBinding.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/IComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/IPlacedComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/MeshComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/SkinnedMeshComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/SkinningBinding.hpp>

namespace IronFixer::Detail {

constexpr std::uint32_t maximumBindingTags = 128;

enum class ComponentOwnerPolicy : std::uint8_t { RequireOwnerless, ObserveLive };

template <class T> const RED4ext::CClass* CheckedClass(RED4ext::CRTTISystem& rtti)
{
    const auto* type = rtti.GetClass(T::NAME);
    return type && type->GetSize() == sizeof(T) ? type : nullptr;
}

// Copy names, never the engine-owned DynArray.
inline bool CopyTags(const RED4ext::red::TagList& source, std::vector<RED4ext::CName>& target)
{
    if (source.tags.Size() > maximumBindingTags) {
        return false;
    }

    target.reserve(source.tags.Size());
    for (const auto name : source.tags) {
        target.push_back(name);
    }

    return true;
}

/** All RTTI access and SDK field reads are confined to capture on the verified context. */
struct ComponentDescriptorReader {
    const RED4ext::CClass* component;
    const RED4ext::CClass* placed;
    const RED4ext::CClass* mesh;
    const RED4ext::CClass* skinned;
    const RED4ext::CClass* skinTarget;
    const RED4ext::CClass* binding;
    const RED4ext::CClass* hardBinding;

    explicit ComponentDescriptorReader(RED4ext::CRTTISystem& rtti)
        : component(CheckedClass<RED4ext::ent::IComponent>(rtti)),
          placed(CheckedClass<RED4ext::ent::IPlacedComponent>(rtti)),
          mesh(CheckedClass<RED4ext::ent::MeshComponent>(rtti)),
          skinned(CheckedClass<RED4ext::ent::SkinnedMeshComponent>(rtti)),
          skinTarget(CheckedClass<RED4ext::ent::ISkinTargetComponent>(rtti)),
          binding(CheckedClass<RED4ext::ent::IBinding>(rtti)),
          hardBinding(CheckedClass<RED4ext::ent::HardTransformBinding>(rtti))
    {
    }

    [[nodiscard]] bool IsValid() const
    {
        return component && placed && mesh && skinned && skinTarget && binding && hardBinding;
    }

    // SDK GetType is non-const; field access below remains read-only.
    bool ReadBinding(RED4ext::ISerializable* source, std::optional<BindingDescriptor>& target) const
    {
        if (!source) {
            return true;
        }

        const auto* type = source->GetType();
        if (!type || !type->IsA(binding) || type->GetSize() < sizeof(RED4ext::ent::IBinding)) {
            return false;
        }

        const auto& base = static_cast<const RED4ext::ent::IBinding&>(*source);
        auto& descriptor = target.emplace();
        descriptor.type = type->GetName();
        descriptor.name = base.bindName;
        descriptor.enabled = base.enabled;

        if (type->IsA(hardBinding)) {
            if (type->GetSize() < sizeof(RED4ext::ent::HardTransformBinding)) {
                return false;
            }
            descriptor.slot = static_cast<const RED4ext::ent::HardTransformBinding&>(base).slotName;
        }

        return CopyTags(base.enableMask.hardTags, descriptor.hardTags) &&
               CopyTags(base.enableMask.softTags, descriptor.softTags) &&
               CopyTags(base.enableMask.excludedTags, descriptor.excludedTags);
    }

    bool Read(RED4ext::ISerializable& source, ComponentDescriptor& target,
              ComponentOwnerPolicy policy) const
    {
        const auto* type = source.GetType();
        if (!type || !type->IsA(component) || type->GetSize() < sizeof(RED4ext::ent::IComponent)) {
            return false;
        }

        const auto& base = static_cast<const RED4ext::ent::IComponent&>(source);
        if (policy == ComponentOwnerPolicy::RequireOwnerless && base.owner != nullptr) {
            return false;
        }

        target.type = type->GetName();
        target.name = base.name;
        target.appearanceName = base.appearanceName;
        target.appearancePath = base.appearancePath;
        target.enabled = base.isEnabled;

        if (type->IsA(mesh)) {
            if (type->GetSize() < sizeof(RED4ext::ent::MeshComponent)) {
                return false;
            }
            const auto& value = static_cast<const RED4ext::ent::MeshComponent&>(base);
            target.mesh = MeshDescriptor{value.mesh.path, value.meshAppearance, value.chunkMask};
        } else if (type->IsA(skinned)) {
            if (type->GetSize() < sizeof(RED4ext::ent::SkinnedMeshComponent)) {
                return false;
            }
            const auto& value = static_cast<const RED4ext::ent::SkinnedMeshComponent&>(base);
            target.mesh = MeshDescriptor{value.mesh.path, value.meshAppearance, value.chunkMask};
        }

        if (type->IsA(placed)) {
            if (type->GetSize() < sizeof(RED4ext::ent::IPlacedComponent)) {
                return false;
            }

            const auto& value = static_cast<const RED4ext::ent::IPlacedComponent&>(base);
            const auto& local = value.localTransform;
            auto& placement = target.placement.emplace();
            placement.positionBits = {local.Position.x.Bits, local.Position.y.Bits,
                                      local.Position.z.Bits};
            placement.rotation = {local.Orientation.i, local.Orientation.j, local.Orientation.k,
                                  local.Orientation.r};
            if (type->IsA(mesh)) {
                const auto& scale =
                    static_cast<const RED4ext::ent::MeshComponent&>(base).visualScale;
                placement.diagnosticVisualScale = std::array{scale.X, scale.Y, scale.Z};
            }

            if (!ReadBinding(value.parentTransform.GetPtr(), placement.parent)) {
                return false;
            }
        }

        if (type->IsA(skinTarget)) {
            if (type->GetSize() < sizeof(RED4ext::ent::ISkinTargetComponent)) {
                return false;
            }

            const auto& value = static_cast<const RED4ext::ent::ISkinTargetComponent&>(base);
            if (!ReadBinding(value.skinning.GetPtr(), target.skinning)) {
                return false;
            }
        }

        return true;
    }
};

} // namespace IronFixer::Detail
