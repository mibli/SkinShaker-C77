#pragma once

#include <ironfixer/SlotRecordView.hpp>

namespace IronFixer {

/**
 * [MainThread] Read-only access to one candidate record with one strong SDK handle.
 * All reads, copies, moves and destruction stay on this thread.
 */
class PartCandidateView {
  public:
    /** Locks a typed weak candidate handle; reports expiration rather than an empty view. */
    [[nodiscard]] static RecordReadResult<PartCandidateView>
    Open(const PartCandidateList::ValueType& handle);

    /** Returns the native candidate record ID without invoking a reflected getter. */
    [[nodiscard]] RED4ext::TweakDBID GetRecordID() const noexcept;

    /** Reads the candidate item ID; nullopt means the native getter returned a null handle. */
    [[nodiscard]] RecordReadResult<std::optional<RED4ext::TweakDBID>> ReadItemID() const;

    /** Reads the raw configured weight, not a selection probability. */
    [[nodiscard]] RecordReadResult<float> ReadWeight() const;

  private:
    explicit PartCandidateView(RED4ext::Handle<RED4ext::gamedataItemPartListElement_Record> record);

    RED4ext::Handle<RED4ext::gamedataItemPartListElement_Record> record;
};

} // namespace IronFixer
