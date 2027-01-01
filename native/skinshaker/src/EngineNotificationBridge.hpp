#pragma once

#include "AppearanceQueryReply.hpp"
#include "LifecycleCoordinator.hpp"

#include <chrono>

#include <ironfixer/AppearanceResolution.hpp>
#include <ironfixer/ItemIdentity.hpp>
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
    // [Temporary] AXL6c. Steady times at RTTI entry and under the ingress lock.
    std::chrono::steady_clock::time_point entered{};
    std::chrono::steady_clock::time_point queued{};
    std::uint32_t ingressThread = 0;
};

/** Native ingress for the scoped REDscript notification service. The temporary ATS8 watch retains
 * only weak references to weapons and choice owners. */
class EngineNotificationBridge {
  public:
    /** [Temporary] Lifecycle marks callbacks and samples slot transitions on verified updates. */
    enum class TraceMode { Forecast, Wardrobe, Lifecycle };

    /** [Temporary] W2n. Exact world IDs copied at arm time, never preview IDs or handles. */
    struct PreviewSelection {
        RED4ext::ItemID target;
        RED4ext::ItemID donor;
    };

    /** [Temporary, VerifiedEngineContext] Report whether the current session's one-shot
     * selector has fired. No value means the selection watch is inactive. */
    [[nodiscard]] static std::optional<bool> PreviewSelected(const std::stop_token& session);

    /** [Temporary, VerifiedEngineContext] Trace future Codeware extracts for one template
     * to the async sink until session cancellation or replacement. Zero disarms except for W2l
     * lifecycle capture with a pipeline, which observes selection before a template is known.
     * Supplying a catalogue pipeline enables assembly tracing and seeds only record IDs.
     * An explicit selection permits one matching right-hand paperdoll substitution.
     * W1 (Wardrobe) skips catalogue predictions and traces scripted callers.
     * ATS5 snapshots component owner tokens and visual tags inside the originating callback.
     * ATS7 queues item choices until the next verified update on the arming thread. */
    static void WatchTemplate(std::uint64_t path, std::stop_token session,
                              const std::shared_ptr<spdlog::logger>& sink,
                              const IronFixer::AppearanceResolutionPipeline* pipeline = nullptr,
                              std::span<const IronFixer::LogicalRecordEvidence> records = {},
                              TraceMode mode = TraceMode::Forecast,
                              std::optional<PreviewSelection> selection = {});

    /** [Temporary, VerifiedEngineContext] Log both right-hand slots for the current W2l
     * session. Return the checkpoint mark, or zero when disarmed. */
    static std::uint64_t MarkWeaponSelection(const std::stop_token& session);

    /** [Temporary, VerifiedEngineContext] W3b status for the current watch, without consuming
     * the choice. A selected item still needs confirmation from the transaction return. */
    [[nodiscard]] static const char* RegistrationStatus(const std::stop_token& session);

    /** [Temporary] Explicit operation requested from the current watch. */
    enum class Sample {
        ArchiveRequest,
        WorldComponents,
        PreviewComponents,
        WardrobeSets,
        WeaponStats,
        WorldSelection,
        WorldRegistration
    };

    /** [Temporary, VerifiedEngineContext] Run an explicit probe using a read number.
     * ArchiveRequest releases (0), loads initial Neon2 (1), checks (2), dispatches (3),
     * replays ScopeData (4) or prepares private Default (5) or Neon2 again (6).
     * Mode 7 resets the preview item. Mode 9 equips the active right-hand item. Mode 8 is unused.
     * WorldComponents and PreviewComponents return component counts for mounted Nue snapshots.
     * WorldRegistration arms a single registration and returns 1. Other reads return the
     * number of entries or weapons sampled. Negative values indicate unavailable data. */
    [[nodiscard]] static std::int32_t ReadSample(Sample kind, std::uint64_t sample);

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
