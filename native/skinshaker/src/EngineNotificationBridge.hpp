#pragma once

#include "LifecycleCoordinator.hpp"

namespace spdlog {
class logger;
}

namespace SkinShaker {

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

    /** [SerializedContextOwner] Stop ingress and invalidate all accepted lifecycle scopes. */
    void Close(LifecycleCoordinator& coordinator) noexcept;
};

} // namespace SkinShaker
