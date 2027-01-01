#include <ironfixer/WorldCosmetic.hpp>

#include "NativeItemAccess.hpp"

#include <RED4ext/Scripting/Natives/Generated/ERenderingPlane.hpp>

#include <algorithm>

namespace IronFixer {

bool WorldCosmetic::SameGeometry(const WorldCosmetic& other) const
{
    return assembly.entityTemplate == other.assembly.entityTemplate &&
           assembly.entityAppearance == other.assembly.entityAppearance &&
           std::ranges::equal(
               assembly.components, other.assembly.components, [](const auto& a, const auto& b) {
                   return a.ordinal == b.ordinal && a.id.unk00 == b.id.unk00 &&
                          a.ownership == b.ownership && a.descriptor == b.descriptor &&
                          (!a.descriptor.placement ||
                           a.descriptor.placement->diagnosticVisualScale ==
                               b.descriptor.placement->diagnosticVisualScale);
               });
}

bool WorldCosmetic::HasFinish(RED4ext::CName finish) const
{
    return !finish.IsNone() && std::ranges::any_of(assembly.components, [&](const auto& entry) {
        const auto& part = entry.descriptor;
        return part.mesh && !part.appearancePath.IsEmpty() && part.appearanceName == finish;
    });
}

bool WorldCosmetic::SharesProvider(const WorldCosmetic& donor, RED4ext::CName finish,
                                   RED4ext::CName donorFinish) const
{
    if (finish == donorFinish || finish.IsNone() || donorFinish.IsNone() ||
        assembly.entityTemplate != donor.assembly.entityTemplate) {
        return false;
    }

    for (const auto& entry : assembly.components) {
        const auto& part = entry.descriptor;

        if (part.mesh && !part.appearancePath.IsEmpty() && part.appearanceName == finish &&
            std::ranges::any_of(donor.assembly.components, [&](const auto& candidate) {
                const auto& source = candidate.descriptor;
                return source.mesh && source.appearancePath == part.appearancePath &&
                       source.appearanceName == donorFinish;
            })) {
            return true;
        }
    }

    return false;
}

std::variant<WorldCosmetic, CosmeticStatus>
ReadMountedCosmetic(ItemOwnerContext context, const LifecycleToken& token,
                    std::vector<MountedAnimation>* animations)
{
    std::vector<MountedAnimation> observed;
    auto live = ReadLiveAssembly(context, token, animations ? &observed : nullptr);
    auto* assembly = std::get_if<LiveAssemblySnapshot>(&live);

    if (!assembly || assembly->entityTemplate.IsEmpty() || assembly->components.empty()) {
        return CosmeticStatus::MissingWeapon;
    }

    const auto& id = assembly->identity;
    const OwnedItemIdentity mounted{context, id.owner, id.item};
    std::optional<RED4ext::CName> appearance;
    const auto data = ReadTransactionAppearance(mounted, token, appearance);
    const auto* actual = std::get_if<OwnedItemIdentity>(&data);

    if (!actual || *actual != mounted || !appearance) {
        return CosmeticStatus::MissingData;
    }

    auto installed = ReadInstalledComposition(mounted, token);
    auto* parts = std::get_if<InstalledComposition>(&installed);

    if (!parts || parts->parts.empty()) {
        return CosmeticStatus::MissingParts;
    }

    const auto slots = ReadAttachedSlots(context, token);
    const auto* attached = std::get_if<AttachedSlots>(&slots);
    const RED4ext::TweakDBID right("AttachmentSlots.WeaponRight");

    if (!attached || attached->owner != id.owner ||
        std::ranges::count(attached->rows, right, &AttachedSlot::slot) != 1) {
        return CosmeticStatus::MissingSlot;
    }

    const auto& slot = *std::ranges::find(attached->rows, right, &AttachedSlot::slot);

    if (slot.entity != id.weapon || !slot.objectItem ||
        !ExactItemIDEqual(*slot.objectItem, id.item) || slot.spawning.tdbid.IsValid() ||
        token.stop_requested()) {
        return CosmeticStatus::ChangedTarget;
    }

    if (animations) {
        *animations = std::move(observed);
    }

    return WorldCosmetic{std::move(*assembly), std::move(*parts), slot.appearance, *appearance};
}

// [Temporary] W2k pins the roles as well as types because several arguments share a type.
namespace {
struct Argument {
    const char* name;
    const char* type;
    std::uint32_t size;
};

RED4ext::CBaseFunction* TransactionCall(const Detail::NativeOwnerAccess& owner, RED4ext::CName name,
                                        const char* result, unsigned required,
                                        std::initializer_list<Argument> arguments)
{
    auto* type = owner.transactions->GetType();
    auto* method = type ? type->GetFunction(name) : nullptr;

    if (!method || method->fullName != name || !method->flags.isNative || method->flags.isStatic ||
        !method->returnType || !method->returnType->type ||
        method->returnType->type->GetName() != RED4ext::CName(result) ||
        method->returnType->type->GetSize() !=
            (std::string_view(result) == "gameItemID" ? sizeof(RED4ext::ItemID) : sizeof(bool)) ||
        method->params.Size() != arguments.size()) {
        return nullptr;
    }

    unsigned index = 0;

    for (const auto& argument : arguments) {
        const auto* param = method->params[index];

        if (!param || !param->type || param->flags.isOut ||
            param->flags.isOptional != (index >= required) ||
            param->name != RED4ext::CName(argument.name) ||
            param->type->GetName() != RED4ext::CName(argument.type) ||
            param->type->GetSize() != argument.size) {
            return nullptr;
        }

        ++index;
    }

    return method;
}
} // namespace

std::optional<RED4ext::ItemID> ReadPreviewID(const OwnedItemIdentity& source,
                                             const LifecycleToken& token)
{
    auto* rtti = RED4ext::CRTTISystem::Get();

    if (!rtti || source.context != ItemOwnerContext::World || token.stop_requested()) {
        return {};
    }

    std::optional<RED4ext::CName> appearance;
    const auto lookup = ReadTransactionAppearance(source, token, appearance);
    const auto* exact = std::get_if<OwnedItemIdentity>(&lookup);
    auto owner = Detail::ReadAttachedOwner(*rtti, source.context, token);
    auto* access = std::get_if<Detail::NativeOwnerAccess>(&owner);

    if (!exact || *exact != source || !access || access->ownerID != source.owner) {
        return {};
    }

    auto item = source.item;
    RED4ext::ItemID preview{};
    auto* create = TransactionCall(*access, "CreatePreviewItemID", "gameItemID", 1,
                                   {{"itemID", "gameItemID", sizeof(item)}});
    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &item);

