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
        return "resource apply submitted; wait then advance";
    case MeshTrialStatus::AppliedObserved:
        return "mixed resource and mask verified";
    case MeshTrialStatus::RestoreSubmitted:
        return "resource restore submitted; wait then advance";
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
        return "component method unavailable or incompatible";
    case MeshTrialStatus::ObservationChanged:
        return "exact observation changed; no further write";
    case MeshTrialStatus::EffectiveResourceNotObserved:
        return "verification failed; inspect log; no further automatic write";
    case MeshTrialStatus::InvocationUnconfirmed:
        return "submission unconfirmed; retain baseline; do not resubmit";
    case MeshTrialStatus::Cancelled:
        return "session or command cancelled";
    case MeshTrialStatus::PlanRejected:
        return "resource/mask plan not admitted";
    case MeshTrialStatus::Pending:
        return "batch pending; no completion yet";
    case MeshTrialStatus::DescriptorVerificationPending:
        return "resource verified; changed mask applied; wait then advance";
    case MeshTrialStatus::RestoredAwaitingFinalCheck:
        return "original resource and mask verified; run final verify to release backing";
    }
    return "unknown mesh trial result";
}

void PublishResult(spdlog::logger& logger, AppearanceQueryReply& reply,
                   IronFixer::MeshTrialAction action, const IronFixer::MeshTrialResult& result,
                   bool retained, bool outstanding)
{
    const auto& adapter = result.adapter;
    logger.info("[Temporary] [MXI] action={}; status={}; reason={}; weapon={}; original={}; "
                "desired={}; adapterStatus={}; phase={}; attempted={}; refreshed={}; "
                "verifiedSteps={}; retained={}; "
                "outstanding={}; nativeThread={}",
                static_cast<unsigned>(action), static_cast<unsigned>(result.status),
                Label(result.status), result.weapon.hash, result.original.hash, result.desired.hash,
                adapter ? static_cast<int>(adapter->status) : -1,
                adapter ? static_cast<int>(adapter->phase) : -1, adapter ? adapter->attempted : 0,
                adapter ? adapter->refreshed : 0, adapter ? adapter->verifiedSteps.size() : 0,
                retained, outstanding, GetCurrentThreadId());
    if (result.originalMask) {
        logger.info("[Temporary] [MXI] originalMask={}; desiredMask=0; observedMask={}; "
                    "declaredResource={}; effectiveResource={}",
                    *result.originalMask,
                    result.observedMask ? fmt::format("{}", *result.observedMask) : "n/a",
                    result.observedResource.hash, result.effectiveResource.hash);
    }

    if (adapter) {
        for (const auto& step : adapter->verifiedSteps) {
            logger.info("[Temporary] [MXI] adapter step verified; occurrence={}; property={}",
                        step.occurrence, static_cast<unsigned>(step.property));
        }
    }

    reply.Publish(fmt::format(
        "[MXI] {}; original={}; desired={}; adapterStatus={}; phase={}; observedMask={}",
        Label(result.status), result.original.hash, result.desired.hash,
        adapter ? static_cast<int>(adapter->status) : -1,
        adapter ? static_cast<int>(adapter->phase) : -1,
        result.observedMask ? fmt::format("{}", *result.observedMask) : "n/a"));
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
        logger->info("[Temporary] [MXI] admission rejected; action={}; ready={}; previewOpen={}",
                     input.action.hash, lifecycle.SessionReady(), lifecycle.PreviewOpen());
        reply->Publish(
            "Mesh trial requires gameplay outside inventory and no other appearance batch.");
        return;
    }

    std::optional<MeshTrialAction> step;
    if (input.action == RED4ext::CName("capture")) {
        step = MeshTrialAction::Capture;
    } else if (input.action == RED4ext::CName("apply")) {
        step = MeshTrialAction::Apply;
    } else if (input.action == RED4ext::CName("advance")) {
        step = MeshTrialAction::Advance;
    } else if (input.action == RED4ext::CName("verify")) {
        step = MeshTrialAction::Verify;
    } else if (input.action == RED4ext::CName("restore")) {
        step = MeshTrialAction::Restore;
    } else if (input.action == RED4ext::CName("discard")) {
        step = MeshTrialAction::Discard;
    }

    if (!step || reply->Token().stop_requested()) {
        reply->Publish("Expected capture, apply, advance, verify, restore or discard.");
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
        [coordinator = this, post = native, sink = logger, reply, relevance,
         session = *session](AppearanceReconciliationPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || session.stop_requested()) {
                    return;
                }

                const auto* resolved = std::get_if<ResolvedAppearanceReconciliation>(&outcome);
                if (!resolved) {
                    reply->Publish("[MXI] reconciliation pipeline failed; no write.");
                    return;
                }

                const auto& groups = resolved->comparison.comparisons;
                const auto resourcePairs =
                    groups.empty()
                        ? 0
                        : std::ranges::count(groups.front().pairs,
                                             ComponentDifference::MeshResourceAndChunkMask,
                                             &ComponentCorrespondence::difference);
                auto plan = PlanComponentBatch(*resolved);
                auto* batch = std::get_if<ComponentBatch>(&plan);
                if (!batch) {
                    sink->info("[Temporary] [MXI] plan rejected; resourcePairs={}; status={}",
                               resourcePairs,
                               static_cast<unsigned>(std::get<ComponentPlanStatus>(plan)));
                    reply->Publish("[MXI] component batch not admitted; no write.");
                    return;
                }

                sink->info("[Temporary] [MXI] worker plan; mixedResourcePairs={}; changes={}; "
                           "workerThread={}",
                           resourcePairs, batch->changes.size(), GetCurrentThreadId());
                if (!post([coordinator, batch = std::move(*batch), sink, reply, relevance,
                           session](NativeAccess access) mutable noexcept {
                        try {
                            if (access != NativeAccess::Available || relevance.stop_requested() ||
                                session.stop_requested()) {
                                return;
                            }

                            const auto result = coordinator->meshTrial.ApplyPrepared(
                                std::move(batch), session, relevance);
                            PublishResult(*sink, *reply, MeshTrialAction::Apply, result,
                                          coordinator->meshTrial.Active(),
                                          coordinator->meshTrial.Outstanding());
                        } catch (...) {
                            try {
                                reply->Publish(
                                    "[MXI] native delivery failed; inspect log before retry.");
                            } catch (...) {
                                return;
                            }
                        }
                    })) {
                    reply->Publish("[MXI] native admission rejected; no write.");
                }
            } catch (...) {
                try {
                    sink->error("[Temporary] [MXI] reconciliation delivery failed.");
                } catch (...) {
                    return;
                }
            }
        });
    if (!meshOperation) {
        reply->Publish("[MXI] execution host rejected reconciliation; no write.");
    }
}

} // namespace SkinShaker
