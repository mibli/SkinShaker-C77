#pragma once

#include "LifecycleCoordinator.hpp"

namespace spdlog {
class logger;
}

namespace SkinShaker {

/** [Temporary] Explicit diagnostic command from RTTI. Carries only value inputs. */
struct AppearanceSelectionCommand {
    bool inspect = true;
    std::int32_t context = 0;
    std::uint64_t observation = 0;
    std::int32_t group = 0;
    std::uint64_t definition = 0;
};

/** Native ingress for the scoped REDscript notification service. No worker or engine handles. */
class EngineNotificationBridge {
  public:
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