    if (!create || token.stop_requested() ||
        !RED4ext::ExecuteFunction(access->transactions.GetPtr(), create, &preview, args) ||
        !preview.tdbid.IsValid() || token.stop_requested()) {
        return {};
    }

    return preview;
}

PreviewVacancy CheckPreviewVacancy(const InstalledComposition& expected,
                                   const LifecycleToken& inventory)
{
    const auto& id = expected.identity;

    if (inventory.stop_requested() || id.context != ItemOwnerContext::InventoryPreview) {
        return PreviewVacancy::Unknown;
    }

    const auto retained = ReadInstalledComposition(id, inventory);
    const auto slots = ReadAttachedSlots(id.context, inventory);
    const auto* attached = std::get_if<AttachedSlots>(&slots);
    const RED4ext::TweakDBID right("AttachmentSlots.WeaponRight");

    if (!attached || attached->owner != id.owner || inventory.stop_requested() ||
        std::ranges::count(attached->rows, right, &AttachedSlot::slot) != 1) {
        return PreviewVacancy::Unknown;
    }

    const auto& row = *std::ranges::find(attached->rows, right, &AttachedSlot::slot);

    // Previous/active IDs can survive removal. Require affirmative vacancy, never a failed read.
    if (row.entity.hash || row.objectItem || row.spawning.tdbid.IsValid() ||
        row.appearance.tdbid.IsValid()) {
        return PreviewVacancy::Occupied;
    }

    const auto* item = std::get_if<InstalledComposition>(&retained);

    if (!item || item->identity != id) {
        return PreviewVacancy::ItemUnavailable;
    }

    return std::ranges::is_permutation(item->parts, expected.parts) ? PreviewVacancy::Empty
                                                                    : PreviewVacancy::PartsChanged;
}

