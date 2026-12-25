#include <ironfixer/RecordDiscovery.hpp>

#include <RED4ext/Scripting/Natives/Generated/game/data/Item_Record.hpp>
#include <ironfixer/PartCandidateView.hpp>

#include <utility>

namespace IronFixer {
namespace {

constexpr std::uint32_t maximumTags = 128;
constexpr std::uint32_t maximumSlotsPerList = 32;
constexpr std::uint32_t maximumCandidatesPerSlot = 256;
constexpr std::size_t maximumCandidateEdges = 1024;

RecordReadFailure Failure(RecordReadError error, RED4ext::TweakDBID id, RED4ext::CName getter = {})
{
    return {error, id, getter};
}

// The signatures were observed on both weapon and linked item records in E01/L.
// Check before invocation; never allow a changed reflected signature to write our storage.
template <class Value>
std::optional<RecordReadFailure> ReadSelector(RED4ext::IScriptable& record, RED4ext::TweakDBID id,
                                              RED4ext::CName getter,
                                              const RED4ext::rtti::IType* expected, Value& result)
{
    auto* type = record.GetType();
    auto* function = type ? type->GetFunction(getter) : nullptr;

    if (!function) {
        return Failure(RecordReadError::MissingMethod, id, getter);
    }

    if (!expected || expected->GetSize() != sizeof(Value) || function->flags.isStatic ||
        function->params.Size() != 0 || !function->returnType ||
        function->returnType->type != expected) {
        return Failure(RecordReadError::UnexpectedSignature, id, getter);
    }

    if (!RED4ext::ExecuteFunction(&record, function, &result)) {
        return Failure(RecordReadError::InvocationFailed, id, getter);
    }

    return std::nullopt;
}

RecordReadResult<ItemAppearanceRecord> ReadItemAppearance(RED4ext::TweakDBID id,
                                                          const LifecycleToken& token)
{
    auto* database = RED4ext::TweakDB::Get();
    auto* rtti = RED4ext::CRTTISystem::Get();

    if (!database || !rtti) {
        return Failure(RecordReadError::EngineUnavailable, id);
    }

    auto record = database->GetRecord(id);
    if (!record) {
        return Failure(RecordReadError::RecordNotFound, id);
    }

    const auto* expected = rtti->GetClass(RED4ext::gamedataItem_Record::NAME);
    const auto* actual = record->GetType();
    if (!expected || !actual || !actual->IsA(expected) ||
        expected->GetSize() != sizeof(RED4ext::gamedataItem_Record) ||
        actual->GetSize() < sizeof(RED4ext::gamedataItem_Record)) {
        return Failure(RecordReadError::WrongRecordType, id);
    }

    auto& native = static_cast<RED4ext::gamedataItem_Record&>(*record);
    if (native.recordID != id) {
        return Failure(RecordReadError::WrongRecordID, id);
    }

    ItemAppearanceRecord result{};
    result.recordID = native.recordID;

    const auto* nameType = rtti->GetType("CName");
    for (const auto& [getter, field] :
         {std::pair{"EntityName", &result.entityName},
          std::pair{"AppearanceResourceName", &result.appearanceResourceName},
          std::pair{"AppearanceName", &result.appearanceName}}) {
        if (token.stop_requested()) {
            return Failure(RecordReadError::Cancelled, id, getter);
        }

        if (auto failure = ReadSelector(native, id, getter, nameType, *field)) {
            return *failure;
        }
    }

    const auto* boolType = rtti->GetType("Bool");
    for (const auto& [getter, field] :
         {std::pair{"IsPart", &result.isPart}, std::pair{"UsesVariants", &result.usesVariants}}) {
        if (token.stop_requested()) {
            return Failure(RecordReadError::Cancelled, id, getter);
        }

        if (auto failure = ReadSelector(native, id, getter, boolType, *field)) {
            return *failure;
        }
    }

    if (token.stop_requested()) {
        return Failure(RecordReadError::Cancelled, id, "VisualTags");
    }

    RED4ext::DynArray<RED4ext::CName> tags;
    if (auto failure = ReadSelector(native, id, "VisualTags", rtti->GetType("array:CName"), tags)) {
        return *failure;
    }

    if (tags.Size() > maximumTags) {
        return Failure(RecordReadError::LimitExceeded, id, "VisualTags");
    }

    result.visualTags.reserve(tags.Size());
    for (const auto name : tags) {
        result.visualTags.push_back(name);
    }

    return result;
}

RecordReadResult<ConfiguredSlot>
CaptureSlot(const SlotRecordView& view, const LifecycleToken& token, std::size_t& totalCandidates)
{
    ConfiguredSlot result{};
    result.relationshipID = view.GetRecordID();

    if (token.stop_requested()) {
        return Failure(RecordReadError::Cancelled, result.relationshipID);
    }

    auto attachment = view.ReadAttachmentSlot();
    if (const auto* failure = std::get_if<RecordReadFailure>(&attachment)) {
        return *failure;
    }

    const auto& handle =
        std::get<RED4ext::Handle<RED4ext::gamedataAttachmentSlot_Record>>(attachment);
    if (handle) {
        auto slotName = ReadEntitySlotName(*handle);

        if (const auto* failure = std::get_if<RecordReadFailure>(&slotName)) {
            return *failure;
        }

        const auto& name = std::get<RED4ext::CString>(slotName);
        result.attachment =
            AttachmentSlotDescriptor{handle->recordID, std::string(name.c_str(), name.Length())};
    }

    auto preset = view.ReadPresetItemID();
    if (const auto* failure = std::get_if<RecordReadFailure>(&preset)) {
        return *failure;
    }
    result.presetItemID = std::get<std::optional<RED4ext::TweakDBID>>(preset);

    auto candidates = view.ReadCandidates();
    if (const auto* failure = std::get_if<RecordReadFailure>(&candidates)) {
        return *failure;
    }

    const auto& list = std::get<PartCandidateList>(candidates);
    if (list.Size() > maximumCandidatesPerSlot ||
        totalCandidates + list.Size() > maximumCandidateEdges) {
        return Failure(RecordReadError::LimitExceeded, result.relationshipID, "ItemPartList");
    }

    result.candidates.reserve(list.Size());
    for (const auto& weak : list) {
        if (token.stop_requested()) {
            return Failure(RecordReadError::Cancelled, result.relationshipID, "ItemPartList");
        }

        auto opened = PartCandidateView::Open(weak);
        if (const auto* failure = std::get_if<RecordReadFailure>(&opened)) {
            return *failure;
        }

        const auto& candidate = std::get<PartCandidateView>(opened);
        auto item = candidate.ReadItemID();

        if (const auto* failure = std::get_if<RecordReadFailure>(&item)) {
            return *failure;
        }

        auto weight = candidate.ReadWeight();
        if (const auto* failure = std::get_if<RecordReadFailure>(&weight)) {
            return *failure;
        }

        result.candidates.push_back({candidate.GetRecordID(),
                                     std::get<std::optional<RED4ext::TweakDBID>>(item),
                                     std::get<float>(weight)});
        ++totalCandidates;
    }

    return result;
}

template <class List>
std::optional<RecordReadFailure>
CaptureSlots(const RecordReadResult<List>& read, RED4ext::TweakDBID root, RED4ext::CName getter,
             const LifecycleToken& token, std::size_t& totalCandidates,
             std::vector<ConfiguredSlot>& result)
{
    if (const auto* failure = std::get_if<RecordReadFailure>(&read)) {
        return *failure;
    }

    const auto& list = std::get<List>(read);
    if (list.Size() > maximumSlotsPerList) {
        return Failure(RecordReadError::LimitExceeded, root, getter);
    }

    result.reserve(list.Size());
    for (const auto& weak : list) {
        if (token.stop_requested()) {
            return Failure(RecordReadError::Cancelled, root, getter);
        }

        auto opened = SlotRecordView::Open(weak);
        if (const auto* failure = std::get_if<RecordReadFailure>(&opened)) {
            return *failure;
        }

        auto slot = CaptureSlot(std::get<SlotRecordView>(opened), token, totalCandidates);
        if (const auto* failure = std::get_if<RecordReadFailure>(&slot)) {
            return *failure;
        }

        result.push_back(std::move(std::get<ConfiguredSlot>(slot)));
    }

    return std::nullopt;
}

RecordReadResult<WeaponSlotConfiguration> ReadWeaponSlots(RED4ext::TweakDBID id,
                                                          const LifecycleToken& token)
{
    auto opened = WeaponRecordView::Open(id);
    if (const auto* failure = std::get_if<RecordReadFailure>(&opened)) {
        return *failure;
    }

    const auto& weapon = std::get<WeaponRecordView>(opened);
    if (weapon.GetRecordID() != id) {
        return Failure(RecordReadError::WrongRecordID, id);
    }

    if (token.stop_requested()) {
        return Failure(RecordReadError::Cancelled, id);
    }

    WeaponSlotConfiguration result{id, {}, {}};
    std::size_t totalCandidates = 0;

    if (auto failure = CaptureSlots(weapon.ReadSlotPartList(), id, "SlotPartList", token,
                                    totalCandidates, result.baseSlots)) {
        return *failure;
    }

    if (token.stop_requested()) {
        return Failure(RecordReadError::Cancelled, id, "SlotPartListPreset");
    }

    if (auto failure = CaptureSlots(weapon.ReadSlotPartListPreset(), id, "SlotPartListPreset",
                                    token, totalCandidates, result.presetSlots)) {
        return *failure;
    }

    return result;
}

} // namespace

ItemAppearanceRequest MakeItemAppearanceRequest(PostNativeTask native, RED4ext::TweakDBID recordID)
{
    return MakeNativeRequest(std::move(native), [recordID](const LifecycleToken& token) {
        return ReadItemAppearance(recordID, token);
    });
}

WeaponSlotConfigurationRequest MakeWeaponSlotConfigurationRequest(PostNativeTask native,
                                                                  RED4ext::TweakDBID recordID)
{
    return MakeNativeRequest(std::move(native), [recordID](const LifecycleToken& token) {
        return ReadWeaponSlots(recordID, token);
    });
}

} // namespace IronFixer
