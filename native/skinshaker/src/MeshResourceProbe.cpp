#include "ResolutionCoordinator.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>

namespace SkinShaker {
namespace {

using IronFixer::MeshTrialStatus;

const char* Label(MeshTrialStatus status)
{
    switch (status) {
    case MeshTrialStatus::DonorCaptured:
        return "donor captured";
    case MeshTrialStatus::ApplySubmitted:
        return "resource apply submitted; wait then verify";
    case MeshTrialStatus::AppliedObserved:
        return "mixed resource and mask verified";
    case MeshTrialStatus::RestoreSubmitted:
        return "resource restore submitted; wait then verify";
    case MeshTrialStatus::RestoredObserved:
        return "original resource and mask verified; backing released";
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
        return "session or command cancelled";
    case MeshTrialStatus::PlanRejected:
        return "resource/mask plan not admitted";
    case MeshTrialStatus::MaskApplied:
        return "resource verified; changed mask applied; wait then verify again";
    case MeshTrialStatus::MaskRestored:
        return "original resource verified; mask restored; wait then verify again";
    case MeshTrialStatus::AppliedMaskReset:
        return "resource verified but mask reset to original; restore permitted";
    case MeshTrialStatus::DescriptorWriteFailed:
        return "mask stage failed; inspect log; no further automatic write";
    case MeshTrialStatus::MaskFirstApplied:
        return "mask applied; wait then verify to submit resource";
    case MeshTrialStatus::MaskOnlyRestored:
        return "mask-only rollback verified; no resource submission was attempted";
    }
    return "unknown mesh trial result";
}

void PublishResult(spdlog::logger& logger, AppearanceQueryReply& reply,
                   IronFixer::MeshTrialAction action, const IronFixer::MeshTrialResult& result,
                   bool retained, bool outstanding)
{
    const auto& adapter = result.adapter;
    logger.info("[Temporary] [MRX] action={}; status={}; reason={}; weapon={}; original={}; "
                "desired={}; adapterStatus={}; attempted={}; verifiedSteps={}; retained={}; "
                "outstanding={}; nativeThread={}",
                static_cast<unsigned>(action), static_cast<unsigned>(result.status),
                Label(result.status), result.weapon.hash, result.original.hash, result.desired.hash,
                adapter ? static_cast<int>(adapter->status) : -1, adapter ? adapter->attempted : 0,
                adapter ? adapter->verifiedSteps.size() : 0, retained, outstanding,
                GetCurrentThreadId());
    if (result.order) {
        const auto& mask = result.maskAdapter;
        logger.info("[Temporary] [MRX] order={}; originalMask={}; desiredMask=0; observedMask={}; "
                    "declaredResource={}; effectiveResource={}; maskReset={}; "
                    "maskStatus={}; maskAttempted={}; maskVerifiedSteps={}",
                    *result.order == IronFixer::MeshTrialOrder::MaskBeforeResource ? "A" : "B",
                    result.originalMask ? fmt::format("{}", *result.originalMask) : "n/a",
                    result.observedMask ? fmt::format("{}", *result.observedMask) : "n/a",
                    result.observedResource.hash, result.effectiveResource.hash, result.maskReset,
                    mask ? static_cast<int>(mask->status) : -1, mask ? mask->attempted : 0,
                    mask ? mask->verifiedSteps.size() : 0);
    }

    if (adapter) {
        for (const auto& step : adapter->verifiedSteps) {
            logger.info("[Temporary] [MRX] adapter step verified; occurrence={}; property={}",
                        step.occurrence, static_cast<unsigned>(step.property));
        }
    }

    reply.Publish(fmt::format(
        "[MRX] {}; original={}; desired={}; adapterStatus={}; observedMask={}; maskReset={}",
        Label(result.status), result.original.hash, result.desired.hash,
        adapter ? static_cast<int>(adapter->status) : -1,
        result.observedMask ? fmt::format("{}", *result.observedMask) : "n/a", result.maskReset));
}

} // namespace

void ResolutionCoordinator::ProbeMeshResource(MeshProbeInput input,
                                              const LifecycleCoordinator& lifecycle,
                                              ExecutionHost& host,
                                              const std::shared_ptr<AppearanceQueryReply>& reply)
{
    using namespace IronFixer;
    meshOperation.reset();
    const auto session = lifecycle.SessionToken();
    if (!session || !lifecycle.SessionReady() || lifecycle.PreviewOpen() || intent ||
        !intentBatches.empty() || material->active) {
        logger->info("[Temporary] [MRX] admission rejected; action={}; ready={}; previewOpen={}",
                     input.action.hash, lifecycle.SessionReady(), lifecycle.PreviewOpen());
        reply->Publish(
            "Mesh trial requires gameplay outside inventory and no other appearance batch.");
        return;
    }

    std::optional<MeshTrialAction> step;
    auto order = MeshTrialOrder::MaskBeforeResource;
    if (input.action == RED4ext::CName("capture")) {
        step = MeshTrialAction::Capture;
    } else if (input.action == RED4ext::CName("apply_a")) {
        step = MeshTrialAction::Apply;
    } else if (input.action == RED4ext::CName("apply_b")) {
        step = MeshTrialAction::Apply;
        order = MeshTrialOrder::ResourceBeforeMask;
    } else if (input.action == RED4ext::CName("verify")) {
        step = MeshTrialAction::Verify;
    } else if (input.action == RED4ext::CName("restore")) {
        step = MeshTrialAction::Restore;
    } else if (input.action == RED4ext::CName("discard")) {
        step = MeshTrialAction::Discard;
    }

    if (!step || reply->Token().stop_requested()) {
        reply->Publish("Expected capture, apply_a, apply_b, verify, restore or discard.");
        return;
    }

    if (*step != MeshTrialAction::Apply) {
        const auto result = meshTrial.Execute(*step, input.component, *session);
        PublishResult(*logger, *reply, *step, result, meshTrial.Active(), meshTrial.Outstanding());
        return;
    }

    auto preparation = meshTrial.PrepareApply(input.component, *session);
    if (const auto* failure = std::get_if<MeshTrialResult>(&preparation)) {
        PublishResult(*logger, *reply, *step, *failure, meshTrial.Active(),
                      meshTrial.Outstanding());
        return;
    }

    const auto relevance = reply->Token();
    meshOperation = host.Submit(
        reconciliationPipeline, std::get<AppearanceReconciliationRecipe>(std::move(preparation)),
        {},
        [coordinator = this, post = native, sink = logger, reply, relevance, session = *session,
         order](AppearanceReconciliationPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || session.stop_requested()) {
                    return;
                }

                const auto* resolved = std::get_if<ResolvedAppearanceReconciliation>(&outcome);
                if (!resolved) {
                    reply->Publish("[MRX] reconciliation pipeline failed; no write.");
                    return;
                }

                const auto& groups = resolved->comparison.comparisons;
                const auto resourcePairs =
                    groups.empty() ? 0
                                   : std::ranges::count(groups.front().pairs,
                                                        ComponentDifference::MeshResourceOnly,
                                                        &ComponentCorrespondence::difference);
                auto plan = PlanComponentBatch(*resolved);
                auto* batch = std::get_if<ComponentBatch>(&plan);
                if (!batch) {
                    sink->info("[Temporary] [MRX] plan rejected; resourcePairs={}; status={}",
                               resourcePairs,
                               static_cast<unsigned>(std::get<ComponentPlanStatus>(plan)));
                    reply->Publish("[MRX] component batch not admitted; no write.");
                    return;
                }

                auto mixed = PlanMeshResourceTrial(std::move(*batch), order);
                if (!mixed) {
                    reply->Publish("[MRX] two-stage plan rejected; no write.");
                    return;
                }

                sink->info("[Temporary] [MRX] worker plan; order={}; resourcePairs={}; changes=2; "
                           "workerThread={}",
                           order == MeshTrialOrder::MaskBeforeResource ? "A" : "B", resourcePairs,
                           GetCurrentThreadId());
                if (!post([coordinator, mixed = std::move(*mixed), sink, reply, relevance,
                           session](NativeAccess access) mutable noexcept {
                        try {
                            if (access != NativeAccess::Available || relevance.stop_requested() ||
                                session.stop_requested()) {
                                return;
                            }

                            const auto result = coordinator->meshTrial.ApplyPrepared(
                                std::move(mixed), session, relevance);
                            PublishResult(*sink, *reply, MeshTrialAction::Apply, result,
                                          coordinator->meshTrial.Active(),
                                          coordinator->meshTrial.Outstanding());
                        } catch (...) {
                            try {
                                reply->Publish(
                                    "[MRX] native delivery failed; inspect log before retry.");
                            } catch (...) {
                                return;
                            }
                        }
                    })) {
                    reply->Publish("[MRX] native admission rejected; no write.");
                }
            } catch (...) {
                try {
                    sink->error("[Temporary] [MRX] reconciliation delivery failed.");
                } catch (...) {
                    return;
                }
            }
        });
    if (!meshOperation) {
        reply->Publish("[MRX] execution host rejected reconciliation; no write.");
    }
}

} // namespace SkinShaker
