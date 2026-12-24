#include <ironfixer/PartCandidateView.hpp>

#include <utility>

#include <RED4ext/Scripting/Natives/Generated/game/data/Item_Record.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/data/WeaponItem_Record.hpp>

namespace IronFixer {
namespace {

using NativeRecord = RED4ext::gamedataTweakDBRecord;

RecordReadFailure Failure(RecordReadError error, RED4ext::TweakDBID recordID = {},
                          RED4ext::CName getter = {})
{
    return {.error = error, .recordID = recordID, .getter = getter};
}

// The signatures were confirmed in game 2.51. Resolve methods as needed
// through the SDK; no signature validation or persistent method-pointer cache.
template <typename Value>
RecordReadResult<Value> ReadReturnGetter(NativeRecord& record, RED4ext::CName getter)
{
    auto* function = record.GetType()->GetFunction(getter);

    if (!function) {
        return Failure(RecordReadError::MissingMethod, record.recordID, getter);
    }

    Value value{};

    if (!RED4ext::ExecuteFunction(&record, function, &value)) {
        return Failure(RecordReadError::InvocationFailed, record.recordID, getter);
    }

    return RecordReadResult<Value>(std::in_place_type<Value>, std::move(value));
}

template <typename Array>
RecordReadResult<Array> ReadRecordArray(NativeRecord& record, RED4ext::CName getter)
{
    auto* function = record.GetType()->GetFunction(getter);

    if (!function) {
        return Failure(RecordReadError::MissingMethod, record.recordID, getter);
    }

    Array records;
    // The SDK supplies the out-argument's RTTI type from the resolved function.
    RED4ext::StackArgs_t arguments{{nullptr, &records}};

    if (!RED4ext::ExecuteFunction(&record, function, nullptr, arguments)) {
        return Failure(RecordReadError::InvocationFailed, record.recordID, getter);
    }

    return RecordReadResult<Array>(std::in_place_type<Array>, std::move(records));
}

RecordReadResult<std::optional<RED4ext::TweakDBID>> ReadItemID(NativeRecord& record,
                                                               RED4ext::CName getter)
{
    const auto result =
        ReadReturnGetter<RED4ext::Handle<RED4ext::gamedataItem_Record>>(record, getter);

    if (const auto* failure = std::get_if<RecordReadFailure>(&result)) {
        return *failure;
    }

    const auto& item = std::get<RED4ext::Handle<RED4ext::gamedataItem_Record>>(result);

    if (!item) {
        return std::optional<RED4ext::TweakDBID>{};
    }

    return std::optional<RED4ext::TweakDBID>{item->recordID};
}

// Open() has already established the native weapon record class.
NativeRecord& AsWeaponRecord(const RED4ext::Handle<RED4ext::IScriptable>& record)
{
    return static_cast<NativeRecord&>(*record);
}

} // namespace

WeaponRecordView::WeaponRecordView(RED4ext::Handle<RED4ext::IScriptable> record)
    : record(std::move(record))
{
}

RecordReadResult<WeaponRecordView> WeaponRecordView::Open(RED4ext::TweakDBID recordID)
{
    auto* database = RED4ext::TweakDB::Get();
    auto* rtti = RED4ext::CRTTISystem::Get();

    if (!database || !rtti) {
        return Failure(RecordReadError::EngineUnavailable, recordID);
    }

    auto record = database->GetRecord(recordID);

    if (!record) {
        return Failure(RecordReadError::RecordNotFound, recordID);
    }

    auto* recordType = record->GetType();
    auto* weaponType = rtti->GetClass(RED4ext::gamedataWeaponItem_Record::NAME);

    if (!recordType || !weaponType || !recordType->IsA(weaponType)) {
        return Failure(RecordReadError::WrongRecordType, recordID);
    }

    return WeaponRecordView(std::move(record));
}

RED4ext::TweakDBID WeaponRecordView::GetRecordID() const noexcept
{
    return AsWeaponRecord(record).recordID;
}

RecordReadResult<RED4ext::CName> WeaponRecordView::ReadEntityName() const
{
    return ReadReturnGetter<RED4ext::CName>(AsWeaponRecord(record), "EntityName");
}

RecordReadResult<RED4ext::CName> WeaponRecordView::ReadAppearanceResourceName() const
{
    return ReadReturnGetter<RED4ext::CName>(AsWeaponRecord(record), "AppearanceResourceName");
}

RecordReadResult<RED4ext::CName> WeaponRecordView::ReadAppearanceName() const
{
    return ReadReturnGetter<RED4ext::CName>(AsWeaponRecord(record), "AppearanceName");
}

RecordReadResult<RED4ext::DynArray<RED4ext::CName>> WeaponRecordView::ReadVisualTags() const
{
    return ReadReturnGetter<RED4ext::DynArray<RED4ext::CName>>(AsWeaponRecord(record),
                                                               "VisualTags");
}

RecordReadResult<SlotPartList> WeaponRecordView::ReadSlotPartList() const
{
    return ReadRecordArray<SlotPartList>(AsWeaponRecord(record), "SlotPartList");
}

RecordReadResult<SlotPartListPreset> WeaponRecordView::ReadSlotPartListPreset() const
{
    return ReadRecordArray<SlotPartListPreset>(AsWeaponRecord(record), "SlotPartListPreset");
}

SlotRecordView::SlotRecordView(RED4ext::Handle<RED4ext::gamedataTweakDBRecord> record,
                               SlotEntryKind kind)
    : record(std::move(record)), kind(kind)
{
}

RecordReadResult<SlotRecordView> SlotRecordView::Open(const SlotPartList::ValueType& handle)
{
    auto record = handle.Lock();

    if (!record) {
        return Failure(RecordReadError::ExpiredHandle);
    }

    return SlotRecordView(RED4ext::Handle<NativeRecord>(std::move(record)),
                          SlotEntryKind::PartList);
}

RecordReadResult<SlotRecordView> SlotRecordView::Open(const SlotPartListPreset::ValueType& handle)
{
    auto record = handle.Lock();

    if (!record) {
        return Failure(RecordReadError::ExpiredHandle);
    }

    return SlotRecordView(RED4ext::Handle<NativeRecord>(std::move(record)), SlotEntryKind::Preset);
}

RED4ext::TweakDBID SlotRecordView::GetRecordID() const noexcept
{
    return record->recordID;
}

SlotEntryKind SlotRecordView::GetKind() const noexcept
{
    return kind;
}

RecordReadResult<RED4ext::Handle<RED4ext::gamedataAttachmentSlot_Record>>
SlotRecordView::ReadAttachmentSlot() const
{
    return ReadReturnGetter<RED4ext::Handle<RED4ext::gamedataAttachmentSlot_Record>>(*record,
                                                                                     "SlotHandle");
}

RecordReadResult<std::optional<RED4ext::TweakDBID>> SlotRecordView::ReadPresetItemID() const
{
    if (kind == SlotEntryKind::PartList) {
        return std::optional<RED4ext::TweakDBID>{};
    }

    return ReadItemID(*record, "ItemPartPresetHandle");
}

RecordReadResult<PartCandidateList> SlotRecordView::ReadCandidates() const
{
    return ReadRecordArray<PartCandidateList>(*record, "ItemPartList");
}

RecordReadResult<RED4ext::CString> ReadEntitySlotName(RED4ext::gamedataAttachmentSlot_Record& slot)
{
    return ReadReturnGetter<RED4ext::CString>(slot, "EntitySlotName");
}

PartCandidateView::PartCandidateView(
    RED4ext::Handle<RED4ext::gamedataItemPartListElement_Record> record)
    : record(std::move(record))
{
}

RecordReadResult<PartCandidateView>
PartCandidateView::Open(const PartCandidateList::ValueType& handle)
{
    auto record = handle.Lock();

    if (!record) {
        return Failure(RecordReadError::ExpiredHandle);
    }

    return PartCandidateView(std::move(record));
}

RED4ext::TweakDBID PartCandidateView::GetRecordID() const noexcept
{
    return record->recordID;
}

RecordReadResult<std::optional<RED4ext::TweakDBID>> PartCandidateView::ReadItemID() const
{
    return IronFixer::ReadItemID(*record, "ItemHandle");
}

RecordReadResult<float> PartCandidateView::ReadWeight() const
{
    return ReadReturnGetter<float>(*record, "Weight");
}

} // namespace IronFixer
