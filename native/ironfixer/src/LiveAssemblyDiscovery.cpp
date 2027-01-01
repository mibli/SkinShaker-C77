#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include "ComponentDescriptorReader.hpp"
#include "NativeLiveAssemblyAccess.hpp"

#include <RED4ext/Scripting/Natives/Generated/ent/AnimatedComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/AnimationControlBinding.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/AnimationControllerComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/Entity.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/SlotComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/PersistentState.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/weapon/Object.hpp>
#include <RED4ext/Scripting/Natives/gameITransactionSystem.hpp>

namespace IronFixer {
namespace {

using Detail::CheckedEntity;
using Detail::CheckedHandleGetter;
using Detail::HandleInnerClass;
using Detail::InvokeHandle;
using Detail::ScriptHandle;
using Detail::ScriptWeakHandle;
using HandleRead = std::variant<ScriptHandle, LiveAssemblyFailure>;
using ItemRead = std::variant<RED4ext::ItemID, LiveAssemblyFailure>;
using RED4ext::rtti::ERTTIType;
constexpr std::uint32_t maximumComponents = 256;

LiveAssemblyFailure Fail(LiveAssemblyError error, RED4ext::CName method = {},
                         std::optional<std::uint32_t> occurrence = {})
{
    return {error, method, occurrence};
}

HandleRead ReadSlot(RED4ext::CRTTISystem& rtti, RED4ext::IScriptable& transactions,
                    ScriptHandle& owner)
{
    constexpr auto getter = "GetItemInSlot";
    const auto* itemType = rtti.GetClass(RED4ext::game::ItemObject::NAME);
    auto* function = itemType ? CheckedHandleGetter(transactions, getter, *itemType, 2) : nullptr;

    if (!function || !function->params[0] || !function->params[1]) {
        return Fail(LiveAssemblyError::SignatureMismatch, getter);
    }

    const auto* ownerParam = function->params[0];
    const auto* slotParam = function->params[1];
    const auto* ownerClass = HandleInnerClass(ownerParam->type);
    const auto* actual = owner->GetType();
    const auto* idType = rtti.GetType("TweakDBID");

    if (!actual || !ownerClass || !actual->IsA(ownerClass) || !idType ||
        idType->GetSize() != sizeof(RED4ext::TweakDBID) || slotParam->type != idType ||
        ownerParam->flags.isOut || slotParam->flags.isOut) {
        return Fail(LiveAssemblyError::SignatureMismatch, getter);
    }

    RED4ext::TweakDBID slot("AttachmentSlots.WeaponRight");
    ScriptWeakHandle weak(owner);
    RED4ext::StackArgs_t args;

    if (ownerParam->type->GetType() == ERTTIType::WeakHandle) {
        args.emplace_back(ownerParam->type, &weak);
    } else {
        args.emplace_back(ownerParam->type, &owner);
    }

    args.emplace_back(slotParam->type, &slot);
    auto item = InvokeHandle(transactions, *function, args);

    if (!item) {
        return Fail(LiveAssemblyError::InvocationFailed, getter);
    }

    if (!*item) {
        return Fail(LiveAssemblyError::SlotEmpty, getter);
    }

    return std::move(*item);
}

ItemRead ReadItemID(RED4ext::CRTTISystem& rtti, RED4ext::IScriptable& item)
{
    constexpr auto getter = "GetItemID";
    auto* actual = item.GetType();
    auto* method = actual ? actual->GetFunction(getter) : nullptr;
    const auto* type = rtti.GetType("gameItemID");

    if (!method || method->flags.isStatic || method->params.Size() != 0 || !method->returnType ||
        method->returnType->type != type || !type || type->GetSize() != sizeof(RED4ext::ItemID)) {
        return Fail(LiveAssemblyError::SignatureMismatch, getter);
    }

    RED4ext::ItemID result{};
    if (!RED4ext::ExecuteFunction(&item, method, &result)) {
        return Fail(LiveAssemblyError::InvocationFailed, getter);
    }

    if (!result.tdbid.IsValid()) {
        return Fail(LiveAssemblyError::InvalidItemIdentity, getter);
    }

    return result;
}

// [Temporary, verified engine context] Inspect existing tokens only. Fetch can block.
template<class T> AnimationReference InspectReference(const RED4ext::Ref<T>& reference)
{
    return {reference.path, static_cast<bool>(reference.token), reference.IsLoaded(),
            reference.IsFailed()};
}

Detail::NativeLiveAssemblyRead CaptureAssembly(RED4ext::CRTTISystem& rtti,
                                               RED4ext::IScriptable& transactions,
                                               ScriptHandle& owner, ItemOwnerContext context,
                                               const LifecycleToken& token,
                                               std::vector<MountedAnimation>* animations)
{
    const auto* entityType = Detail::CheckedClass<RED4ext::ent::Entity>(rtti);
    auto* ownerEntity = CheckedEntity(owner, entityType);

    if (!ownerEntity || !ownerEntity->entityID) {
        return Fail(LiveAssemblyError::InvalidOwner);
    }

    if (ownerEntity->status != RED4ext::EntityStatus::Attached) {
        return Fail(LiveAssemblyError::OwnerNotAttached);
    }

    if (token.stop_requested()) {
        return Fail(LiveAssemblyError::Cancelled);
    }

    auto itemRead = ReadSlot(rtti, transactions, owner);
    if (const auto* error = std::get_if<LiveAssemblyFailure>(&itemRead)) {
        return *error;
    }

    auto& item = std::get<ScriptHandle>(itemRead);
    auto* weapon = CheckedEntity(item, entityType);
    const auto* weaponType = rtti.GetClass(RED4ext::game::weapon::Object::NAME);

    if (!weapon || !weaponType || !item->GetType()->IsA(weaponType) || !weapon->entityID) {
        return Fail(LiveAssemblyError::WrongWeaponType);
    }

    if (weapon->status != RED4ext::EntityStatus::Attached) {
        return Fail(LiveAssemblyError::WeaponNotAttached);
    }

    auto idRead = ReadItemID(rtti, *item);
    if (const auto* error = std::get_if<LiveAssemblyFailure>(&idRead)) {
        return *error;
    }

    const auto count = weapon->components.Size();
    if (count > maximumComponents) {
        return Fail(LiveAssemblyError::LimitExceeded);
    }

    const Detail::ComponentDescriptorReader reader(rtti);
    if (!reader.IsValid()) {
        return Fail(LiveAssemblyError::InvalidComponent);
    }

    LiveAssemblySnapshot result{
        {context, ownerEntity->entityID, weapon->entityID, std::get<RED4ext::ItemID>(idRead)},
        weapon->templatePath,
        weapon->appearanceName,
        {}};
    result.components.reserve(count);

    using Animated = RED4ext::ent::AnimatedComponent;
    using Controller = RED4ext::ent::AnimationControllerComponent;
    const auto* animated = animations ? Detail::CheckedClass<Animated>(rtti) : nullptr;
    const auto* controller = animations ? Detail::CheckedClass<Controller>(rtti) : nullptr;

    for (std::uint32_t index = 0; index < count; ++index) {
        if (token.stop_requested()) {
            return Fail(LiveAssemblyError::Cancelled);
        }

        if (weapon->components.Size() != count) {
            return Fail(LiveAssemblyError::ChangedDuringRead);
        }

        const auto& handle = weapon->components[index];
        ComponentDescriptor descriptor;
        if (!handle ||
            !reader.Read(*handle, descriptor, Detail::ComponentOwnerPolicy::ObserveLive)) {
            return Fail(LiveAssemblyError::InvalidComponent, {}, index);
        }

        if (animations) {
            const auto* type = handle->GetType();

            if (animated && type->IsA(animated) && type->GetSize() >= sizeof(Animated)) {
                const auto& component = static_cast<const Animated&>(*handle);
                auto& row = animations->emplace_back();
                row.name = descriptor.name;
                row.id = handle->id;
                row.rig = InspectReference(component.rig);
                row.graph = InspectReference(component.graph);
                row.controlRead = reader.ReadBinding(component.controlBinding.GetPtr(), row.control);
            } else if (controller && type->IsA(controller) && type->GetSize() >= sizeof(Controller)) {
                const auto& component = static_cast<const Controller&>(*handle);
                auto& row = animations->emplace_back();
                row.name = descriptor.name;
                row.id = handle->id;
                row.controlRead = reader.ReadBinding(component.controlBinding.GetPtr(), row.control);
            }
        }

        const auto ownership = handle->owner == weapon    ? ComponentOwnership::Assembly
                               : handle->owner == nullptr ? ComponentOwnership::None
                                                          : ComponentOwnership::Other;
        result.components.push_back({index, handle->id, ownership, std::move(descriptor)});
    }

    if (token.stop_requested()) {
        return Fail(LiveAssemblyError::Cancelled);
    }

    // Recheck identity and membership, not a promise of an atomic engine snapshot.
    auto slotAgain = ReadSlot(rtti, transactions, owner);
    const auto* sameItem = std::get_if<ScriptHandle>(&slotAgain);

    if (!sameItem || sameItem->GetPtr() != item.GetPtr() ||
        ownerEntity->status != RED4ext::EntityStatus::Attached ||
        weapon->status != RED4ext::EntityStatus::Attached || weapon->components.Size() != count ||
        result.entityAppearance != weapon->appearanceName ||
        result.entityTemplate != weapon->templatePath) {
        return Fail(LiveAssemblyError::ChangedDuringRead);
    }

    auto idAgain = ReadItemID(rtti, *item);
    const auto* exact = std::get_if<RED4ext::ItemID>(&idAgain);

    if (!exact || result.identity != LiveAssemblyIdentity{context, ownerEntity->entityID,
                                                          weapon->entityID, *exact}) {
        return Fail(LiveAssemblyError::ChangedDuringRead);
    }

    return Detail::NativeLiveAssembly{std::move(result), owner, std::move(item)};
}

LiveAssemblyFailure OwnerFailure(const Detail::OwnerAccessFailure& failure)
{
    using Detail::OwnerAccessError;
    switch (failure.error) {
    case OwnerAccessError::InvalidContext:
        return Fail(LiveAssemblyError::InvalidContext, failure.method);
    case OwnerAccessError::EngineUnavailable:
        return Fail(LiveAssemblyError::EngineUnavailable, failure.method);
    case OwnerAccessError::SystemUnavailable:
        return Fail(LiveAssemblyError::SystemUnavailable, failure.method);
    case OwnerAccessError::SignatureMismatch:
        return Fail(LiveAssemblyError::SignatureMismatch, failure.method);
    case OwnerAccessError::InvocationFailed:
        return Fail(LiveAssemblyError::InvocationFailed, failure.method);
    case OwnerAccessError::OwnerUnavailable:
        return Fail(LiveAssemblyError::OwnerUnavailable, failure.method);
    case OwnerAccessError::OwnerNotAttached:
        return Fail(LiveAssemblyError::OwnerNotAttached, failure.method);
    case OwnerAccessError::InvalidOwner:
        return Fail(LiveAssemblyError::InvalidOwner, failure.method);
    case OwnerAccessError::Cancelled:
        return Fail(LiveAssemblyError::Cancelled, failure.method);
    }

    return Fail(LiveAssemblyError::InvalidOwner);
}

} // namespace

Detail::NativeLiveAssemblyRead Detail::ReadNativeLiveAssembly(ItemOwnerContext context,
                                                              const LifecycleToken& token,
                                                              std::vector<MountedAnimation>* animations)
{
    if (context != ItemOwnerContext::World && context != ItemOwnerContext::InventoryPreview) {
        return Fail(LiveAssemblyError::InvalidContext);
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return Fail(LiveAssemblyError::EngineUnavailable);
    }

    auto owner = Detail::ReadAttachedOwner(*rtti, context, token);
    if (const auto* failure = std::get_if<Detail::OwnerAccessFailure>(&owner)) {
        return OwnerFailure(*failure);
    }

    auto& access = std::get<Detail::NativeOwnerAccess>(owner);
    return CaptureAssembly(*rtti, *access.transactions, access.owner, context, token, animations);
}

std::variant<AttachedSlots, LiveAssemblyFailure> ReadAttachedSlots(ItemOwnerContext context,
                                                                   const LifecycleToken& token)
{
    auto* rtti = RED4ext::CRTTISystem::Get();

    if (!rtti) {
        return Fail(LiveAssemblyError::EngineUnavailable);
    }

    auto owner = Detail::ReadAttachedOwner(*rtti, context, token);

    if (const auto* failure = std::get_if<Detail::OwnerAccessFailure>(&owner)) {
        return OwnerFailure(*failure);
    }

    auto& access = std::get<Detail::NativeOwnerAccess>(owner);
    using Transactions = RED4ext::game::ITransactionSystem;
    const auto* type = rtti->GetClass(Transactions::NAME);
    const auto* actual = access.transactions->GetType();

    if (!type || !actual || !actual->IsA(type)) {
        return Fail(LiveAssemblyError::SignatureMismatch, "GetAttachedItems");
    }

    RED4ext::DynArray<RED4ext::game::AttachmentSlotData> slots;
    auto* transactions = static_cast<Transactions*>(access.transactions.GetPtr());

    if (!transactions->GetAttachedItems(access.owner.GetPtr(), slots)) {
        return Fail(LiveAssemblyError::InvocationFailed, "GetAttachedItems");
    }

    if (token.stop_requested()) {
        return Fail(LiveAssemblyError::Cancelled);
    }

    if (slots.Size() > 256) {
        return Fail(LiveAssemblyError::LimitExceeded);
    }

    AttachedSlots result{access.ownerID, {}};

    for (const auto& slot : slots) {
        std::optional<RED4ext::ItemID> objectItem;
        RED4ext::ent::EntityID entity{};

        if (slot.itemObject) {
            entity = slot.itemObject->entityID;
            auto read = ReadItemID(*rtti, *slot.itemObject);

            if (const auto* item = std::get_if<RED4ext::ItemID>(&read)) {
                objectItem = *item;
            }
        }

        if (token.stop_requested()) {
            return Fail(LiveAssemblyError::Cancelled);
        }

        result.rows.push_back({slot.slotID, entity, objectItem, slot.spawningItemID,
                               slot.activeItemID, slot.prevItemID, slot.appearanceItemID});
    }

    return result;
}

LiveAssemblyRead ReadLiveAssembly(ItemOwnerContext context, const LifecycleToken& token,
                                  std::vector<MountedAnimation>* animations)
{
    std::vector<MountedAnimation> observed;
    auto read = Detail::ReadNativeLiveAssembly(context, token, animations ? &observed : nullptr);

    if (auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
        return LiveAssemblyRead(*failure);
    }

    if (animations) {
        *animations = std::move(observed);
    }

    return LiveAssemblyRead(std::move(std::get<Detail::NativeLiveAssembly>(read).snapshot));
}

LiveAssemblyRequest MakeLiveAssemblyRequest(PostNativeTask native, ItemOwnerContext context)
{
    return MakeNativeRequest(std::move(native), [context](const LifecycleToken& token) {
        return ReadLiveAssembly(context, token);
    });
}

} // namespace IronFixer
