#pragma once

#include "AppearanceQueryReply.hpp"
#include "LifecycleCoordinator.hpp"

#include <ironfixer/AppearanceResolution.hpp>
#include <ironfixer/LogicalAppearanceEvidence.hpp>

namespace spdlog {
class logger;
}

namespace SkinShaker {

class ExecutionHost;

enum class AppearanceCommandKind : std::uint8_t {
    Query,
    Select,
    PlanResources,
    ApplyCorrespondence,
    Apply,
    Restore,
    SetIntent,
    ClearIntent,
    ProbeVisibility,
    ProbeMeshResource
};

/** [Temporary] Explicit diagnostic command from RTTI. Carries only value inputs. */
struct AppearanceSelectionCommand {
    AppearanceCommandKind kind = AppearanceCommandKind::Query;
    std::int32_t slot = 0;
    std::uint64_t partSlot = 0;
    std::uint64_t definition = 0;
    std::uint64_t component = 0;
    std::uint64_t meshAppearance = 0;
    std::shared_ptr<AppearanceQueryReply> reply;
};

/** Native ingress for the scoped REDscript notification service. The temporary ATS8 watch retains
 * only weak references to weapons and choice owners. */
class EngineNotificationBridge {
  public:
    /** [Temporary] Lifecycle marks callbacks and samples slot transitions on verified updates. */
    enum class TraceMode { Forecast, Wardrobe, Lifecycle };

    /** [Temporary, VerifiedEngineContext] Trace future Codeware extracts for one template
     * to the async sink until session cancellation or replacement. Zero disarms the watch.
     * Supplying a catalogue pipeline enables assembly tracing and seeds only record IDs.
     * W1 (Wardrobe) skips catalogue predictions and traces scripted callers.
     * ATS5 snapshots component owner tokens and visual tags inside the originating callback.
     * ATS7 queues item choices until the next verified update on the arming thread. */
    static void WatchTemplate(std::uint64_t path, std::stop_token session,
                              const std::shared_ptr<spdlog::logger>& sink,
                              const IronFixer::AppearanceResolutionPipeline* pipeline = nullptr,
                              std::span<const IronFixer::LogicalRecordEvidence> records = {},
                              TraceMode mode = TraceMode::Forecast);

    /** [Temporary, VerifiedEngineContext] Log saved Wardrobe donor lookups for sample.
     * Return the number of valid entries, or a negative status if unavailable. */
    [[nodiscard]] static std::int32_t ReadWardrobeSets(std::uint64_t sample);

    /** [Temporary, VerifiedEngineContext] Drain pending scripted choices before comparing
     * Initialize references with entity lookup. Promote only here, outside the queue lock.
     * Submit missing authored records to host after sampling. Cached metadata expires with the
     * watch. Lifecycle mode reads both right slots in short bursts after choice or slot marks. */
    static void SampleAssemblies(ExecutionHost& host);

    /** [PluginLoad] Register value ingress. Native RTTI callbacks require process lifetime. */
    [[nodiscard]] static bool Register();

    /** [VerifiedEngineContext] Drain a bounded notification batch and bind owners on demand.
     * Returns false while notifications remain queued, so the host can defer native requests.
     * Any ingress loss invalidates the coordinator and disables further session processing.
     * Sets changed on accepted state transitions; caller retains it across partial batches.
     */
    [[nodiscard]] bool Drain(LifecycleCoordinator& coordinator, spdlog::logger& logger,
                             bool& changed);

    /** [VerifiedEngineContext] Consume one explicitly queued selection/inspection command.
     * Latest command wins; never inspect engine state or wait on a producer.
     */
    [[nodiscard]] std::optional<AppearanceSelectionCommand> TakeSelectionCommand();

    /** [SerializedContextOwner] Stop ingress and invalidate all accepted lifecycle scopes. */
    void Close(LifecycleCoordinator& coordinator) noexcept;
};

} // namespace SkinShaker
