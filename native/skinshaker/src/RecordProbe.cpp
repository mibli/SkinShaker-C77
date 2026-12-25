#include "RecordProbe.hpp"
#include "ExecutionHost.hpp"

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
        return "wrong record type";
    case IronFixer::RecordReadError::ExpiredHandle:
        return "weak handle could not be locked";
    case IronFixer::RecordReadError::MissingMethod:
        return "missing getter";
    case IronFixer::RecordReadError::InvocationFailed:
        return "invocation failed";
    case IronFixer::RecordReadError::UnexpectedSignature:
        return "unexpected getter signature";
    case IronFixer::RecordReadError::WrongRecordID:
        return "record identity mismatch";
    case IronFixer::RecordReadError::LimitExceeded:
        return "record traversal limit exceeded";
    case IronFixer::RecordReadError::Cancelled:
        return "cancelled";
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

namespace {

// [Temporary] A small, owned snapshot; the SDK view and CName conversion stay in the native call.
struct BoundaryValue {
    std::string alias;
    std::uint32_t nativeThread = 0;
};

using BoundaryFailure = std::variant<IronFixer::NativeRequestError, IronFixer::RecordReadError>;
using BoundaryRead = std::variant<BoundaryValue, IronFixer::RecordReadError>;
using BoundaryPipeline =
    IronFixer::Pipeline<std::string, BoundaryValue, BoundaryValue, BoundaryFailure>;
using BoundaryStep = IronFixer::StageResult<BoundaryFailure>;
using BoundaryResult = IronFixer::NativeResult<BoundaryRead>;

BoundaryRead ReadBoundaryValue(const std::string& recordName)
{
    const auto opened = IronFixer::WeaponRecordView::Open(RED4ext::TweakDBID(recordName.c_str()));

    if (const auto* failure = std::get_if<IronFixer::RecordReadFailure>(&opened)) {
        return failure->error;
    }

    const auto alias = std::get<IronFixer::WeaponRecordView>(opened).ReadAppearanceResourceName();

    if (const auto* failure = std::get_if<IronFixer::RecordReadFailure>(&alias)) {
        return failure->error;
    }

    return BoundaryValue{DescribeValue(std::get<RED4ext::CName>(alias)), GetCurrentThreadId()};
}

BoundaryStep ResumeBoundaryRead(BoundaryPipeline::Context& context, BoundaryResult result)
{
    if (const auto* failure = std::get_if<IronFixer::NativeRequestError>(&result)) {
        return IronFixer::StageFailure<BoundaryFailure>{*failure};
    }

    auto& read = std::get<BoundaryRead>(result);

    if (const auto* failure = std::get_if<IronFixer::RecordReadError>(&read)) {
        return IronFixer::StageFailure<BoundaryFailure>{*failure};
    }

    context.GetPayload() = std::move(std::get<BoundaryValue>(read));
    return IronFixer::Advance{};
}

const char* DescribeError(IronFixer::NativeRequestError error)
{
    return error == IronFixer::NativeRequestError::ContextUnavailable ? "context unavailable"
                                                                      : "native C++ exception";
}

} // namespace

std::optional<IronFixer::OperationHandle>
StartNativeBoundaryProbe(ExecutionHost& host, IronFixer::PostNativeTask native,
                         std::shared_ptr<spdlog::logger> logger)
{
    BoundaryPipeline pipeline(
        {[native = std::move(native)](BoundaryPipeline::Context& context) -> BoundaryStep {
            return context.Await<BoundaryResult>(
                IronFixer::MakeNativeRequest(
                    native,
                    [recordName = context.GetRecipe()](const IronFixer::LifecycleToken&) {
                        return ReadBoundaryValue(recordName);
                    }),
                ResumeBoundaryRead);
        }},
        [](BoundaryValue&& payload) { return std::move(payload); });

    // [Temporary] One E01 reference record, not a production resolver or selector registry.
    return host.Submit(
        pipeline, "Items.Preset_Grad_Default", {},
        [logger = std::move(logger)](BoundaryPipeline::Outcome outcome) {
            if (const auto* value = std::get_if<BoundaryValue>(&outcome)) {
                logger->info("[Temporary] Native boundary round trip complete; "
                             "alias={}; nativeThread={}; workerThread={}",
                             value->alias, value->nativeThread, GetCurrentThreadId());
            } else if (const auto* failed = std::get_if<BoundaryPipeline::Failed>(&outcome)) {
                if (const auto* reason = std::get_if<BoundaryFailure>(&failed->reason)) {
                    logger->warn(
                        "[Temporary] Native boundary failed; stage={}; {}", failed->stageIndex,
                        std::visit([](auto error) { return DescribeError(error); }, *reason));
                } else {
                    logger->warn(
                        "[Temporary] Native boundary pipeline error; stage={}; code={}",
                        failed->stageIndex,
                        static_cast<unsigned>(std::get<IronFixer::PipelineError>(failed->reason)));
                }
            } else {
                logger->info("[Temporary] Native boundary round trip cancelled.");
            }

            // This one-shot smoke result must be visible while the game is still running.
            logger->flush();
        });
}

} // namespace SkinShaker
