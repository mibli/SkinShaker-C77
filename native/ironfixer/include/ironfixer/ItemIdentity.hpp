#pragma once

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/EntityID.hpp>

namespace IronFixer {

/** Explicit owner source, independent of visible menus or a mounted weapon. */
enum class ItemOwnerContext : std::uint8_t { World, InventoryPreview };

/** Compare every observed ItemID field, including context-dependent flags. */
[[nodiscard]] inline bool ExactItemIDEqual(const RED4ext::ItemID& left,
                                           const RED4ext::ItemID& right) noexcept
{
    return left.tdbid == right.tdbid && left.rngSeed == right.rngSeed &&
           left.uniqueCounter == right.uniqueCounter && left.structure == right.structure &&
           left.flags == right.flags;
}

/** One contextual item identity under an expected owner in this running session.
 * The caller supplies the actual owner ID and full ItemID; never normalize flags.
 */
struct OwnedItemIdentity {
    ItemOwnerContext context;
    RED4ext::ent::EntityID owner;
    RED4ext::ItemID item;

    [[nodiscard]] bool operator==(const OwnedItemIdentity& other) const noexcept
    {
        return context == other.context && owner == other.owner &&
               ExactItemIDEqual(item, other.item);
    }
};

} // namespace IronFixer