PreviewStatus GivePreviewDonor(const OwnedItemIdentity& source, const OwnedItemIdentity& donor,
                               const LifecycleToken& inventory, const LifecycleToken& command)
{
    auto* rtti = RED4ext::CRTTISystem::Get();

    if (!rtti || source.context != ItemOwnerContext::World ||
        donor.context != ItemOwnerContext::InventoryPreview || source.owner == donor.owner ||
        command.stop_requested() || inventory.stop_requested()) {
        return PreviewStatus::Rejected;
    }

    const auto expected = ReadPreviewID(source, inventory);
    auto world = Detail::ReadAttachedOwner(*rtti, source.context, inventory);
    auto preview = Detail::ReadAttachedOwner(*rtti, donor.context, inventory);
    auto* player = std::get_if<Detail::NativeOwnerAccess>(&world);
    auto* puppet = std::get_if<Detail::NativeOwnerAccess>(&preview);

    if (!expected || !ExactItemIDEqual(*expected, donor.item) || !player || !puppet ||
        player->ownerID != source.owner || puppet->ownerID != donor.owner) {
        return PreviewStatus::Rejected;
    }

    auto data = Detail::ReadExactTransactionData(*rtti, *player, source.item);
    const Argument object{"obj", "handle:gameObject", sizeof(puppet->owner)};
    auto* give = TransactionCall(*puppet, "GivePreviewItemByItemData", "Bool", 2,
                                 {object, {"itemData", "handle:gameItemData", sizeof(data)}});
    auto item = donor.item;
    auto* has = TransactionCall(*puppet, "HasItem", "Bool", 2,
                                {object, {"itemID", "gameItemID", sizeof(item)}});
    RED4ext::StackArgs_t query;
    query.emplace_back(nullptr, &puppet->owner);
    query.emplace_back(nullptr, &item);
    bool present = true;

    if (!data || !give || !has || inventory.stop_requested() || command.stop_requested() ||
        !RED4ext::ExecuteFunction(puppet->transactions.GetPtr(), has, &present, query) || present ||
        inventory.stop_requested() || command.stop_requested()) {
        return PreviewStatus::Rejected;
    }

    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &puppet->owner);
    args.emplace_back(nullptr, &data);
    bool accepted = false;
    return RED4ext::ExecuteFunction(puppet->transactions.GetPtr(), give, &accepted, args) &&
                   accepted
               ? PreviewStatus::Accepted
               : PreviewStatus::Failed;
}

PreviewStatus ChangePreviewSlot(PreviewOperation operation, const WorldCosmetic& expected,
                                const OwnedItemIdentity& appearance,
                                const LifecycleToken& inventory, const LifecycleToken& command)
{
    constexpr auto context = ItemOwnerContext::InventoryPreview;
    const auto& id = expected.assembly.identity;
    auto* rtti = RED4ext::CRTTISystem::Get();

    if (!rtti || id.context != context ||
        expected.composition.identity != OwnedItemIdentity{context, id.owner, id.item} ||
        appearance.context != context || appearance.owner != id.owner ||
        !appearance.item.tdbid.IsValid() || inventory.stop_requested() ||
        command.stop_requested()) {
        return PreviewStatus::Rejected;
    }

    auto owner = Detail::ReadAttachedOwner(*rtti, context, inventory);
    auto* access = std::get_if<Detail::NativeOwnerAccess>(&owner);

    if (!access || access->ownerID != id.owner) {
        return PreviewStatus::Rejected;
    }

    RED4ext::TweakDBID slot("AttachmentSlots.WeaponRight");
    auto physical = id.item;
    auto visual = appearance.item;
    Detail::ScriptWeakHandle empty;
    RED4ext::CName garment{};
    auto scene = RED4ext::ERenderingPlane::RPl_Scene; // W1b preview add value.
    bool destroy = true;
    bool off = false;
    const Argument object{"obj", "handle:gameObject", sizeof(access->owner)};
    const Argument right{"slotID", "TweakDBID", sizeof(slot)};
    auto* remove = TransactionCall(*access, "RemoveItemFromSlot", "Bool", 2,
                                   {object,
                                    right,
                                    {"shouldDestroyEntity", "Bool", sizeof(bool)},
                                    {"keepWorldTransform", "Bool", sizeof(bool)},
                                    {"skipSendAnimEquipEvents", "Bool", sizeof(bool)}});
    auto* add = TransactionCall(*access, "AddItemToSlot", "Bool", 3,
                                {object,
                                 right,
                                 {"itemID", "gameItemID", sizeof(physical)},
                                 {"highPriority", "Bool", sizeof(bool)},
                                 {"itemObject", "whandle:gameItemObject", sizeof(empty)},
                                 {"plane", "ERenderingPlane", sizeof(scene)},
                                 {"keepWorldTransform", "Bool", sizeof(bool)},
                                 {"ignoreRestrictions", "Bool", sizeof(bool)},
                                 {"garmentAppearanceName", "CName", sizeof(garment)},
                                 {"appearanceItem", "gameItemID", sizeof(visual)},
                                 {"dontCacheEquippedItem", "Bool", sizeof(bool)}});

    if (!remove || !add) {
        return PreviewStatus::Rejected;
    }

    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &access->owner);
    args.emplace_back(nullptr, &slot);
    auto* method = add;
    bool uncached = true;

    if (operation == PreviewOperation::Remove) {
        const auto read = ReadMountedCosmetic(context, inventory);
        const auto* current = std::get_if<WorldCosmetic>(&read);

        if (!current || current->assembly.identity != id || !current->SameGeometry(expected) ||
            current->composition.parts != expected.composition.parts ||
            !ExactItemIDEqual(current->cosmetic, physical)) {
            return PreviewStatus::Rejected;
        }

        method = remove;
        args.emplace_back(nullptr, &destroy);
    } else {
        if (CheckPreviewVacancy(expected.composition, inventory) != PreviewVacancy::Empty) {
            return PreviewStatus::Rejected;
        }

        args.emplace_back(nullptr, &physical);
        args.emplace_back(nullptr, &off);
        args.emplace_back(nullptr, &empty);
        args.emplace_back(nullptr, &scene);
        args.emplace_back(nullptr, &off);
        args.emplace_back(nullptr, &off);
        args.emplace_back(nullptr, &garment);
        args.emplace_back(nullptr, &visual);

        if (operation == PreviewOperation::AddUncached) {
            args.emplace_back(nullptr, &uncached);
        }
    }

    if (inventory.stop_requested() || command.stop_requested()) {
        return PreviewStatus::Rejected;
    }

    bool accepted = false;
    return RED4ext::ExecuteFunction(access->transactions.GetPtr(), method, &accepted, args) &&
                   accepted
               ? PreviewStatus::Accepted
               : PreviewStatus::Failed;
}

