#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include "ComponentDescriptorReader.hpp"

#include <RED4ext/GameEngine.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/Entity.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/Object.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/weapon/Object.hpp>

namespace IronFixer {
namespace {

using ScriptHandle = RED4ext::Handle<RED4ext::IScriptable>;
using ScriptWeakHandle = RED4ext::WeakHandle<RED4ext::IScriptable>;
using HandleRead = std::variant<ScriptHandle, LiveAssemblyFailure>;
using ItemRead = std::variant<RED4ext::ItemID, LiveAssemblyFailure>;
using RED4ext::rtti::ERTTIType;
constexpr std::uint32_t maximumComponents = 256;

LiveAssemblyFailure Fail(LiveAssemblyError error, RED4ext::CName method = {},
                         std::optional<std::uint32_t> occurrence = {})
{
    return {error, method, occurrence};
}

const RED4ext::CClass* HandleInnerClass(const RED4ext::rtti::IType* type)
{
    if (!type || type->GetSize() != sizeof(ScriptHandle)) {
        return nullptr;
    }

    const RED4ext::rtti::IType* inner = nullptr;
    if (type->GetType() == ERTTIType::Handle) {
        inner = static_cast<const RED4ext::CRTTIHandleType*>(type)->GetInnerType();
    } else if (type->GetType() == ERTTIType::WeakHandle &&
               type->GetSize() == sizeof(ScriptWeakHandle)) {
        inner = static_cast<const RED4ext::CRTTIWeakHandleType*>(type)->GetInnerType();
    }

    return inner && inner->GetType() == ERTTIType::Class
               ? static_cast<const RED4ext::CClass*>(inner)
               : nullptr;
}

RED4ext::CBaseFunction* CheckedHandleGetter(RED4ext::IScriptable& object, RED4ext::CName name,
                                            const RED4ext::CClass& returnBase, std::uint32_t arity)
{
    auto* actual = object.GetType();
    auto* function = actual ? actual->GetFunction(name) : nullptr;

    if (!function || function->flags.isStatic || function->params.Size() != arity ||
        !function->returnType) {
        return nullptr;
    }

    const auto* inner = HandleInnerClass(function->returnType->type);
    return inner && inner->IsA(&returnBase) ? function : nullptr;
}

// An engaged empty handle is a successful null result, not a failed invocation.
std::optional<ScriptHandle> InvokeHandle(RED4ext::IScriptable& object,
                                         RED4ext::CBaseFunction& function,
                                         RED4ext::StackArgs_t& args)
{
    if (function.returnType->type->GetType() == ERTTIType::WeakHandle) {
        ScriptWeakHandle weak;
        if (!RED4ext::ExecuteFunction(&object, &function, &weak, args)) {
            return std::nullopt;
        }

        return weak.Lock();
    }

    ScriptHandle value;
    if (!RED4ext::ExecuteFunction(&object, &function, &value, args)) {
        return std::nullopt;
    }

    return value;
}

ScriptHandle RegisteredSystem(RED4ext::CRTTISystem& rtti, const char* name)
{
    auto* engine = RED4ext::CGameEngine::Get();
    auto* instance = engine && engine->framework ? engine->framework->gameInstance : nullptr;
    auto* type = rtti.GetClass(name);

    if (!instance || !type) {
        return {};
    }

    const auto* mapped = instance->systemImplementations.Get(type);
    auto* implementation = mapped ? *mapped : type;
    if (!implementation || implementation->GetType() != ERTTIType::Class) {
        return {};
    }
    const auto* handle = instance->systemMap.Get(implementation);
    const auto* actual = handle && *handle ? (*handle)->GetType() : nullptr;
    return actual && actual->IsA(static_cast<const RED4ext::CClass*>(implementation))
               ? *handle
               : ScriptHandle{};
}

HandleRead ReadOwner(RED4ext::IScriptable& players, const RED4ext::CClass& objectType,
                     std::initializer_list<const char*> names)
{
    for (const auto* name : names) {
        auto* function = CheckedHandleGetter(players, name, objectType, 0);
        if (!function) {
            continue;
        }

        RED4ext::StackArgs_t args;
        auto owner = InvokeHandle(players, *function, args);
        if (!owner) {
            return Fail(LiveAssemblyError::InvocationFailed, name);
        }

        if (!*owner) {
            return Fail(LiveAssemblyError::OwnerUnavailable, name);
        }

        return std::move(*owner);
    }

    return Fail(LiveAssemblyError::SignatureMismatch, *names.begin());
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

RED4ext::ent::Entity* CheckedEntity(const ScriptHandle& handle, const RED4ext::CClass* expected)
{
    const auto* actual = handle ? handle->GetType() : nullptr;
    return expected && actual && actual->IsA(expected) &&
                   actual->GetSize() >= sizeof(RED4ext::ent::Entity)
               ? static_cast<RED4ext::ent::Entity*>(handle.GetPtr())
               : nullptr;
}

LiveAssemblyRead CaptureAssembly(RED4ext::CRTTISystem& rtti, RED4ext::IScriptable& transactions,
                                 ScriptHandle& owner, LiveAssemblyContext context,
                                 const LifecycleToken& token)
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

    return result;
}

LiveAssemblyRead ReadAssembly(LiveAssemblyContext context, const LifecycleToken& token)
{
    if (context != LiveAssemblyContext::World && context != LiveAssemblyContext::InventoryPreview) {
        return Fail(LiveAssemblyError::InvalidContext);
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return Fail(LiveAssemblyError::EngineUnavailable);
    }

    auto players = RegisteredSystem(*rtti, "gameIPlayerSystem");
    auto transactions = RegisteredSystem(*rtti, "gameITransactionSystem");

    if (!players) {
        players = RegisteredSystem(*rtti, "gamePlayerSystem");
    }

    if (!transactions) {
        transactions = RegisteredSystem(*rtti, "gameTransactionSystem");
    }

    const auto* objectType = rtti->GetClass(RED4ext::game::Object::NAME);
    if (!players || !transactions || !objectType) {
        return Fail(LiveAssemblyError::SystemUnavailable);
    }

    auto local = ReadOwner(*players, *objectType,
                           {"GetLocalPlayerMainGameObject", "GetLocalPlayerControlledGameObject",
                            "GetPlayerControlledObject"});
    if (const auto* error = std::get_if<LiveAssemblyFailure>(&local)) {
        return *error;
    }

    auto& player = std::get<ScriptHandle>(local);
    const auto* playerEntity =
        CheckedEntity(player, Detail::CheckedClass<RED4ext::ent::Entity>(*rtti));

    if (!playerEntity || !playerEntity->entityID) {
        return Fail(LiveAssemblyError::InvalidOwner);
    }

    if (playerEntity->status != RED4ext::EntityStatus::Attached) {
        return Fail(LiveAssemblyError::OwnerNotAttached);
    }

    if (context == LiveAssemblyContext::World) {
        return CaptureAssembly(*rtti, *transactions, player, context, token);
    }

    if (token.stop_requested()) {
        return Fail(LiveAssemblyError::Cancelled);
    }

    auto preview = ReadOwner(*players, *objectType, {"GetInventoryPuppet"});
    if (const auto* error = std::get_if<LiveAssemblyFailure>(&preview)) {
        return *error;
    }

    auto& puppet = std::get<ScriptHandle>(preview);
    if (puppet.GetPtr() == player.GetPtr()) {
        return Fail(LiveAssemblyError::InvalidOwner);
    }

    return CaptureAssembly(*rtti, *transactions, puppet, context, token);
}

} // namespace

LiveAssemblyRequest MakeLiveAssemblyRequest(PostNativeTask native, LiveAssemblyContext context)
{
    return MakeNativeRequest(std::move(native), [context](const LifecycleToken& token) {
        return ReadAssembly(context, token);
    });
}

} // namespace IronFixer
