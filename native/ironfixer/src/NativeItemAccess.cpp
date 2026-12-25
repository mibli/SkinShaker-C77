#include "NativeItemAccess.hpp"

namespace IronFixer::Detail {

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

static ScriptHandle RegisteredSystem(RED4ext::CRTTISystem& rtti, const char* name)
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

RED4ext::ent::Entity* CheckedEntity(const ScriptHandle& handle, const RED4ext::CClass* expected)
{
    const auto* actual = handle ? handle->GetType() : nullptr;
    return expected && actual && actual->IsA(expected) &&
                   actual->GetSize() >= sizeof(RED4ext::ent::Entity)
               ? static_cast<RED4ext::ent::Entity*>(handle.GetPtr())
               : nullptr;
}

namespace {
std::variant<ScriptHandle, OwnerAccessFailure> ReadOwner(RED4ext::IScriptable& players,
                                                         const RED4ext::CClass& objectType,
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
            return OwnerAccessFailure{OwnerAccessError::InvocationFailed, name};
        }

        if (!*owner) {
            return OwnerAccessFailure{OwnerAccessError::OwnerUnavailable, name};
        }

        return std::move(*owner);
    }

    return OwnerAccessFailure{OwnerAccessError::SignatureMismatch, *names.begin()};
}

} // namespace

OwnerAccess ReadAttachedOwner(RED4ext::CRTTISystem& rtti, ItemOwnerContext context,
                              const LifecycleToken& token)
{
    if (context != ItemOwnerContext::World && context != ItemOwnerContext::InventoryPreview) {
        return OwnerAccessFailure{OwnerAccessError::InvalidContext, {}};
    }

    auto players = RegisteredSystem(rtti, "gameIPlayerSystem");
    auto transactions = RegisteredSystem(rtti, "gameITransactionSystem");

    if (!players) {
        players = RegisteredSystem(rtti, "gamePlayerSystem");
    }

    if (!transactions) {
        transactions = RegisteredSystem(rtti, "gameTransactionSystem");
    }

    const auto* objectType = rtti.GetClass(RED4ext::game::Object::NAME);
    const auto* entityType = rtti.GetClass(RED4ext::ent::Entity::NAME);
    if (!players || !transactions || !objectType || !entityType ||
        entityType->GetSize() != sizeof(RED4ext::ent::Entity)) {
        return OwnerAccessFailure{OwnerAccessError::SystemUnavailable, {}};
    }

    auto local = ReadOwner(*players, *objectType,
                           {"GetLocalPlayerMainGameObject", "GetLocalPlayerControlledGameObject",
                            "GetPlayerControlledObject"});
    if (const auto* error = std::get_if<OwnerAccessFailure>(&local)) {
        return *error;
    }

    auto& player = std::get<ScriptHandle>(local);
    const auto* playerEntity = CheckedEntity(player, entityType);

    if (!playerEntity || !playerEntity->entityID) {
        return OwnerAccessFailure{OwnerAccessError::InvalidOwner, {}};
    }

    if (playerEntity->status != RED4ext::EntityStatus::Attached) {
        return OwnerAccessFailure{OwnerAccessError::OwnerNotAttached, {}};
    }

    if (context == ItemOwnerContext::World) {
        const auto ownerID = playerEntity->entityID;
        return NativeOwnerAccess{std::move(transactions), std::move(player), ownerID};
    }

    if (token.stop_requested()) {
        return OwnerAccessFailure{OwnerAccessError::Cancelled, {}};
    }

    auto preview = ReadOwner(*players, *objectType, {"GetInventoryPuppet"});
    if (const auto* error = std::get_if<OwnerAccessFailure>(&preview)) {
        return *error;
    }

    auto& puppet = std::get<ScriptHandle>(preview);
    const auto* puppetEntity = CheckedEntity(puppet, entityType);

    if (!puppetEntity || !puppetEntity->entityID || puppet.GetPtr() == player.GetPtr()) {
        return OwnerAccessFailure{OwnerAccessError::InvalidOwner, {}};
    }

    if (puppetEntity->status != RED4ext::EntityStatus::Attached) {
        return OwnerAccessFailure{OwnerAccessError::OwnerNotAttached, {}};
    }

    const auto ownerID = puppetEntity->entityID;
    return NativeOwnerAccess{std::move(transactions), std::move(puppet), ownerID};
}

} // namespace IronFixer::Detail
