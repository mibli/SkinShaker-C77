#include <ironfixer/EquippedWeaponDiscovery.hpp>
#include <ironfixer/InstalledCompositionDiscovery.hpp>

#include <RED4ext/Scripting/Natives/Generated/game/data/EquipmentArea.hpp>

#include "NativeItemAccess.hpp"

#include <RED4ext/Scripting/Natives/Generated/game/InnerItemData.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/ItemData.hpp>

#include <array>

namespace IronFixer {
namespace {

using namespace Detail;
using DataRead = std::variant<ScriptHandle, InstalledCompositionFailure>;
using IdentityRead = std::variant<RED4ext::ItemID, InstalledCompositionFailure>;
constexpr std::uint32_t maximumInstalledParts = 64;

InstalledCompositionFailure Fail(InstalledCompositionError error, RED4ext::CName method = {},
                                 std::optional<std::uint32_t> occurrence = {},
                                 std::optional<RED4ext::ItemID> returnedItem = {})
{
    return {error, method, occurrence, returnedItem};
}

InstalledCompositionFailure OwnerFailure(const OwnerAccessFailure& failure)
{
    using Error = InstalledCompositionError;
    switch (failure.error) {
    case OwnerAccessError::InvalidContext:
        return Fail(Error::InvalidContext, failure.method);
    case OwnerAccessError::EngineUnavailable:
        return Fail(Error::EngineUnavailable, failure.method);
    case OwnerAccessError::SystemUnavailable:
        return Fail(Error::SystemUnavailable, failure.method);
    case OwnerAccessError::SignatureMismatch:
        return Fail(Error::SignatureMismatch, failure.method);
    case OwnerAccessError::InvocationFailed:
        return Fail(Error::InvocationFailed, failure.method);
    case OwnerAccessError::OwnerUnavailable:
        return Fail(Error::OwnerUnavailable, failure.method);
    case OwnerAccessError::OwnerNotAttached:
        return Fail(Error::OwnerNotAttached, failure.method);
    case OwnerAccessError::InvalidOwner:
        return Fail(Error::InvalidOwner, failure.method);
    case OwnerAccessError::Cancelled:
        return Fail(Error::Cancelled, failure.method);
    }

    return Fail(Error::InvalidOwner);
}

DataRead ReadTransactionData(RED4ext::CRTTISystem& rtti, NativeOwnerAccess& access,
                             RED4ext::ItemID item)
{
    constexpr auto getter = "GetItemData";
    const auto* dataClass = rtti.GetClass(RED4ext::game::ItemData::NAME);
    auto* function =
        dataClass ? CheckedHandleGetter(*access.transactions, getter, *dataClass, 2) : nullptr;

    if (!function || !function->params[0] || !function->params[1]) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    const auto* ownerParam = function->params[0];
    const auto* idParam = function->params[1];
    const auto* ownerClass = HandleInnerClass(ownerParam->type);
    const auto* actualOwner = access.owner->GetType();
    const auto* itemType = rtti.GetType("gameItemID");

    if (!ownerClass || !actualOwner || !actualOwner->IsA(ownerClass) || !itemType ||
        itemType->GetSize() != sizeof(item) || idParam->type != itemType ||
        ownerParam->flags.isOut || idParam->flags.isOut) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    ScriptWeakHandle weak(access.owner);
    RED4ext::StackArgs_t args;
    if (ownerParam->type->GetType() == ERTTIType::WeakHandle) {
        args.emplace_back(ownerParam->type, &weak);
    } else {
        args.emplace_back(ownerParam->type, &access.owner);
    }

    args.emplace_back(idParam->type, &item);
    auto data = InvokeHandle(*access.transactions, *function, args);
    if (!data) {
        return Fail(InstalledCompositionError::InvocationFailed, getter);
    }

    if (!*data) {
        return Fail(InstalledCompositionError::ItemUnavailable, getter);
    }

    const auto* actual = (*data)->GetType();
    if (!actual || !actual->IsA(dataClass)) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    return std::move(*data);
}

IdentityRead ReadDataID(RED4ext::CRTTISystem& rtti, RED4ext::IScriptable& data)
{
    const auto* type = rtti.GetType("gameItemID");
    auto* actual = data.GetType();

    for (const auto* getter : {"GetID", "GetItemID"}) {
        auto* method = actual ? actual->GetFunction(getter) : nullptr;
        if (!method || method->flags.isStatic || method->params.Size() != 0 ||
            !method->returnType || method->returnType->type != type || !type ||
            type->GetSize() != sizeof(RED4ext::ItemID)) {
            continue;
        }

        RED4ext::ItemID id{};
        if (!RED4ext::ExecuteFunction(&data, method, &id)) {
            return Fail(InstalledCompositionError::InvocationFailed, getter);
        }

        if (!id.tdbid.IsValid()) {
            return Fail(InstalledCompositionError::InvalidItemIdentity, getter, {}, id);
        }

        return id;
    }

    return Fail(InstalledCompositionError::SignatureMismatch, "GetID");
}

template <class Value>
std::optional<Value> ReadInnerGetter(RED4ext::CClass& inner, void* element, const char* getter,
                                     const RED4ext::rtti::IType* expected)
{
    auto* function = inner.GetFunction(getter);
    if (!element || !expected || expected->GetSize() != sizeof(Value) || !function ||
        !function->flags.isStatic || !function->flags.isNative || function->params.Size() != 1 ||
        !function->params[0] || function->params[0]->flags.isOut || !function->returnType ||
        function->returnType->type != expected) {
        return std::nullopt;
    }

    auto* parameter = function->params[0]->type;
    RED4ext::StackArgs_t args;
    alignas(RED4ext::CRTTIScriptReferenceType)
        std::array<std::byte, sizeof(RED4ext::CRTTIScriptReferenceType)>
            referenceStorage{};

    if (parameter == &inner) {
        args.emplace_back(parameter, element);
    } else if (parameter && parameter->GetType() == ERTTIType::ScriptReference &&
               parameter->GetSize() == sizeof(RED4ext::ScriptRef<void>) &&
               static_cast<const RED4ext::CRTTIScriptReferenceType*>(parameter)->innerType ==
                   &inner) {
        // InnerItemData is opaque. Use the verified SDK script-reference construction.
        auto* reference = RED4ext::CRTTIScriptReferenceType::New(referenceStorage.data(), &inner);
        reference->Set(&inner, element);
        args.emplace_back(parameter, reference);
    } else {
        return std::nullopt;
    }

    Value result{};
    return RED4ext::ExecuteFunction(static_cast<void*>(nullptr), function, &result, args)
               ? std::optional<Value>(result)
               : std::nullopt;
}

std::optional<InstalledCompositionFailure> ReadParts(RED4ext::CRTTISystem& rtti,
                                                     RED4ext::IScriptable& data,
                                                     std::vector<InstalledPart>& parts,
                                                     const LifecycleToken& token)
{
    constexpr auto getter = "GetItemParts";
    auto* inner = rtti.GetClass(RED4ext::game::InnerItemData::NAME);
    auto* actual = data.GetType();
    auto* function = actual ? actual->GetFunction(getter) : nullptr;

    // M/N verified the out-array convention. Do not speculatively fall back to another call.
    if (!inner || inner->GetSize() != sizeof(RED4ext::game::InnerItemData) || !function ||
        function->flags.isStatic || function->params.Size() != 1 || function->returnType ||
        !function->params[0] || !function->params[0]->flags.isOut) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    auto* type = function->params[0]->type;
    if (!type || type->GetType() != ERTTIType::Array ||
        type->GetSize() != sizeof(RED4ext::DynArray<RED4ext::CName>)) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    const auto* array = static_cast<const RED4ext::CRTTIBaseArrayType*>(type);
    if (array->GetInnerType() != inner) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    // RTTI owns construction/destruction of the array and opaque elements.
    RED4ext::Variant output;
    if (!output.Init(type) || !output.GetDataPtr()) {
        return Fail(InstalledCompositionError::InvocationFailed, getter);
    }

    RED4ext::StackArgs_t args{{type, output.GetDataPtr()}};
    if (!RED4ext::ExecuteFunction(&data, function, nullptr, args)) {
        return Fail(InstalledCompositionError::InvocationFailed, getter);
    }

    const auto count = array->GetLength(output.GetDataPtr());
    if (count > maximumInstalledParts) {
        return Fail(InstalledCompositionError::LimitExceeded, getter);
    }

    const auto* slotType = rtti.GetType("TweakDBID");
    const auto* itemType = rtti.GetType("gameItemID");
    parts.reserve(count);

    for (std::uint32_t index = 0; index < count; ++index) {
        if (token.stop_requested()) {
            return Fail(InstalledCompositionError::Cancelled, getter);
        }

        auto* element = array->GetElement(output.GetDataPtr(), index);
        const auto slot =
            ReadInnerGetter<RED4ext::TweakDBID>(*inner, element, "GetSlotID", slotType);
        if (!slot || !slot->IsValid()) {
            return Fail(InstalledCompositionError::InvalidPart, "GetSlotID", index);
        }

        const auto id = ReadInnerGetter<RED4ext::ItemID>(*inner, element, "GetItemID", itemType);
        if (!id || !id->tdbid.IsValid()) {
            return Fail(InstalledCompositionError::InvalidPart, "GetItemID", index);
        }

        parts.push_back({*slot, *id});
    }

    return std::nullopt;
}

} // namespace

InstalledCompositionRead ReadInstalledComposition(const OwnedItemIdentity& identity,
                                                  const LifecycleToken& token)
{
    if (identity.context != ItemOwnerContext::World &&
        identity.context != ItemOwnerContext::InventoryPreview) {
        return Fail(InstalledCompositionError::InvalidContext);
    }

    if (!identity.owner) {
        return Fail(InstalledCompositionError::InvalidOwner);
    }

    if (!identity.item.tdbid.IsValid()) {
        return Fail(InstalledCompositionError::InvalidItemIdentity);
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return Fail(InstalledCompositionError::EngineUnavailable);
    }

    auto lookup = ReadAttachedOwner(*rtti, identity.context, token);
    if (const auto* failure = std::get_if<OwnerAccessFailure>(&lookup)) {
        return OwnerFailure(*failure);
    }

    auto& owner = std::get<NativeOwnerAccess>(lookup);
    if (owner.ownerID != identity.owner) {
        return Fail(InstalledCompositionError::OwnerMismatch);
    }

    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    auto dataRead = ReadTransactionData(*rtti, owner, identity.item);
    if (const auto* failure = std::get_if<InstalledCompositionFailure>(&dataRead)) {
        return *failure;
    }

    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    auto& data = std::get<ScriptHandle>(dataRead);
    auto idRead = ReadDataID(*rtti, *data);
    if (const auto* failure = std::get_if<InstalledCompositionFailure>(&idRead)) {
        return *failure;
    }

    const auto& id = std::get<RED4ext::ItemID>(idRead);
    if (!ExactItemIDEqual(id, identity.item)) {
        return Fail(InstalledCompositionError::ReturnedIdentityMismatch, "GetID", {}, id);
    }

    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    InstalledComposition result{identity, {}};
    if (auto failure = ReadParts(*rtti, *data, result.parts, token)) {
        return *failure;
    }

    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    // Revalidate the retained owner's identity and item-data identity before delivering values.
    // The returned array is an observation, not an engine transaction or live membership lock.
    auto idAgain = ReadDataID(*rtti, *data);
    const auto* exact = std::get_if<RED4ext::ItemID>(&idAgain);
    const auto* entity = CheckedEntity(owner.owner, rtti->GetClass(RED4ext::ent::Entity::NAME));
    if (!exact || !ExactItemIDEqual(*exact, identity.item) || !entity ||
        entity->entityID != identity.owner || entity->status != RED4ext::EntityStatus::Attached) {
        return Fail(InstalledCompositionError::ChangedDuringRead);
    }

    return result;
}

namespace {

OwnedItemLookupRead ReadOwnedItemIdentity(const OwnedItemIdentity& query,
                                          const LifecycleToken& token,
                                          std::optional<RED4ext::CName>* appearance = nullptr)
{
    if (!query.owner || !query.item.tdbid.IsValid()) {
        return Fail(InstalledCompositionError::InvalidItemIdentity);
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return Fail(InstalledCompositionError::EngineUnavailable);
    }

    auto lookup = ReadAttachedOwner(*rtti, query.context, token);
    if (const auto* failure = std::get_if<OwnerAccessFailure>(&lookup)) {
        return OwnerFailure(*failure);
    }

    auto& owner = std::get<NativeOwnerAccess>(lookup);
    if (owner.ownerID != query.owner) {
        return Fail(InstalledCompositionError::OwnerMismatch);
    }

    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    auto dataRead = ReadTransactionData(*rtti, owner, query.item);
    if (const auto* failure = std::get_if<InstalledCompositionFailure>(&dataRead)) {
        return *failure;
    }

    const auto& data = std::get<ScriptHandle>(dataRead);
    auto identity = ReadDataID(*rtti, *data);
    if (const auto* failure = std::get_if<InstalledCompositionFailure>(&identity)) {
        return *failure;
    }

    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    // [Temporary] W2b. Use the reflected getter only for an exact, owner-local item.
    if (appearance && ExactItemIDEqual(query.item, std::get<RED4ext::ItemID>(identity))) {
        auto* type = owner.transactions->GetType();
        auto* method = type ? type->GetFunction("GetItemAppearance") : nullptr;
        auto* objectType = rtti->GetType("handle:gameObject");
        auto* itemType = rtti->GetType("gameItemID");
        auto* nameType = rtti->GetType("CName");

        if (method && !method->flags.isStatic && method->params.Size() == 2 && method->params[0] &&
            method->params[1] && method->returnType && objectType &&
            objectType->GetSize() == sizeof(ScriptHandle) && itemType &&
            itemType->GetSize() == sizeof(query.item) && nameType &&
            nameType->GetSize() == sizeof(RED4ext::CName) &&
            method->params[0]->type == objectType && method->params[1]->type == itemType &&
            !method->params[0]->flags.isOut && !method->params[1]->flags.isOut &&
            method->returnType->type == nameType) {
            RED4ext::StackArgs_t args;
            auto item = query.item;
            RED4ext::CName value{};
            args.emplace_back(objectType, &owner.owner);
            args.emplace_back(itemType, &item);

            if (RED4ext::ExecuteFunction(owner.transactions.GetPtr(), method, &value, args)) {
                *appearance = value;
            }
        }
    }

    const auto* entity = CheckedEntity(owner.owner, rtti->GetClass(RED4ext::ent::Entity::NAME));
    if (!entity || entity->entityID != query.owner ||
        entity->status != RED4ext::EntityStatus::Attached) {
        return Fail(InstalledCompositionError::ChangedDuringRead);
    }

    return OwnedItemIdentity{query.context, query.owner, std::get<RED4ext::ItemID>(identity)};
}

// CClass::GetFunction only compares short names. Select the observed public
// overload by its full reflected name, preserving normal class inheritance.
RED4ext::CClassFunction* FindMethodByFullName(const RED4ext::CClass* type, RED4ext::CName name)
{
    for (auto* current = type; current; current = current->parent) {
        for (auto* function : current->funcs) {
            if (function && function->fullName == name) {
                return function;
            }
        }
    }

    return nullptr;
}

RED4ext::CClass* ResolveScriptClass(RED4ext::CRTTISystem& rtti, const char* name)
{
    auto* direct = rtti.GetClass(name);
    return direct ? direct : rtti.GetClassByScriptName(name);
}

// The observed script system exposes a checked instance method for player data.
DataRead ReadPlayerEquipmentData(RED4ext::CRTTISystem& rtti, NativeOwnerAccess& access,
                                 RED4ext::IScriptable& system)
{
    constexpr auto getter = "GetPlayerData";
    const auto* dataClass = ResolveScriptClass(rtti, "EquipmentSystemPlayerData");
    auto* systemType = system.GetType();
    auto* function = systemType ? systemType->GetFunction(getter) : nullptr;

    if (!systemType || !dataClass || !function) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    if (function->flags.isStatic || function->params.Size() != 1 || !function->params[0] ||
        function->params[0]->flags.isOut || !function->returnType) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    auto* param = function->params[0]->type;
    const auto* ownerClass = HandleInnerClass(param);
    const auto* actual = access.owner->GetType();
    const auto* returnClass = HandleInnerClass(function->returnType->type);
    if (!ownerClass || !actual || !actual->IsA(ownerClass)) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    if (!returnClass || !returnClass->IsA(dataClass)) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    ScriptWeakHandle weak(access.owner);
    RED4ext::StackArgs_t args;
    if (param->GetType() == ERTTIType::WeakHandle) {
        args.emplace_back(param, &weak);
    } else {
        args.emplace_back(param, &access.owner);
    }

    auto result = InvokeHandle(system, *function, args);
    if (!result) {
        return Fail(InstalledCompositionError::InvocationFailed, getter);
    }

    auto& data = *result;
    const auto* type = data ? data->GetType() : nullptr;

    if (!type || !type->IsA(dataClass)) {
        return Fail(InstalledCompositionError::SystemUnavailable, getter);
    }

    return std::move(data);
}

DataRead ReadEquipmentData(RED4ext::CRTTISystem& rtti, NativeOwnerAccess& access)
{
    constexpr auto getter = "Get";
    auto container = RegisteredSystem(rtti, "gameIScriptableSystemsContainer");
    if (!container) {
        container = RegisteredSystem(rtti, "gameScriptableSystemsContainer");
    }

    const auto* expected = ResolveScriptClass(rtti, "EquipmentSystem");
    auto* actual = container ? container->GetType() : nullptr;
    auto* function = actual ? actual->GetFunction(getter) : nullptr;

    if (!container || !expected) {
        return Fail(InstalledCompositionError::SystemUnavailable, getter);
    }

    auto* nameType = rtti.GetType("CName");
    RED4ext::CName systemName("EquipmentSystem");
    if (!function || function->flags.isStatic || function->params.Size() != 1 ||
        !function->params[0] || function->params[0]->flags.isOut || !nameType ||
        nameType->GetSize() != sizeof(systemName) || function->params[0]->type != nameType ||
        !function->returnType) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    // Get returns a base scriptable system handle; check the actual object below.
    const auto* returnClass = HandleInnerClass(function->returnType->type);
    if (!returnClass || (!expected->IsA(returnClass) && !returnClass->IsA(expected))) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    RED4ext::StackArgs_t args{{nameType, &systemName}};
    auto system = InvokeHandle(*container, *function, args);
    if (!system) {
        return Fail(InstalledCompositionError::InvocationFailed, getter);
    }

    const auto& handle = *system;
    auto* type = handle ? handle->GetType() : nullptr;

    if (!type || !type->IsA(expected)) {
        return Fail(InstalledCompositionError::SystemUnavailable, getter);
    }

    return ReadPlayerEquipmentData(rtti, access, *handle);
}

IdentityRead ReadEquipmentItem(RED4ext::CRTTISystem& rtti, RED4ext::IScriptable& data,
                               std::int32_t index)
{
    constexpr auto getter = "GetItemInEquipSlot";
    constexpr auto fullName = "GetItemInEquipSlot;gamedataEquipmentAreaInt32";
    auto* function = FindMethodByFullName(data.GetType(), fullName);
    auto* enumType = rtti.GetType("gamedataEquipmentArea");
    auto* indexType = rtti.GetType("Int32");
    const auto* itemType = rtti.GetType("gameItemID");
    auto area = RED4ext::game::data::EquipmentArea::Weapon;

    if (!function || function->flags.isStatic || function->params.Size() != 2 ||
        !function->params[0] || !function->params[1] || function->params[0]->flags.isOut ||
        function->params[1]->flags.isOut || !enumType || enumType->GetSize() != sizeof(area) ||
        enumType->GetType() != ERTTIType::Enum || !indexType ||
        indexType->GetSize() != sizeof(index) || !itemType ||
        itemType->GetSize() != sizeof(RED4ext::ItemID) || function->params[0]->type != enumType ||
        function->params[1]->type != indexType || !function->returnType ||
        function->returnType->type != itemType) {
        return Fail(InstalledCompositionError::SignatureMismatch, getter);
    }

    RED4ext::ItemID item{};
    RED4ext::StackArgs_t args{{enumType, &area}, {indexType, &index}};
    if (!RED4ext::ExecuteFunction(&data, function, &item, args)) {
        return Fail(InstalledCompositionError::InvocationFailed, getter);
    }

    return item;
}

EquippedWeaponRead ReadEquipmentSlot(RED4ext::CRTTISystem& rtti, NativeOwnerAccess& owner,
                                     RED4ext::IScriptable& data, std::int32_t index,
                                     const LifecycleToken& token)
{
    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    auto rawRead = ReadEquipmentItem(rtti, data, index);
    if (const auto* failure = std::get_if<InstalledCompositionFailure>(&rawRead)) {
        return *failure;
    }

    const auto raw = std::get<RED4ext::ItemID>(rawRead);

    EquippedWeaponSlot slot{index, owner.ownerID, {}};
    if (raw.tdbid.IsValid()) {
        auto transaction = ReadTransactionData(rtti, owner, raw);
        if (const auto* failure = std::get_if<InstalledCompositionFailure>(&transaction)) {
            return *failure;
        }

        auto canonical = ReadDataID(rtti, *std::get<ScriptHandle>(transaction));
        if (const auto* failure = std::get_if<InstalledCompositionFailure>(&canonical)) {
            return *failure;
        }

        const auto id = std::get<RED4ext::ItemID>(canonical);
        if (id.tdbid != raw.tdbid) {
            return Fail(InstalledCompositionError::ReturnedIdentityMismatch, "GetID", {}, id);
        }

        slot.item = OwnedItemIdentity{ItemOwnerContext::World, owner.ownerID, id};
    }

    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    const auto checked = ReadEquipmentItem(rtti, data, index);
    const auto* actual = std::get_if<RED4ext::ItemID>(&checked);
    const auto* entity = CheckedEntity(owner.owner, rtti.GetClass(RED4ext::ent::Entity::NAME));
    if (!actual || !ExactItemIDEqual(*actual, raw) || !entity || entity->entityID != slot.owner ||
        entity->status != RED4ext::EntityStatus::Attached) {
        return Fail(InstalledCompositionError::ChangedDuringRead, "GetItemInEquipSlot");
    }

    return slot;
}

} // namespace

Detail::ScriptHandle Detail::ReadExactTransactionData(RED4ext::CRTTISystem& rtti,
                                                      NativeOwnerAccess& owner,
                                                      RED4ext::ItemID item)
{
    auto lookup = ReadTransactionData(rtti, owner, item);
    auto* data = std::get_if<ScriptHandle>(&lookup);

    if (!data) {
        return {};
    }

    const auto identity = ReadDataID(rtti, **data);
    const auto* actual = std::get_if<RED4ext::ItemID>(&identity);
    return actual && ExactItemIDEqual(*actual, item) ? *data : ScriptHandle{};
}

OwnedItemLookupRead ReadTransactionAppearance(const OwnedItemIdentity& query,
                                              const LifecycleToken& token,
                                              std::optional<RED4ext::CName>& appearance)
{
    appearance.reset();
    return ReadOwnedItemIdentity(query, token, &appearance);
}

InstalledCompositionRequest MakeInstalledCompositionRequest(PostNativeTask native,
                                                            OwnedItemIdentity identity)
{
    return MakeNativeRequest(std::move(native), [identity](const LifecycleToken& token) {
        return ReadInstalledComposition(identity, token);
    });
}

OwnedItemLookupRequest MakeOwnedItemLookupRequest(PostNativeTask native, OwnedItemIdentity query)
{
    return MakeNativeRequest(std::move(native), [query](const LifecycleToken& token) {
        return ReadOwnedItemIdentity(query, token);
    });
}

EquippedWeaponRead ReadEquippedWeapon(std::int32_t index, const LifecycleToken& token)
{
    // The consumer exposes the three ordinary weapon equipment slots only.
    if (index < 0 || index >= 3) {
        return Fail(InstalledCompositionError::InvalidEquipmentSlot);
    }

    if (token.stop_requested()) {
        return Fail(InstalledCompositionError::Cancelled);
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return Fail(InstalledCompositionError::EngineUnavailable);
    }

    auto lookup = ReadAttachedOwner(*rtti, ItemOwnerContext::World, token);
    if (const auto* failure = std::get_if<OwnerAccessFailure>(&lookup)) {
        return OwnerFailure(*failure);
    }

    auto& owner = std::get<NativeOwnerAccess>(lookup);
    auto equipment = ReadEquipmentData(*rtti, owner);
    if (const auto* failure = std::get_if<InstalledCompositionFailure>(&equipment)) {
        return *failure;
    }

    return ReadEquipmentSlot(*rtti, owner, *std::get<ScriptHandle>(equipment), index, token);
}

EquippedWeaponRequest MakeEquippedWeaponRequest(PostNativeTask native, std::int32_t index)
{
    return MakeNativeRequest(std::move(native), [index](const LifecycleToken& token) {
        return ReadEquippedWeapon(index, token);
    });
}

} // namespace IronFixer