CosmeticStatus RequestWorldCosmetic(const WorldCosmetic& expected, const WorldCosmetic& source,
                                    const LifecycleToken& target, const LifecycleToken& command)
{
    const auto& from = source.composition.identity;
    const auto& to = expected.composition.identity;

    if (target.stop_requested() || command.stop_requested()) {
        return CosmeticStatus::Cancelled;
    }

    if (from.context != ItemOwnerContext::World || to.context != from.context ||
        from.owner != to.owner ||
        source.assembly.entityTemplate != expected.assembly.entityTemplate) {
        return CosmeticStatus::ChangedSource;
    }

    const auto donor = ReadInstalledComposition(from, target);
    const auto* installed = std::get_if<InstalledComposition>(&donor);

    if (!installed || installed->parts != source.composition.parts) {
        return CosmeticStatus::ChangedSource;
    }

    auto* rtti = RED4ext::CRTTISystem::Get();

    if (!rtti) {
        return CosmeticStatus::SignatureMismatch;
    }

    auto owner = Detail::ReadAttachedOwner(*rtti, ItemOwnerContext::World, target);
    auto* access = std::get_if<Detail::NativeOwnerAccess>(&owner);

    if (!access || access->ownerID != to.owner) {
        return CosmeticStatus::ChangedTarget;
    }

    auto* type = access->transactions->GetType();
    auto* method = type ? type->GetFunction("ChangeItemAppearanceByItemID") : nullptr;
    auto* objectType = rtti->GetType("handle:gameObject");
    auto* itemType = rtti->GetType("gameItemID");

    if (!method || method->fullName != RED4ext::CName("ChangeItemAppearanceByItemID") ||
        !method->flags.isNative || method->flags.isStatic || method->returnType ||
        method->params.Size() != 3 || !objectType ||
        objectType->GetSize() != sizeof(Detail::ScriptHandle) || !itemType ||
        itemType->GetSize() != sizeof(RED4ext::ItemID)) {
        return CosmeticStatus::SignatureMismatch;
    }

    // Both trailing parameters are ItemID. Pin the observed roles as well as their types.
    const RED4ext::CName roles[] = {"obj", "itemID", "newItemID"};

    for (unsigned index = 0; index < 3; ++index) {
        const auto* param = method->params[index];

        if (!param || param->name != roles[index] || param->flags.isOut ||
            param->type != (index ? itemType : objectType)) {
            return CosmeticStatus::SignatureMismatch;
        }
    }

    const auto read = ReadMountedCosmetic(ItemOwnerContext::World, target);
    const auto* current = std::get_if<WorldCosmetic>(&read);

    if (!current || current->assembly.identity != expected.assembly.identity ||
        current->composition.identity != to ||
        current->composition.parts != expected.composition.parts ||
        current->transaction != expected.transaction ||
        !ExactItemIDEqual(current->cosmetic, expected.cosmetic) ||
        !current->SameGeometry(expected)) {
        return CosmeticStatus::ChangedTarget;
    }

    auto physical = to.item;
    auto visual = from.item;
    RED4ext::StackArgs_t args;
    args.emplace_back(objectType, &access->owner);
    args.emplace_back(itemType, &physical);
    args.emplace_back(itemType, &visual);

    if (target.stop_requested() || command.stop_requested()) {
        return CosmeticStatus::Cancelled;
    }

    return RED4ext::ExecuteFunction(access->transactions.GetPtr(), method, nullptr, args)
               ? CosmeticStatus::Dispatched
               : CosmeticStatus::InvocationFailed;
}

} // namespace IronFixer
