#include "RecordProbe.hpp"

#include <string>

#include <ironfixer/PartCandidateView.hpp>

namespace SkinShaker {
namespace {

std::string DescribeValue(RED4ext::CName name)
{
    if (name.IsNone()) {
        return "None";
    }

    const auto* text = name.ToString();

    if (text && *text) {
        return text;
    }

    return fmt::format("CName(hash=0x{:016X})", name.hash);
}

std::string DescribeValue(RED4ext::TweakDBID recordID)
{
    return fmt::format("TweakDBID(hash=0x{:08X}, length={})", recordID.name.hash,
                       recordID.name.length);
}

std::string DescribeValue(const std::optional<RED4ext::TweakDBID>& recordID)
{
    return recordID ? DescribeValue(*recordID) : "null handle";
}

std::string DescribeValue(const RED4ext::DynArray<RED4ext::CName>& names)
{
    std::string text = "[";

    for (auto name : names) {
        if (text.size() > 1) {
            text += ", ";
        }

        text += DescribeValue(name);
    }

    return text + "]";
}

std::string DescribeValue(const RED4ext::CString& text)
{
    return fmt::format("\"{}\"", std::string_view(text.c_str(), text.Length()));
}

std::string DescribeValue(float weight)
{
    return fmt::format("{}", weight);
}

const char* DescribeError(IronFixer::RecordReadError error)
{
    switch (error) {
    case IronFixer::RecordReadError::EngineUnavailable:
        return "database or RTTI unavailable";
    case IronFixer::RecordReadError::RecordNotFound:
        return "record not found";
    case IronFixer::RecordReadError::WrongRecordType:
        return "not a weapon record";
    case IronFixer::RecordReadError::ExpiredHandle:
        return "weak handle could not be locked";
    case IronFixer::RecordReadError::MissingMethod:
        return "missing getter";
    case IronFixer::RecordReadError::InvocationFailed:
        return "invocation failed";
    }

    return "unknown read error";
}

// [Temporary] Read outcomes are reported in the consumer rather than retained in the views.
template <typename Value>
const Value* ReportFailure(spdlog::logger& logger, const IronFixer::RecordReadResult<Value>& result,
                           const char* context)
{
    if (const auto* failure = std::get_if<IronFixer::RecordReadFailure>(&result)) {
        logger.warn("{}: {}; record={}; getter={}", context, DescribeError(failure->error),
                    DescribeValue(failure->recordID), DescribeValue(failure->getter));

        return nullptr;
    }

    return &std::get<Value>(result);
}

template <typename Value>
std::string DescribeRead(spdlog::logger& logger, const IronFixer::RecordReadResult<Value>& result,
                         const char* context)
{
    const auto* value = ReportFailure(logger, result, context);

    return value ? DescribeValue(*value) : "read failed";
}

template <typename Value>
void ReportRead(spdlog::logger& logger, const char* getter,
                const IronFixer::RecordReadResult<Value>& result)
{
    logger.info("  {}: {}", getter, DescribeRead(logger, result, getter));
}

void ReportCandidateList(spdlog::logger& logger, const IronFixer::SlotRecordView& slot)
{
    const auto result = slot.ReadCandidates();
    const auto* candidates = ReportFailure(logger, result, "ItemPartList");

    if (!candidates) {
        return;
    }

    logger.info("      ItemPartList: {} linked entries", candidates->Size());
    std::uint32_t index = 0;

    // The SDK array owns the weak handles. Open only one candidate view per iteration.
    for (const auto& handle : *candidates) {
        const auto candidateResult = IronFixer::PartCandidateView::Open(handle);
        const auto* candidate = ReportFailure(logger, candidateResult, "candidate");
        const auto candidateIndex = index++;

        if (!candidate) {
            continue;
        }

        const auto item = candidate->ReadItemID();
        const auto weight = candidate->ReadWeight();
        logger.info("        [{}] {}; ItemHandle: {}; Weight: {}", candidateIndex,
                    DescribeValue(candidate->GetRecordID()),
                    DescribeRead(logger, item, "ItemHandle"),
                    DescribeRead(logger, weight, "Weight"));
    }
}

void ReportSlot(spdlog::logger& logger, const IronFixer::SlotRecordView& slot, std::uint32_t index)
{
    logger.info("    [{}] {}", index, DescribeValue(slot.GetRecordID()));

    {
        const auto result = slot.ReadAttachmentSlot();
        const auto* attachment = ReportFailure(logger, result, "SlotHandle");

        if (attachment && *attachment) {
            // The one strong attachment handle serves both the ID and name reads.
            logger.info("      SlotHandle: {}; EntitySlotName: {}",
                        DescribeValue((*attachment)->recordID),
                        DescribeRead(logger, IronFixer::ReadEntitySlotName(**attachment),
                                     "EntitySlotName"));
        } else if (attachment) {
            logger.warn("      SlotHandle: null handle");
        }
    }

    if (slot.GetKind() == IronFixer::SlotEntryKind::Preset) {
        logger.info("      ItemPartPresetHandle: {}",
                    DescribeRead(logger, slot.ReadPresetItemID(), "ItemPartPresetHandle"));
    }

    ReportCandidateList(logger, slot);
}

template <typename Array>
void ReportSlotRelationship(spdlog::logger& logger, const char* getter,
                            const IronFixer::RecordReadResult<Array>& result)
{
    const auto* slots = ReportFailure(logger, result, getter);

    if (!slots) {
        return;
    }

    logger.info("  {}: {} linked entries", getter, slots->Size());
    std::uint32_t index = 0;

    for (const auto& handle : *slots) {
        const auto slotResult = IronFixer::SlotRecordView::Open(handle);
        const auto* slot = ReportFailure(logger, slotResult, getter);
        const auto slotIndex = index++;

        if (slot) {
            ReportSlot(logger, *slot, slotIndex);
        }
    }
}

} // namespace

void RunRecordViewProbe(spdlog::logger& logger)
{
    // [Temporary] Reference specimens from E01, not a production registry.
    constexpr const char* referenceRecords[] = {
        "Items.Base_Grad",
        "Items.Preset_Grad_Default",
        "Items.Preset_Grad_Panam",
    };

    logger.info("[Temporary] Record view probe started (read-only, SDK iterator traversal).");
    logger.flush();

    for (const auto* recordName : referenceRecords) {
        logger.info("Resolving {}.", recordName);

        const auto result = IronFixer::WeaponRecordView::Open(RED4ext::TweakDBID(recordName));
        const auto* weapon = ReportFailure(logger, result, recordName);

        if (!weapon) {
            continue;
        }

        logger.info("{}: resolved weapon record; {}", recordName,
                    DescribeValue(weapon->GetRecordID()));
        ReportRead(logger, "EntityName", weapon->ReadEntityName());
        ReportRead(logger, "AppearanceResourceName", weapon->ReadAppearanceResourceName());
        ReportRead(logger, "AppearanceName", weapon->ReadAppearanceName());
        ReportRead(logger, "VisualTags", weapon->ReadVisualTags());
        ReportSlotRelationship(logger, "SlotPartList", weapon->ReadSlotPartList());
        ReportSlotRelationship(logger, "SlotPartListPreset", weapon->ReadSlotPartListPreset());
    }

    logger.info("[Temporary] Record view probe completed.");
    logger.flush();
}

} // namespace SkinShaker
