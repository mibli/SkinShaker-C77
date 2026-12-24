#pragma once

#include <ironfixer/RecordReadResult.hpp>

#include <RED4ext/Scripting/Natives/Generated/game/data/SlotItemPartListElement_Record.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/data/SlotItemPartPreset_Record.hpp>

namespace IronFixer {

using SlotPartList =
    RED4ext::DynArray<RED4ext::WeakHandle<RED4ext::gamedataSlotItemPartListElement_Record>>;

using SlotPartListPreset =
    RED4ext::DynArray<RED4ext::WeakHandle<RED4ext::gamedataSlotItemPartPreset_Record>>;

/**
 * [MainThread] Read-only access to a live weapon record. Retains one strong SDK handle.
 * All reads, copies, moves and destruction (including returned SDK arrays) stay on this thread.
 * Read methods invoke the engine on demand; no properties or RTTI pointers are cached.
 */
class WeaponRecordView {
  public:
    /** Resolves recordID once and checks its runtime weapon class. */
    [[nodiscard]] static RecordReadResult<WeaponRecordView> Open(RED4ext::TweakDBID recordID);

    /** Returns the native record ID directly, without invoking a reflected getter. */
    [[nodiscard]] RED4ext::TweakDBID GetRecordID() const noexcept;

    /** Reads the weapon entity name. */
    [[nodiscard]] RecordReadResult<RED4ext::CName> ReadEntityName() const;

    /** Reads the appearance resource alias. */
    [[nodiscard]] RecordReadResult<RED4ext::CName> ReadAppearanceResourceName() const;

    /** Reads the configured appearance name, including None. */
    [[nodiscard]] RecordReadResult<RED4ext::CName> ReadAppearanceName() const;

    /** Reads the visual tags into a caller-owned SDK array. */
    [[nodiscard]] RecordReadResult<RED4ext::DynArray<RED4ext::CName>> ReadVisualTags() const;

    /** Reads the ordered base slot relationships without locking the returned weak handles. */
    [[nodiscard]] RecordReadResult<SlotPartList> ReadSlotPartList() const;

    /** Reads the ordered preset slot relationships without locking the returned weak handles. */
    [[nodiscard]] RecordReadResult<SlotPartListPreset> ReadSlotPartListPreset() const;

  private:
    explicit WeaponRecordView(RED4ext::Handle<RED4ext::IScriptable> record);

    RED4ext::Handle<RED4ext::IScriptable> record;
};

} // namespace IronFixer
