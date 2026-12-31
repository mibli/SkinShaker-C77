#include <ironfixer/WorldCosmetic.hpp>

#include "NativeItemAccess.hpp"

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

std::variant<WorldCosmetic, CosmeticStatus> ReadWorldCosmetic(const LifecycleToken& token)
{
    constexpr auto world = ItemOwnerContext::World;
    auto live = ReadLiveAssembly(world, token);
    auto* assembly = std::get_if<LiveAssemblySnapshot>(&live);

    if (!assembly || assembly->entityTemplate.IsEmpty() || assembly->components.empty()) {
        return CosmeticStatus::MissingWeapon;
    }

    const auto& id = assembly->identity;
    const OwnedItemIdentity mounted{world, id.owner, id.item};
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

    const auto slots = ReadAttachedSlots(world, token);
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

    return WorldCosmetic{std::move(*assembly), std::move(*parts), slot.appearance, *appearance};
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

    const auto read = ReadWorldCosmetic(target);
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
