#pragma once

#include "AppearanceQueryReply.hpp"
#include "LifecycleCoordinator.hpp"

namespace spdlog {
class logger;
}

namespace SkinShaker {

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

/** Native ingress for the scoped REDscript notification service. No worker or engine handles. */
class EngineNotificationBridge {
  public:
    /** [Temporary, VerifiedEngineContext] Trace future Codeware extracts for one template
     * to the async sink until session cancellation or replacement. Zero disarms the watch. */
    static void WatchTemplate(std::uint64_t path, std::stop_token session,
                              const std::shared_ptr<spdlog::logger>& sink);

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
