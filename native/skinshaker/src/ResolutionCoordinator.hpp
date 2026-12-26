#pragma once

#include "ExecutionHost.hpp"
#include "LifecycleCoordinator.hpp"

#include <ironfixer/AppearanceReconciliation.hpp>
#include <ironfixer/AppearanceResolution.hpp>
#include <ironfixer/LiveAppearanceResolution.hpp>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace spdlog {
class logger;
}

namespace SkinShaker {

/** One immutable publication: logical/live evidence and its no-selection reconciliation.
 * The baseline preserves all occurrences; it makes no compatibility or readiness claim.
 */
struct ResolvedTargetAppearance {
    IronFixer::ResolvedLiveAppearance observed;
    IronFixer::AppearanceReconciliation baseline;
};

/** Consumer-owned, read-only resolution work for the current relevant selections.
 * No timer, native observer, resource residency cache or application policy.
 */
class ResolutionCoordinator {
  public:
    /** [PluginLoad] Compose reusable pipelines from the existing execution boundaries. */
    ResolutionCoordinator(const IronFixer::NativeFlightRegistry::RequestFactory& factory,
                          const IronFixer::PostNativeTask& native,
                          std::shared_ptr<spdlog::logger> logger);

    /** [VerifiedEngineContext] Reconcile request demand after an accepted notification batch.
     * Live reads require a visual hint or an initial seed; authored candidates need only
     * an open preview and a logical selection. No automatic retry of unavailable reads.
     */
    void Synchronize(const LifecycleCoordinator& lifecycle, ExecutionHost& host);

    /** [SerializedContextOwner] Cancel work and discard current results; no wait for retirement. */
    void Close() noexcept;

    /** [VerifiedEngineContext] Current owned live/installed evidence and preserve-only baseline,
     * if delivered and relevant. A later explicit cosmetic selection supplies desired targets.
     */
    [[nodiscard]] std::shared_ptr<const ResolvedTargetAppearance>
    Live(TargetContext context) const noexcept;

    /** [VerifiedEngineContext] Authored candidates for the current preview demand if delivered. */
    [[nodiscard]] std::shared_ptr<const IronFixer::ResolvedAppearanceCatalogue>
    Catalogue() const noexcept;

    /** [VerifiedEngineContext] Describe exact group keys from the current immutable observation.
     * Diagnostic presentation only; never enumerates the engine or initiates a load.
     */
    void Inspect(TargetContext context) const;

    /** [VerifiedEngineContext] Select one exact observed group and named definition in its
     * provider, against the inspected request ID. Reject a stale observation or invalid key.
     * Replacing intent cancels the previous comparison; no material mutation.
     */
    [[nodiscard]] bool Select(TargetContext context, std::uint64_t observationId,
                              std::size_t groupIndex, RED4ext::CName definition,
                              ExecutionHost& host);

    /** [VerifiedEngineContext] Current selected read-only comparison and its immutable inputs. */
    [[nodiscard]] std::shared_ptr<const IronFixer::ResolvedAppearanceReconciliation>
    Reconciliation(TargetContext context) const noexcept;

  private:
    // The worker only owns this publication slot, not the coordinator or engine objects.
    template <class Value> struct Publication {
        std::atomic<std::shared_ptr<const Value>> result;
    };

    struct RequestStamp {
        std::uint64_t id;
        std::int32_t epoch;
    };

    template <class Value> struct Request {
        Request(TargetSelection target, std::stop_token demand, RequestStamp stamp)
            : target(std::move(target)), demand(std::move(demand)), stamp(stamp)
        {
        }

        ~Request()
        {
            Cancel();
        }

        // Stable in its optional; cancellation callbacks must never outlive the handle.
        Request(const Request&) = delete;
        Request& operator=(const Request&) = delete;

        void Cancel() noexcept
        {
            relevance.request_stop();

            if (operation) {
                operation->Cancel();
            }
        }

        void Link()
        {
            targetStop.emplace(target.token, [this] { Cancel(); });
            demandStop.emplace(demand, [this] { Cancel(); });
        }

        [[nodiscard]] bool Matches(const TargetSelection& selection,
                                   const std::stop_token& scope) const noexcept
        {
            return target.token == selection.token && demand == scope &&
                   !relevance.stop_requested();
        }

        [[nodiscard]] std::shared_ptr<const Value> Result() const noexcept
        {
            return relevance.stop_requested() ? nullptr : publication->result.load();
        }

        TargetSelection target;
        std::stop_token demand;
        RequestStamp stamp;
        std::stop_source relevance;
        std::shared_ptr<Publication<Value>> publication = std::make_shared<Publication<Value>>();
        std::optional<IronFixer::OperationHandle> operation;
        std::optional<std::stop_callback<std::function<void()>>> targetStop;
        std::optional<std::stop_callback<std::function<void()>>> demandStop;
    };

    using LiveRequest = Request<ResolvedTargetAppearance>;
    using CatalogueRequest = Request<IronFixer::ResolvedAppearanceCatalogue>;
    using SelectionRequest = Request<IronFixer::ResolvedAppearanceReconciliation>;

    void SubmitLive(TargetContext context, LiveRequest& request, ExecutionHost& host);
    void SubmitCatalogue(CatalogueRequest& request, ExecutionHost& host);

    std::shared_ptr<spdlog::logger> logger;
    IronFixer::LiveAppearanceResolutionPipeline livePipeline;
    IronFixer::AppearanceResolutionPipeline authoredPipeline;
    IronFixer::AppearanceReconciliationPipeline reconciliationPipeline;
    std::array<std::optional<LiveRequest>, 2> live;
    std::array<std::optional<SelectionRequest>, 2> selections;
    std::optional<CatalogueRequest> catalogue;
    std::uint64_t nextRequestId = 0;
};

} // namespace SkinShaker
