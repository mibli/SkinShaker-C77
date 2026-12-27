#include "ResolutionCoordinator.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <span>
#include <string>
#include <string_view>

namespace SkinShaker {
namespace {

using IronFixer::MeshTrialStatus;

const char* Label(MeshTrialStatus status)
{
    switch (status) {
    case MeshTrialStatus::DonorCaptured:
        return "donor captured";
    case MeshTrialStatus::ApplySubmitted:
        return "apply submitted (not verified); inspect decal then verify";
    case MeshTrialStatus::AppliedObserved:
        return "applied resource and descriptor observed";
    case MeshTrialStatus::RestoreSubmitted:
        return "restore submitted (not verified); inspect decal then verify";
    case MeshTrialStatus::RestoredObserved:
        return "original resource and descriptor observed; backing released";
    case MeshTrialStatus::Discarded:
        return "donor discarded";
    case MeshTrialStatus::InvalidPhase:
        return "invalid phase; no write";
    case MeshTrialStatus::AssemblyUnavailable:
        return "draw the intended weapon";
    case MeshTrialStatus::ComponentUnavailable:
        return "component absent, ambiguous, disabled or unsupported type";
    case MeshTrialStatus::IncompatibleDonor:
        return "incompatible donor identity, template, type or resource";
    case MeshTrialStatus::BindingMismatch:
        return "placement or skinning differs";
    case MeshTrialStatus::AppearanceMismatch:
        return "appearance or chunk mask differs";
    case MeshTrialStatus::SignatureMismatch:
        return "ChangeResource reflection signature mismatch";
    case MeshTrialStatus::ObservationChanged:
        return "exact observation changed; no further write";
    case MeshTrialStatus::EffectiveResourceNotObserved:
        return "effective resource or appearance not observed; do not restore yet";
    case MeshTrialStatus::InvocationUnconfirmed:
        return "submission unconfirmed; retain baseline; do not resubmit";
    case MeshTrialStatus::Cancelled:
        return "session ended";
    }
    return "unknown mesh trial result";
}

std::string DescribeName(RED4ext::CName name)
{
    const auto* label = name.ToString();
    return fmt::format("{}({:016X})", label && *label ? label : "?", name.hash);
}

void LogParameter(spdlog::logger& logger, std::string_view role,
                  const IronFixer::MeshRttiParameter& parameter)
{
    logger.info("[Temporary] [MR3] reflection {}; name={}; type={}; computed={}; inner={}; "
                "kind={}; size={}; alignment={}; optional={}; out={}",
                role, DescribeName(parameter.name), DescribeName(parameter.type),
                DescribeName(parameter.computedType), DescribeName(parameter.innerType),
                parameter.kind, parameter.size, parameter.alignment, parameter.optional,
                parameter.out);
}

void LogMethod(spdlog::logger& logger, const IronFixer::MeshMethodObservation& method)
{
    logger.info("[Temporary] [MR3] reflection candidate; declaringClass={}; fullName={}; "
                "static={}; native={}; params={}; decision={}",
                DescribeName(method.declaringClass), DescribeName(method.fullName), method.isStatic,
                method.isNative, method.parameters.size(), method.decision);
    for (std::size_t index = 0; index < method.parameters.size(); ++index) {
        LogParameter(logger, fmt::format("param[{}]", index), method.parameters[index]);
    }

    if (!method.fullName.IsNone()) {
        LogParameter(logger, "return", method.result);
    }
}

// Limit the diagnostic to one ordered list per resource; preserve the full counts.
std::string DescribeBones(std::span<const RED4ext::CName> bones)
{
    constexpr std::size_t logLimit = 128;
    std::string text = "[";
    for (const auto name : bones.first(std::min(bones.size(), logLimit))) {
        if (text.size() > 1) {
            text += ", ";
        }
        text += DescribeName(name);
    }

    if (bones.size() > logLimit) {
        text += ", ...";
    }
    return text + "]";
}

void LogBones(spdlog::logger& logger, const IronFixer::MeshBoneObservation& bones)
{
    logger.info("[Temporary] [MR3] bone comparison; sameOrderedNames={}; donorCount={}; "
                "originalCount={}; mismatchIsDiagnostic=true",
                std::ranges::equal(bones.donor, bones.original), bones.donor.size(),
                bones.original.size());
    logger.info("[Temporary] [MR3] donor bones={}", DescribeBones(bones.donor));
    logger.info("[Temporary] [MR3] original bones={}", DescribeBones(bones.original));
}

} // namespace

void ResolutionCoordinator::ProbeMeshResource(MeshProbeInput input,
                                              const LifecycleCoordinator& lifecycle,
                                              const std::shared_ptr<AppearanceQueryReply>& reply)
{
    using IronFixer::MeshTrialAction;
    const auto session = lifecycle.SessionToken();
    if (!session || !lifecycle.SessionReady() || lifecycle.PreviewOpen() || intent ||
        !intentBatches.empty() || material->active) {
        logger->info("[Temporary] [MR3] admission rejected; action={}; session={}; ready={}; "
                     "previewOpen={}; intent={}; intentBatches={}; materialActive={}",
                     input.action.hash, session.has_value(), lifecycle.SessionReady(),
                     lifecycle.PreviewOpen(), intent.has_value(), intentBatches.size(),
                     material->active.has_value());
        reply->Publish(
            "Mesh trial requires gameplay outside inventory and no other appearance batch.");
        return;
    }

    std::optional<MeshTrialAction> step;
    if (input.action == RED4ext::CName("capture")) {
        step = MeshTrialAction::Capture;
    } else if (input.action == RED4ext::CName("apply")) {
        step = MeshTrialAction::Apply;
    } else if (input.action == RED4ext::CName("verify")) {
        step = MeshTrialAction::Verify;
    } else if (input.action == RED4ext::CName("restore")) {
        step = MeshTrialAction::Restore;
    } else if (input.action == RED4ext::CName("discard")) {
        step = MeshTrialAction::Discard;
    }
    if (!step || reply->Token().stop_requested()) {
        logger->info("[Temporary] [MR3] command rejected; action={}; cancelled={}",
                     input.action.hash, reply->Token().stop_requested());
        reply->Publish("Expected capture, apply, verify, restore or discard.");
        return;
    }

    const auto start = std::chrono::steady_clock::now();
    const auto result = meshTrial.Execute(
        *step, input.component, *session, [this](const auto& bones) { LogBones(*logger, bones); },
        [this](const auto& method) { LogMethod(*logger, method); });
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - start)
                        .count();
    logger->info("[Temporary] [MR3] action={}; status={}; reason={}; weapon={}; type={}; "
                 "original={}; desired={}; declared={}; effective={}; effectiveAppearance={}; "
                 "retained={}; outstanding={}; us={}",
                 static_cast<unsigned>(*step), static_cast<unsigned>(result.status),
                 Label(result.status), result.weapon.hash, result.componentType.hash,
                 result.original.hash, result.desired.hash, result.declared.hash,
                 result.effective.hash, result.effectiveAppearance.hash, meshTrial.Active(),
                 meshTrial.Outstanding(), us);
    reply->Publish(fmt::format("[MR3] {}; declared={}; effective={}; original={}; desired={}",
                               Label(result.status), result.declared.hash, result.effective.hash,
                               result.original.hash, result.desired.hash));
}

} // namespace SkinShaker
