#pragma once

#include <optional>

#include <ironfixer/WeaponRecordView.hpp>

#include <RED4ext/Scripting/Natives/Generated/game/data/AttachmentSlot_Record.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/data/ItemPartListElement_Record.hpp>

namespace IronFixer {

using PartCandidateList =
    RED4ext::DynArray<RED4ext::WeakHandle<RED4ext::gamedataItemPartListElement_Record>>;

/** Distinguishes the two native slot relationship classes. */
enum class SlotEntryKind : std::uint8_t {
    PartList,
    Preset,
};

/**
 * [MainThread] Read-only access to a slot relationship with one strong SDK handle.
 * All reads, copies, moves and destruction (including returned SDK values) stay on this thread.
 */
class SlotRecordView {
  public:
    /** Locks a typed weak base-slot handle; reports expiration rather than an empty view. */
    [[nodiscard]] static RecordReadResult<SlotRecordView>
    Open(const SlotPartList::ValueType& handle);

    /** Locks a typed weak preset-slot handle; reports expiration rather than an empty view. */
    [[nodiscard]] static RecordReadResult<SlotRecordView>
    Open(const SlotPartListPreset::ValueType& handle);

    /** Returns the relationship record's native ID, not the attachment slot ID. */
    [[nodiscard]] RED4ext::TweakDBID GetRecordID() const noexcept;

    /** Returns the native relationship kind established by the typed handle. */
    [[nodiscard]] SlotEntryKind GetKind() const noexcept;

    /** Reads the attachment slot handle; a successful null handle remains distinct from failure. */
    [[nodiscard]] RecordReadResult<RED4ext::Handle<RED4ext::gamedataAttachmentSlot_Record>>
    ReadAttachmentSlot() const;

    /** Reads the preset item ID, or nullopt for a base entry or a successful null preset handle. */
    [[nodiscard]] RecordReadResult<std::optional<RED4ext::TweakDBID>> ReadPresetItemID() const;

    /** Reads the ordered candidate relationships without locking their weak handles. */
    [[nodiscard]] RecordReadResult<PartCandidateList> ReadCandidates() const;

  private:
    SlotRecordView(RED4ext::Handle<RED4ext::gamedataTweakDBRecord> record, SlotEntryKind kind);

    RED4ext::Handle<RED4ext::gamedataTweakDBRecord> record;
    SlotEntryKind kind;
};

/**
 * [MainThread] Reads the technical entity slot name from an already resolved, live attachment slot.
 * The caller must retain its strong handle; the returned SDK string stays on this thread.
 */
[[nodiscard]] RecordReadResult<RED4ext::CString>
ReadEntitySlotName(RED4ext::gamedataAttachmentSlot_Record& slot);

} // namespace IronFixer
