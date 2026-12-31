#pragma once

#include <ironfixer/ItemIdentity.hpp>
#include <ironfixer/NativeExecutionBoundary.hpp>

#include <RED4ext/GameEngine.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/Entity.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/Object.hpp>

namespace IronFixer::Detail {

// Native-only helpers: no handles or RTTI objects may escape the verified callback.
using ScriptHandle = RED4ext::Handle<RED4ext::IScriptable>;
using ScriptWeakHandle = RED4ext::WeakHandle<RED4ext::IScriptable>;
using RED4ext::rtti::ERTTIType;

enum class OwnerAccessError : std::uint8_t {
    InvalidContext,
    EngineUnavailable,
    SystemUnavailable,
    SignatureMismatch,
    InvocationFailed,
    OwnerUnavailable,
    OwnerNotAttached,
    InvalidOwner,
    Cancelled
};

struct OwnerAccessFailure {
    OwnerAccessError error;
    RED4ext::CName method;
};

struct NativeOwnerAccess {
    ScriptHandle transactions;
    ScriptHandle owner;
    RED4ext::ent::EntityID ownerID;
};

using OwnerAccess = std::variant<NativeOwnerAccess, OwnerAccessFailure>;

// [Temporary] W2k [VerifiedEngineContext] Borrow locally only after GetID matches item.
ScriptHandle ReadExactTransactionData(RED4ext::CRTTISystem& rtti, NativeOwnerAccess& owner,
                                      RED4ext::ItemID item);
ScriptHandle RegisteredSystem(RED4ext::CRTTISystem& rtti, const char* name);
const RED4ext::CClass* HandleInnerClass(const RED4ext::rtti::IType* type);
RED4ext::CBaseFunction* CheckedHandleGetter(RED4ext::IScriptable& object, RED4ext::CName name,
                                            const RED4ext::CClass& returnBase, std::uint32_t arity);
std::optional<ScriptHandle> InvokeHandle(RED4ext::IScriptable& object,
                                         RED4ext::CBaseFunction& function,
                                         RED4ext::StackArgs_t& args);
RED4ext::ent::Entity* CheckedEntity(const ScriptHandle& handle, const RED4ext::CClass* expected);
OwnerAccess ReadAttachedOwner(RED4ext::CRTTISystem& rtti, ItemOwnerContext context,
                              const LifecycleToken& token);

} // namespace IronFixer::Detail
